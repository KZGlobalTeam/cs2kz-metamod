#include "kz/option/pref_registry.h"
#include "kz/option/kz_option.h"

#include "tier0/tier0_strtools.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "tier0/memdbgon.h"

static_global std::vector<KZ::prefs::Entry> registry;
static_global std::vector<KZ::prefs::Section> sections;
static_global bool registryBuilt = false;

static_function void AddEntry(const char *key, const KZOptItem &item, bool isY, i32 section)
{
	if (!key || item.storage == KZOptStorage::None)
	{
		return;
	}
	for (const KZ::prefs::Entry &entry : registry)
	{
		if (KZ_STREQ(entry.key, key))
		{
			return;
		}
	}
	if (section >= 0)
	{
		sections[section].entries.push_back((i32)registry.size());
	}
	registry.push_back({key, item.storage, &item, isY, section});
}

// Two pages with the same name share one line.
static_function i32 FindOrAddSection(const char *name)
{
	for (i32 i = 0; i < (i32)sections.size(); i++)
	{
		if (KZ_STREQ(sections[i].name, name))
		{
			return i;
		}
	}
	sections.push_back({name, {}});
	return (i32)sections.size() - 1;
}

static_function void CollectNode(KZOptNode *node)
{
	if (!node)
	{
		return;
	}
	const i32 section = node->prefName ? FindOrAddSection(node->prefName) : -1;
	const size_t count = registry.size();
	for (const KZOptItem &item : node->items)
	{
		AddEntry(item.prefKey, item, false, section);
		AddEntry(item.yKey, item, true, section);
	}
	if (section < 0 && registry.size() > count)
	{
		KZ_LOG_WARN(LogChannel::Option, "Menu page %s has preferences but no prefName and is left out of exports\n", node->phraseKey);
	}
	for (KZOptNode *sub : node->subs)
	{
		CollectNode(sub);
	}
}

static_function void BuildRegistry()
{
	if (registryBuilt)
	{
		return;
	}
	registryBuilt = true;
	for (KZOptNode *category : KZ::menu::GetTree())
	{
		CollectNode(category);
	}
}

const std::vector<KZ::prefs::Entry> &KZ::prefs::GetRegistry()
{
	BuildRegistry();
	return registry;
}

const std::vector<KZ::prefs::Section> &KZ::prefs::GetSections()
{
	BuildRegistry();
	return sections;
}

const KZ::prefs::Entry *KZ::prefs::FindEntry(const char *key)
{
	for (const KZ::prefs::Entry &entry : KZ::prefs::GetRegistry())
	{
		if (KZ_STREQ(entry.key, key))
		{
			return &entry;
		}
	}
	return NULL;
}

// The value the preference reads as while the player has never set it (written the same way as ReadValue).
// Exporting these lets a pasted block replace a recipient's whole set instead of only the keys the sender happened to touch.
static_function bool ReadDefaultValue(const KZ::prefs::Entry &entry, char *out, i32 outLen)
{
	const KZOptItem *item = entry.item;
	if (!item)
	{
		return false;
	}
	switch (item->type)
	{
		case KZOptItemType::Color:
		{
			const Color &color = item->cdef;
			i64 packed = ((i64)color.r() << 24) | ((i64)color.g() << 16) | ((i64)color.b() << 8) | (i64)color.a();
			V_snprintf(out, outLen, "%lli", (long long)packed);
			return true;
		}
		case KZOptItemType::Position:
			V_snprintf(out, outLen, "%i", entry.isY ? item->iydef : item->idef);
			return true;
		case KZOptItemType::Vector:
			V_snprintf(out, outLen, "%g,%g,%g", item->vdef.x, item->vdef.y, item->vdef.z);
			return true;
		case KZOptItemType::Size:
			if (item->storage == KZOptStorage::Int)
			{
				V_snprintf(out, outLen, "%i", item->idef);
			}
			else
			{
				V_snprintf(out, outLen, "%g", (f64)item->idef / MAX(1, item->scale));
			}
			return true;
		default:
			break;
	}
	switch (entry.storage)
	{
		case KZOptStorage::Bool:
			V_snprintf(out, outLen, "%i", item->idef != 0 ? 1 : 0);
			return true;
		case KZOptStorage::Int:
			V_snprintf(out, outLen, "%i", item->idef);
			return true;
		case KZOptStorage::Float:
			V_snprintf(out, outLen, "%i", item->idef);
			return true;
		case KZOptStorage::Str:
			// Without a registered default the reader falls back to a server setting (defaultMode, defaultStyles).
			// Exporting it as empty would replace that fallback with an explicit empty value.
			if (!item->sdef)
			{
				return false;
			}
			V_snprintf(out, outLen, "%s", item->sdef);
			return true;
		default:
			return false;
	}
}

bool KZ::prefs::ReadValue(KZPlayer *player, const KZ::prefs::Entry &entry, char *out, i32 outLen)
{
	auto *opts = player->optionService;
	if (!opts->HasPreference(entry.key))
	{
		return ReadDefaultValue(entry, out, outLen);
	}
	switch (entry.storage)
	{
		case KZOptStorage::Bool:
			V_snprintf(out, outLen, "%i", opts->GetPreferenceBool(entry.key) ? 1 : 0);
			return true;
		case KZOptStorage::Int:
			V_snprintf(out, outLen, "%lli", (long long)opts->GetPreferenceInt(entry.key));
			return true;
		case KZOptStorage::Float:
			V_snprintf(out, outLen, "%g", opts->GetPreferenceFloat(entry.key));
			return true;
		case KZOptStorage::Str:
		{
			const char *value = opts->GetPreferenceStr(entry.key);
			V_snprintf(out, outLen, "%s", value ? value : "");
			return true;
		}
		case KZOptStorage::Vector:
		{
			const Vector value = opts->GetPreferenceVector(entry.key);
			V_snprintf(out, outLen, "%g,%g,%g", value.x, value.y, value.z);
			return true;
		}
		default:
			return false;
	}
}

// The range the menu steps a value inside in the units the preference is stored in.
// Imported values come straight from client convars and get held to the same bounds.
static_function bool GetValueRange(const KZ::prefs::Entry &entry, f64 &lo, f64 &hi)
{
	const KZOptItem *item = entry.item;
	if (!item)
	{
		return false;
	}
	switch (item->type)
	{
		case KZOptItemType::Position:
		case KZOptItemType::Vector:
			lo = item->lo;
			hi = item->hi;
			return true;
		case KZOptItemType::Size:
		{
			const f64 scale = entry.storage == KZOptStorage::Float ? MAX(1, item->scale) : 1;
			lo = item->lo / scale;
			hi = item->hi / scale;
			return true;
		}
		default:
			return false;
	}
}

// A stored value with no row would show an empty label in the menu and follow the player through the global API.
static_function bool IsChoiceId(KZPlayer *player, const KZ::prefs::Entry &entry, int64 value)
{
	const KZOptItem *item = entry.item;
	if (!item || item->type != KZOptItemType::Choice || !item->getChoices)
	{
		return true;
	}
	std::vector<KZChoice> choices;
	item->getChoices(player, item->tag, choices);
	for (const KZChoice &choice : choices)
	{
		if (choice.id == value)
		{
			return true;
		}
	}
	return false;
}

bool KZ::prefs::ApplyValue(KZPlayer *player, const KZ::prefs::Entry &entry, const char *value)
{
	// Only a string can be empty.
	if (!value || (!value[0] && entry.storage != KZOptStorage::Str))
	{
		return false;
	}
	auto *opts = player->optionService;
	switch (entry.storage)
	{
		case KZOptStorage::Bool:
		{
			// Takes "true"/"false" as well as the "1"/"0" the export writes.
			bool parsed = false;
			if (!V_StringToValue<bool>(value, parsed))
			{
				return false;
			}
			opts->SetPreferenceBool(entry.key, parsed);
			return true;
		}
		case KZOptStorage::Int:
		{
			int64 parsed = 0;
			if (!V_StringToValue<int64>(value, parsed) || !IsChoiceId(player, entry, parsed))
			{
				return false;
			}
			f64 lo, hi;
			if (GetValueRange(entry, lo, hi))
			{
				parsed = Clamp(parsed, (int64)lo, (int64)hi);
			}
			opts->SetPreferenceInt(entry.key, parsed);
			return true;
		}
		case KZOptStorage::Float:
		{
			float64 parsed = 0.0;
			if (!V_StringToValue<float64>(value, parsed) || !std::isfinite(parsed))
			{
				return false;
			}
			f64 lo, hi;
			if (GetValueRange(entry, lo, hi))
			{
				parsed = Clamp(parsed, lo, hi);
			}
			opts->SetPreferenceFloat(entry.key, parsed);
			return true;
		}
		case KZOptStorage::Str:
			opts->SetPreferenceStr(entry.key, value);
			return true;
		case KZOptStorage::Vector:
		{
			// The export separates the components with commas and the parser wants spaces.
			std::string text = value;
			std::replace(text.begin(), text.end(), ',', ' ');
			Vector parsed;
			if (!V_StringToValue<Vector>(text.c_str(), parsed) || !parsed.IsValid())
			{
				return false;
			}
			f64 lo, hi;
			if (GetValueRange(entry, lo, hi))
			{
				for (i32 i = 0; i < 3; i++)
				{
					parsed[i] = (f32)Clamp((f64)parsed[i], lo, hi);
				}
			}
			opts->SetPreferenceVector(entry.key, parsed);
			return true;
		}
		default:
			return false;
	}
}

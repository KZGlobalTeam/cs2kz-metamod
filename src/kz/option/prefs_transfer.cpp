// Preferences travel between servers as userinfo convars and are pasted with setinfo.
// Each menu page is a line kzp_<page> of key=value pairs.
// The server can only read them because a setinfo convar is FCVAR_USERINFO only.
// The client's SetConVar handler refuses to write those.
// A client crashes when it connects with more than 255 userinfo convars and one line per page stays far below that.
#include "kz/option/pref_registry.h"
#include "kz/option/kz_option.h"
#include "kz/language/kz_language.h"
#include "utils/cvarquery.h"
#include "utils/interfaces.h"
#include "utils/ctimer.h"
#include "utils/simplecmds.h"

#include "tier0/tier0_strtools.h"

#include <string>
#include <unordered_map>

#include "tier0/memdbgon.h"

#define KZ_PREF_CVAR_PREFIX "kzp_"
#define KZ_PREF_STAMP_CVAR  KZ_PREF_CVAR_PREFIX "_stamp"
#define KZ_PREF_LAST_IMPORT "lastImportStamp"
// A pasted block arrives one message per line; wait for all of them before applying.
#define KZ_PREF_IMPORT_DELAY 0.25f
// The client cuts userinfo values past 255 characters when it connects.
// A page longer than KZ_PREF_LINE_LENGTH continues in kzp_<page>_2 and onwards and the last line can fill up to the limit.
#define KZ_PREF_LINE_LIMIT  255
#define KZ_PREF_LINE_LENGTH 240
#define KZ_PREF_MAX_LINES   16

using PrefValues = std::unordered_map<std::string, std::string>;

struct ImportState
{
	PrefValues staged;
	i64 stamp {};
	bool prefsLoaded {};
	bool drainPending {};
};

static_global ImportState imports[MAX_PLAYERS];

// === Lines ===========================================================================

static_function void FormatLineName(char *out, i32 outLen, const KZ::prefs::Section &section, i32 index)
{
	if (index == 0)
	{
		V_snprintf(out, outLen, "%s%s", KZ_PREF_CVAR_PREFIX, section.name);
	}
	else
	{
		V_snprintf(out, outLen, "%s%s_%i", KZ_PREF_CVAR_PREFIX, section.name, index + 1);
	}
}

// kzp_<page> or kzp_<page>_<n> for a page that has preferences.
static_function bool IsSectionLine(const char *name)
{
	if (!KZ_STREQLEN(name, KZ_PREF_CVAR_PREFIX, sizeof(KZ_PREF_CVAR_PREFIX) - 1))
	{
		return false;
	}
	const char *page = name + sizeof(KZ_PREF_CVAR_PREFIX) - 1;
	for (const KZ::prefs::Section &section : KZ::prefs::GetSections())
	{
		const i32 length = V_strlen(section.name);
		if (section.entries.empty() || !KZ_STREQLEN(page, section.name, length))
		{
			continue;
		}
		const char *suffix = page + length;
		if (!suffix[0])
		{
			return true;
		}
		int64 index = 0;
		if (suffix[0] == '_' && V_StringToValue<int64>(suffix + 1, index) && index >= 2 && index <= KZ_PREF_MAX_LINES)
		{
			return true;
		}
	}
	return false;
}

// Spaces separate the pairs while quotes and semicolons would end the setinfo command.
static_function void AppendEscaped(std::string &out, const char *value)
{
	for (const char *c = value; *c; c++)
	{
		if (*c == ' ' || *c == '"' || *c == ';' || *c == '%' || (u8)*c < 0x20)
		{
			char hex[4];
			V_snprintf(hex, sizeof(hex), "%%%02X", (u8)*c);
			out += hex;
		}
		else
		{
			out += *c;
		}
	}
}

static_function i32 GetHexDigitValue(char c)
{
	if (c >= '0' && c <= '9')
	{
		return c - '0';
	}
	if (c >= 'a' && c <= 'f')
	{
		return c - 'a' + 10;
	}
	if (c >= 'A' && c <= 'F')
	{
		return c - 'A' + 10;
	}
	return -1;
}

static_function std::string Unescape(const char *begin, const char *end)
{
	std::string out;
	for (const char *c = begin; c < end; c++)
	{
		const i32 high = *c == '%' && end - c >= 3 ? GetHexDigitValue(c[1]) : -1;
		const i32 low = high >= 0 ? GetHexDigitValue(c[2]) : -1;
		if (low >= 0)
		{
			out += (char)(high * 16 + low);
			c += 2;
		}
		else
		{
			out += *c;
		}
	}
	return out;
}

// A bare key is left out and key= sets an empty string.
static_function void ParseLine(const char *line, PrefValues &out)
{
	const char *c = line;
	while (*c)
	{
		while (*c == ' ')
		{
			c++;
		}
		const char *start = c;
		const char *equals = nullptr;
		while (*c && *c != ' ')
		{
			if (!equals && *c == '=')
			{
				equals = c;
			}
			c++;
		}
		if (equals && equals > start)
		{
			out[std::string(start, equals)] = Unescape(equals + 1, c);
		}
	}
}

static_function i32 ApplyValues(KZPlayer *player, const PrefValues &values)
{
	i32 applied = 0;
	for (const auto &pair : values)
	{
		const KZ::prefs::Entry *entry = KZ::prefs::FindEntry(pair.first.c_str());
		if (entry && KZ::prefs::ApplyValue(player, *entry, pair.second.c_str()))
		{
			applied++;
		}
	}
	return applied;
}

// === Import ==========================================================================

static_function void DrainImport(KZPlayer *player, bool fromConnect)
{
	ImportState &state = imports[player->GetPlayerSlot().Get()];
	if (state.staged.empty())
	{
		return;
	}
	auto *opts = player->optionService;
	// An unstamped block was typed by hand.
	// Apply it but don't record it.
	const bool stamped = state.stamp > 0;
	if (stamped ? state.stamp <= opts->GetPreferenceInt(KZ_PREF_LAST_IMPORT, 0) : fromConnect)
	{
		state.staged.clear();
		return;
	}

	const i32 applied = ApplyValues(player, state.staged);
	state.staged.clear();
	if (stamped)
	{
		opts->SetPreferenceInt(KZ_PREF_LAST_IMPORT, state.stamp);
	}
	if (applied > 0)
	{
		player->languageService->PrintChat(true, false, "Prefs - Imported", applied);
	}
}

static_function f64 DrainImportTimer(CPlayerUserId userID)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(userID);
	if (player)
	{
		imports[player->GetPlayerSlot().Get()].drainPending = false;
		DrainImport(player, false);
	}
	return 0.0f;
}

static_function void OnClientConVar(CPlayerSlot slot, const char *name, const char *value)
{
	if (slot.Get() < 0 || slot.Get() >= MAX_PLAYERS || !KZ_STREQLEN(name, KZ_PREF_CVAR_PREFIX, sizeof(KZ_PREF_CVAR_PREFIX) - 1))
	{
		return;
	}
	// An empty value is how a player clears one of these.
	if (!value || !value[0])
	{
		return;
	}

	ImportState &state = imports[slot.Get()];
	if (KZ_STREQ(name, KZ_PREF_STAMP_CVAR))
	{
		int64 stamp = 0;
		if (V_StringToValue<int64>(value, stamp))
		{
			state.stamp = stamp;
		}
	}
	else if (IsSectionLine(name))
	{
		ParseLine(value, state.staged);
	}
	else
	{
		return;
	}

	// There is no stored stamp on connect yet and that drain runs from OnPlayerPreferencesLoaded.
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(slot);
	if (!player || !player->GetClient() || !state.prefsLoaded || state.drainPending)
	{
		return;
	}
	state.drainPending = true;
	StartTimer<CPlayerUserId>(DrainImportTimer, player->GetClient()->GetUserID(), KZ_PREF_IMPORT_DELAY, true, true);
}

// The convars a client already has on connect never reach ProcessSetConVar.
// That batch is applied from the connection handler and it is not in the vtable.
// ApplyConVars still puts them in the client's userinfo KeyValues and that is what GetClientConVarValue reads.
static_function void ReadImport(KZPlayer *player)
{
	const CPlayerSlot slot = player->GetPlayerSlot();
	const char *stampValue = interfaces::pEngine->GetClientConVarValue(slot, KZ_PREF_STAMP_CVAR);
	int64 stamp = 0;
	if (!stampValue || !stampValue[0] || !V_StringToValue<int64>(stampValue, stamp) || stamp <= 0)
	{
		return;
	}
	auto *opts = player->optionService;
	if (stamp <= opts->GetPreferenceInt(KZ_PREF_LAST_IMPORT, 0))
	{
		return;
	}

	PrefValues values;
	char cvar[128];
	for (const KZ::prefs::Section &section : KZ::prefs::GetSections())
	{
		if (section.entries.empty())
		{
			continue;
		}
		// A shorter export leaves the last lines of an older one behind.
		// The newer lines carry the whole page and are read after them to win.
		// A line the player left out is skipped without dropping the ones after it.
		for (i32 i = KZ_PREF_MAX_LINES - 1; i >= 0; i--)
		{
			FormatLineName(cvar, sizeof(cvar), section, i);
			const char *line = interfaces::pEngine->GetClientConVarValue(slot, cvar);
			if (line && line[0])
			{
				ParseLine(line, values);
			}
		}
	}

	const i32 applied = ApplyValues(player, values);
	opts->SetPreferenceInt(KZ_PREF_LAST_IMPORT, stamp);
	if (applied > 0)
	{
		player->languageService->PrintChat(true, false, "Prefs - Imported", applied);
	}
}

// Runs after the local and global stores are merged in.
// The imported keys land in userSetPrefs and a later global load cannot merge over them.
static_global class KZOptionServiceEventListener_PrefsTransfer : public KZOptionServiceEventListener
{
	virtual void OnPlayerPreferencesLoaded(KZPlayer *player)
	{
		ImportState &state = imports[player->GetPlayerSlot().Get()];
		if (!state.prefsLoaded)
		{
			state.prefsLoaded = true;
			ReadImport(player);
		}
		DrainImport(player, true);
	}
} optionEventListener;

// === Export ==========================================================================

static_function void PrintLine(KZPlayer *player, const KZ::prefs::Section &section, i32 index, const std::string &line)
{
	char cvar[128];
	FormatLineName(cvar, sizeof(cvar), section, index);
	player->PrintConsole(false, false, "setinfo %s \"%s\";", cvar, line.c_str());
}

static_function bool IsSectionExported(const KZ::prefs::Section &section, const char *filter)
{
	return !section.entries.empty() && (!filter || !filter[0] || KZ_STREQILEN(section.name, filter, V_strlen(filter)));
}

// Exports the pages whose name starts with filter and every page if there is no filter.
static_function void ExportPrefs(KZPlayer *player, const char *filter)
{
	const std::vector<KZ::prefs::Section> &sections = KZ::prefs::GetSections();
	bool found = false;
	for (const KZ::prefs::Section &section : sections)
	{
		found |= IsSectionExported(section, filter);
	}
	if (!found)
	{
		std::string names;
		for (const KZ::prefs::Section &section : sections)
		{
			if (!section.entries.empty())
			{
				names += names.empty() ? "" : ", ";
				names += section.name;
			}
		}
		player->languageService->PrintChat(true, false, "Prefs - Unknown Section", filter);
		player->languageService->PrintConsole(false, false, "Prefs - Section List", names.c_str());
		return;
	}

	player->languageService->PrintConsole(false, false, "Prefs - Export Header");
	// setinfo is filtered on workshop maps unless the client launches with it disabled.
	player->languageService->PrintConsole(false, false, "Prefs - Export Launch Option");
	player->languageService->PrintConsole(false, false, "Prefs - Export Stamp Note");
	player->languageService->PrintConsole(false, false, "Prefs - Export Lines Note");
	player->PrintConsole(false, false, "setinfo %s %lli;", KZ_PREF_STAMP_CVAR, (long long)time(NULL));

	const std::vector<KZ::prefs::Entry> &registry = KZ::prefs::GetRegistry();
	i32 count = 0;
	for (const KZ::prefs::Section &section : sections)
	{
		if (!IsSectionExported(section, filter))
		{
			continue;
		}
		std::string line;
		i32 index = 0;
		for (i32 entryIndex : section.entries)
		{
			const KZ::prefs::Entry &entry = registry[entryIndex];
			char value[256];
			if (!KZ::prefs::ReadValue(player, entry, value, sizeof(value)))
			{
				continue;
			}
			std::string pair = entry.key;
			pair += '=';
			AppendEscaped(pair, value);
			// The client would cut the line and garble the pair.
			if (pair.size() > KZ_PREF_LINE_LIMIT)
			{
				KZ_LOG_WARN(LogChannel::Option, "Preference %s is too long for an export line and is left out\n", entry.key);
				continue;
			}
			if (!line.empty() && line.size() + 1 + pair.size() > KZ_PREF_LINE_LENGTH)
			{
				if (index + 1 < KZ_PREF_MAX_LINES)
				{
					PrintLine(player, section, index++, line);
					line.clear();
				}
				else if (line.size() + 1 + pair.size() > KZ_PREF_LINE_LIMIT)
				{
					KZ_LOG_WARN(LogChannel::Option, "Page %s is too long for %i export lines and leaves out %s\n", section.name, KZ_PREF_MAX_LINES,
								entry.key);
					continue;
				}
			}
			line += line.empty() ? "" : " ";
			line += pair;
			count++;
		}
		if (!line.empty())
		{
			PrintLine(player, section, index, line);
		}
	}

	player->languageService->PrintConsole(false, false, "Prefs - Export Footer");
	player->languageService->PrintChat(true, false, "Prefs - Exported", count);
}

static_function void ExportAllPrefs(KZPlayer *player, i64)
{
	ExportPrefs(player, nullptr);
}

void KZ::prefs::Init()
{
	cvarquery::SetChangeCallback(OnClientConVar);
	KZOptionService::RegisterEventListener(&optionEventListener);
}

void KZ::prefs::RegisterMenu(KZOptNode *node)
{
	KZ::menu::AddButton(node, "Menu - Export Prefs", ExportAllPrefs);
}

void KZ::prefs::OnClientDisconnect(CPlayerSlot slot)
{
	if (slot.Get() >= 0 && slot.Get() < MAX_PLAYERS)
	{
		imports[slot.Get()] = ImportState();
	}
}

SCMD(kz_exportprefs, SCFL_PREFERENCE)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);
	ExportPrefs(player, args->ArgC() >= 2 ? args->Arg(1) : nullptr);
	return true;
}

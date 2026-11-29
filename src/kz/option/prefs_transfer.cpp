// Preferences travel between servers as userinfo convars and are pasted with setinfo.
// Each menu page is a line kzp_<page> of key=value pairs and kzp_<key> still sets a single preference.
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
// A page longer than this continues in kzp_<page>_2 and onwards.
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

// A pair the player cut down to a bare key or to key= is left out.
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
		if (equals && equals > start && equals + 1 < c)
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
	const char *key = name + sizeof(KZ_PREF_CVAR_PREFIX) - 1;
	if (KZ_STREQ(name, KZ_PREF_STAMP_CVAR))
	{
		int64 stamp = 0;
		if (V_StringToValue<int64>(value, stamp))
		{
			state.stamp = stamp;
		}
	}
	else if (KZ::prefs::FindEntry(key))
	{
		state.staged[key] = value;
	}
	else
	{
		ParseLine(value, state.staged);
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
		std::vector<std::string> lines;
		for (i32 i = 0; i < KZ_PREF_MAX_LINES; i++)
		{
			FormatLineName(cvar, sizeof(cvar), section, i);
			const char *line = interfaces::pEngine->GetClientConVarValue(slot, cvar);
			if (!line || !line[0])
			{
				break;
			}
			lines.push_back(line);
		}
		// A shorter export leaves the last lines of an older one behind.
		// The newer lines carry the whole page and are read after them to win.
		for (i32 i = (i32)lines.size() - 1; i >= 0; i--)
		{
			ParseLine(lines[i].c_str(), values);
		}
	}
	// A single preference set by hand after pasting a block is the newer value.
	for (const KZ::prefs::Entry &entry : KZ::prefs::GetRegistry())
	{
		V_snprintf(cvar, sizeof(cvar), "%s%s", KZ_PREF_CVAR_PREFIX, entry.key);
		const char *value = interfaces::pEngine->GetClientConVarValue(slot, cvar);
		if (value && value[0])
		{
			values[entry.key] = value;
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
			if (!line.empty() && line.size() + 1 + pair.size() > KZ_PREF_LINE_LENGTH && index + 1 < KZ_PREF_MAX_LINES)
			{
				PrintLine(player, section, index++, line);
				line.clear();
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

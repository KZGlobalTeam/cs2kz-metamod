// The general category in the options menu.
#include "kz/kz.h"
#include "kz/beam/kz_beam.h"
#include "kz/fov/kz_fov.h"
#include "kz/language/kz_language.h"
#include "kz/mode/kz_mode.h"
#include "kz/quiet/kz_quiet.h"
#include "kz/style/kz_style.h"
#include "kz/pistol/kz_pistol.h"
#include "kz/option/menu/model.h"
#include "kz/option/menu/kz_menu.h"

#include "tier0/memdbgon.h"

// Indexed by KZBeamService::BeamType so a picked row id is the stored value.
static_global const char *const beamLabels[] = {"Menu - Beam None", "Menu - Beam Ground", "Menu - Beam Feet"};

static_function void GetBeamChoices(KZPlayer *player, i64, std::vector<KZChoice> &out)
{
	for (i32 i = 0; i < KZ_ARRAYSIZE(beamLabels); i++)
	{
		out.push_back({KZMenuService::GetPhrase(player, beamLabels[i]), i, NULL});
	}
}

static_function i64 GetCurrentBeam(KZPlayer *player, i64)
{
	return player->optionService->GetPreferenceInt("desiredBeamType", KZBeamService::BEAM_NONE);
}

static_function void PickBeam(KZPlayer *player, i64, i64 id)
{
	player->beamService->SetBeamType((u8)id);
	player->optionService->SetPreferenceInt("desiredBeamType", id);
}

// The pistol preference stores a class name; the row id is the index into the static table.
static_function void GetPistolChoices(KZPlayer *, i64, std::vector<KZChoice> &out)
{
	for (i32 i = 0; i < (i32)KZPistolService::pistols.size(); i++)
	{
		out.push_back({KZPistolService::pistols[i].name, i, NULL});
	}
}

static_function i64 GetCurrentPistol(KZPlayer *player, i64)
{
	// The pistol in hand for the same reason the mode row reads the live mode.
	return player->pistolService->preferredPistol;
}

static_function void PickPistol(KZPlayer *player, i64, i64 id)
{
	if (id < 0 || id >= (i64)KZPistolService::pistols.size())
	{
		return;
	}
	player->pistolService->preferredPistol = (i16)id;
	player->pistolService->UpdatePistol();
	player->optionService->SetPreferenceStr("preferredPistol", KZPistolService::pistols[id].className);
}

// Only the modes registered on this server are offered.
// The row id is an index into that list and the current mode is matched by name.
static_function void GetModeChoices(KZPlayer *, i64, std::vector<KZChoice> &out)
{
	const std::vector<KZModeManager::ModePluginInfo> &modes = KZModeManager::GetModes();
	for (size_t i = 0; i < modes.size(); i++)
	{
		out.push_back({modes[i].longModeName.c_str(), (i64)i, NULL});
	}
}

static_function i64 GetCurrentMode(KZPlayer *player, i64)
{
	// The live mode rather than the stored preference because someone who never picked one is on the server default.
	const char *current = player->modeService->GetModeName();
	const std::vector<KZModeManager::ModePluginInfo> &modes = KZModeManager::GetModes();
	for (size_t i = 0; i < modes.size(); i++)
	{
		if (KZ_STREQI(modes[i].longModeName.c_str(), current) || KZ_STREQI(modes[i].shortModeName.c_str(), current))
		{
			return i;
		}
	}
	return -1;
}

static_function void PickMode(KZPlayer *player, i64, i64 id)
{
	const std::vector<KZModeManager::ModePluginInfo> &modes = KZModeManager::GetModes();
	if (id >= 0 && id < modes.size())
	{
		g_pKZModeManager->SwitchToMode(player, modes[id].longModeName.c_str());
	}
}

// Picking a style toggles it rather than replacing the selection because styles stack.
static_function void GetStyleChoices(KZPlayer *player, i64, std::vector<KZChoice> &out)
{
	const std::string current = g_pKZStyleManager->GetStylesString(player);
	const std::vector<KZStyleManager::StylePluginInfo> &styles = KZStyleManager::GetStyles();
	for (size_t i = 0; i < styles.size(); i++)
	{
		KZChoice choice {styles[i].longName, (i64)i, NULL};
		choice.selected = V_stristr(current.c_str(), styles[i].longName) != NULL;
		out.push_back(choice);
	}
}

static_function void PickStyle(KZPlayer *player, i64, i64 id)
{
	const std::vector<KZStyleManager::StylePluginInfo> &styles = KZStyleManager::GetStyles();
	if (id >= 0 && id < styles.size())
	{
		g_pKZStyleManager->ToggleStyle(player, styles[id].longName);
	}
}

static_function void GetLanguageChoices(KZPlayer *player, i64, std::vector<KZChoice> &out)
{
	const auto &languages = KZLanguageService::GetAvailableLanguages();
	for (i32 i = 0; i < (i32)languages.size(); i++)
	{
		// Each language names itself.
		// A missing phrase comes back as its own key and that is the cue to fall back to the Steam name from config.txt.
		char key[64];
		V_snprintf(key, sizeof(key), "Menu - Lang %s", languages[i].code.c_str());
		std::string name = KZMenuService::GetPhrase(player, key);
		if (name == key)
		{
			name = languages[i].name.c_str();
			name[0] = toupper(name[0]);
		}
		char label[64];
		V_snprintf(label, sizeof(label), "%s (%i%%)", name.c_str(), languages[i].coverage);
		out.push_back({label, i, NULL});
	}
}

static_function i64 GetCurrentLanguage(KZPlayer *player, i64)
{
	const char *current = player->languageService->GetLanguage();
	const auto &languages = KZLanguageService::GetAvailableLanguages();
	for (i32 i = 0; i < (i32)languages.size(); i++)
	{
		if (V_stricmp(languages[i].code.c_str(), current) == 0)
		{
			return i;
		}
	}
	return -1;
}

static_function i64 GetHideOtherPlayersState(KZPlayer *player, i64)
{
	return player->optionService->GetPreferenceBool("hideOtherPlayers", false) ? 1 : 0;
}

static_function void ToggleHideOtherPlayers(KZPlayer *player, i64)
{
	player->quietService->ToggleHide();
}

static_function i64 GetHideWeaponState(KZPlayer *player, i64)
{
	return player->optionService->GetPreferenceBool("hideWeapon", false) ? 1 : 0;
}

static_function void ToggleHideWeapon(KZPlayer *player, i64)
{
	player->quietService->ToggleHideWeapon();
}

static_function void PickLanguage(KZPlayer *player, i64, i64 id)
{
	const auto &languages = KZLanguageService::GetAvailableLanguages();
	if (id >= 0 && id < (i64)languages.size())
	{
		player->optionService->SetPreferenceStr("preferredLanguage", languages[id].code.c_str());
		KZLanguageService::UpdateLanguage(player->GetSteamId64(false), languages[id].code.c_str(),
										  KZLanguageService::LanguageInfo::CacheLevel::CACHE_OVERRIDE, true);
	}
}

void KZ::misc::RegisterMenu()
{
	KZOptNode *cat = KZ::menu::AddCategory("Menu - Misc", "misc");
	KZ::menu::AddChoice(cat, "Menu - Mode", GetModeChoices, GetCurrentMode, PickMode);
	KZ::menu::SetItemPref(cat, "preferredMode", KZOptStorage::Str);
	KZ::menu::AddChoice(cat, "Menu - Styles", GetStyleChoices, NULL, PickStyle);
	KZ::menu::SetItemPref(cat, "preferredStyles", KZOptStorage::Str);
	KZ::menu::SetItemDivider(cat);
	KZ::menu::AddChoice(cat, "Menu - Pistol", GetPistolChoices, GetCurrentPistol, PickPistol);
	KZ::menu::SetItemPref(cat, "preferredPistol", KZOptStorage::Str, 0, "weapon_usp_silencer");
	KZ::menu::AddChoice(cat, "Menu - Beam", GetBeamChoices, GetCurrentBeam, PickBeam);
	KZ::menu::SetItemPref(cat, "desiredBeamType", KZOptStorage::Int, KZBeamService::BEAM_NONE);
	KZ::menu::AddVector(cat, "Menu - Beam Offset", "beamOffset", KZBeamService::defaultOffset, -64, 64);
	KZ::menu::SetItemSubtext(cat, "Menu - Beam Offset Sub");
	KZ::menu::AddChoice(cat, "Menu - Language", GetLanguageChoices, GetCurrentLanguage, PickLanguage);
	KZ::menu::SetItemPref(cat, "preferredLanguage", KZOptStorage::Str);
	KZ::menu::SetItemDivider(cat);
	KZ::menu::AddActionToggle(cat, "Menu - Hide Other Players", GetHideOtherPlayersState, ToggleHideOtherPlayers);
	KZ::menu::SetItemPref(cat, "hideOtherPlayers", KZOptStorage::Bool);
	KZ::menu::AddActionToggle(cat, "Menu - Hide Weapon", GetHideWeaponState, ToggleHideWeapon);
	KZ::menu::SetItemPref(cat, "hideWeapon", KZOptStorage::Bool);
	KZ::menu::AddToggle(cat, "Menu - Hide Legs", "hideLegs", false);
	KZ::menu::AddToggle(cat, "Menu - Show Tips", "showTips", true);
	// The bounds come from the server config and it is already loaded by the time services register.
	KZ::menu::AddSize(cat, "Menu - FOV", "fov", KZFOVService::GetDefaultFOV(), KZFOVService::GetMinFOV(), KZFOVService::GetMaxFOV());
	KZ::menu::SetItemPref(cat, "fov", KZOptStorage::Int);
	KZ::menu::SetItemUnit(cat, "");
}

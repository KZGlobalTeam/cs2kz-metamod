#include "kz_style.h"

#include "filesystem/ifilesystem.h"

#include "utils/utils.h"
#include "interfaces/interfaces.h"

#include "utils/simplecmds.h"
#include "../db/kz_db.h"
#include "kz/mode/kz_mode.h"
#include "../timer/kz_timer.h"
#include "../language/kz_language.h"
#include "../option/kz_option.h"
#include "../telemetry/kz_telemetry.h"
#include "../profile/kz_profile.h"

#include "utils/plat.h"
#include <algorithm>

static_global KZStyleManager styleManager;

static_function bool HasStyle(const std::vector<std::string> &styles, const char *name)
{
	return std::find(styles.begin(), styles.end(), name) != styles.end();
}

KZStyleManager *g_pKZStyleManager = &styleManager;
static_global std::vector<KZStyleManager::StylePluginInfo> styleInfos;

const std::vector<KZStyleManager::StylePluginInfo> &KZStyleManager::GetStyles()
{
	return styleInfos;
}

static_global class KZDatabaseServiceEventListener_Styles : public KZDatabaseServiceEventListener
{
public:
	virtual void OnDatabaseSetup() override;
} databaseEventListener;

static_global class KZOptionServiceEventListener_Styles : public KZOptionServiceEventListener
{
	virtual void OnPlayerPreferencesLoaded(KZPlayer *player) override;
} optionEventListener;

void KZ::style::InitStyleManager()
{
	static_persist bool initialized = false;
	if (initialized)
	{
		return;
	}
	KZDatabaseService::RegisterEventListener(&databaseEventListener);
	KZOptionService::RegisterEventListener(&optionEventListener);
	initialized = true;
}

void KZ::style::LoadStylePlugins()
{
	char buffer[1024];
	g_SMAPI->PathFormat(buffer, sizeof(buffer), "addons/cs2kz/styles/*%s", MODULE_EXT);
	FileFindHandle_t findHandle = {};
	const char *output = g_pFullFileSystem->FindFirstEx(buffer, "GAME", &findHandle);
	if (output)
	{
		int ret;
		ISmmPluginManager *pluginManager = (ISmmPluginManager *)g_SMAPI->MetaFactory(MMIFACE_PLMANAGER, &ret, 0);
		if (ret == META_IFACE_FAILED)
		{
			return;
		}
		char error[256];
		char fullPath[1024];
		do
		{
			g_SMAPI->PathFormat(fullPath, sizeof(fullPath), "%s/addons/cs2kz/styles/%s", g_SMAPI->GetBaseDir(), output);
			bool already = false;
			pluginManager->Load(fullPath, g_PLID, already, error, sizeof(error));
			output = g_pFullFileSystem->FindNext(findHandle);
		} while (output);

		g_pFullFileSystem->FindClose(findHandle);
	}
}

void KZ::style::UpdateStyleDatabaseID(const std::string &name, i32 id)
{
	for (size_t i = 0; i < styleInfos.size(); i++)
	{
		if (!V_stricmp(styleInfos[i].longName, name.c_str()))
		{
			styleInfos[i].databaseID = id;
			break;
		}
	}
}

KZStyleManager::StylePluginInfo KZ::style::GetStyleInfo(KZStyleService *style)
{
	KZStyleManager::StylePluginInfo emptyInfo;
	if (!style)
	{
		KZ_LOG_WARN(LogChannel::Style, "Warning: Getting style info from a nullptr!\n");
		return emptyInfo;
	}
	for (size_t i = 0; i < styleInfos.size(); i++)
	{
		if (!V_stricmp(style->GetStyleName(), styleInfos[i].longName))
		{
			return styleInfos[i];
		}
	}
	return emptyInfo;
}

KZStyleManager::StylePluginInfo KZ::style::GetStyleInfo(const std::string &styleName)
{
	KZStyleManager::StylePluginInfo emptyInfo;
	if (styleName.empty())
	{
		KZ_LOG_WARN(LogChannel::Style, "Warning: Getting style info from an empty string!\n");
		return emptyInfo;
	}
	for (size_t i = 0; i < styleInfos.size(); i++)
	{
		if (KZ_STREQI(styleName.c_str(), styleInfos[i].shortName) || KZ_STREQI(styleName.c_str(), styleInfos[i].longName))
		{
			return styleInfos[i];
		}
	}
	return emptyInfo;
}

bool KZStyleManager::RegisterStyle(PluginId id, const char *shortName, const char *longName, StyleServiceFactory factory,
								   const char **incompatibleStyles, u32 incompatibleStylesCount)
{
	// clang-format off
	if (!shortName || V_strlen(shortName) == 0  || V_strlen(shortName) > 64
		|| !longName || V_strlen(longName) == 0 || V_strlen(longName) > 64)
	// clang-format on
	{
		return false;
	}
	StylePluginInfo *info = nullptr;
	for (size_t i = 0; i < styleInfos.size(); i++)
	{
		if (!V_stricmp(styleInfos[i].shortName, shortName) || !V_stricmp(styleInfos[i].longName, longName))
		{
			if (styleInfos[i].id > 0)
			{
				return false;
			}
			info = &styleInfos[i];
			break;
		}
	}

	// Add to the list otherwise and update the database for ID.
	if (!info)
	{
		info = &styleInfos.emplace_back();
		// Information about this style while the ID is -1 has to come from the database and needs no update.
		KZDatabaseService::InsertAndUpdateStyleIDs(longName, shortName);
	}
	*info = {id, shortName, longName, factory};

	ISmmPluginManager *pluginManager = (ISmmPluginManager *)g_SMAPI->MetaFactory(MMIFACE_PLMANAGER, nullptr, nullptr);
	const char *path;
	pluginManager->Query(id, &path, nullptr, nullptr);
	g_pKZUtils->GetFileMD5(path, info->md5, sizeof(info->md5));

	for (u32 i = 0; i < incompatibleStylesCount; i++)
	{
		info->incompatibleStyles.push_back(incompatibleStyles[i]);
	}

	return true;
}

void KZStyleManager::UnregisterStyle(PluginId id)
{
	for (size_t styleIdx = 0; styleIdx < styleInfos.size(); styleIdx++)
	{
		if (styleInfos[styleIdx].id == id)
		{
			for (KZPlayer *player : g_pKZPlayerManager->GetAllSlots())
			{
				for (size_t svcIdx = 0; svcIdx < player->styleServices.size(); svcIdx++)
				{
					if (!V_stricmp(player->styleServices[svcIdx]->GetStyleName(), styleInfos[styleIdx].longName)
						|| !V_stricmp(player->styleServices[svcIdx]->GetStyleShortName(), styleInfos[styleIdx].shortName))
					{
						this->RemoveStyle(player, styleInfos[styleIdx].longName, false, true);
						break;
					}
				}
			}
			styleInfos[styleIdx].id = -1;
			styleInfos[styleIdx].md5[0] = 0;
			styleInfos[styleIdx].factory = nullptr;
			styleInfos[styleIdx].incompatibleStyles.clear();
			break;
		}
	}
}

void KZStyleManager::Cleanup()
{
	int ret;
	ISmmPluginManager *pluginManager = (ISmmPluginManager *)g_SMAPI->MetaFactory(MMIFACE_PLMANAGER, &ret, 0);
	if (ret == META_IFACE_FAILED)
	{
		return;
	}
	char error[256];
	for (size_t i = 0; i < styleInfos.size(); i++)
	{
		if (styleInfos[i].id <= 0)
		{
			continue;
		}
		pluginManager->Unload(styleInfos[i].id, true, error, sizeof(error));
	}
}

void KZStyleManager::AddStyle(KZPlayer *player, const char *styleName, bool silent, bool updatePreference)
{
	// Don't add a style if it doesn't exist.
	// Print a list of styles to the client instead.
	if (!styleName || !V_stricmp("", styleName))
	{
		player->languageService->PrintChat(true, false, "Add Style Command Usage");
		// clang-format off
		KZStyleManager::PrintAllStyles(player);
		return;
		// clang-format on
	}

	if (!player->timerService->CheckSafeguard(!silent))
	{
		return;
	}

	for (size_t i = 0; i < player->styleServices.size(); i++)
	{
		if (!V_stricmp(player->styleServices[i]->GetStyleName(), styleName) || !V_stricmp(player->styleServices[i]->GetStyleShortName(), styleName))
		{
			player->languageService->PrintChat(true, false, "Style Already Active", styleName);
			return;
		}
	}

	StylePluginInfo info;

	for (size_t i = 0; i < styleInfos.size(); i++)
	{
		if (V_stricmp(styleInfos[i].shortName, styleName) == 0 || V_stricmp(styleInfos[i].longName, styleName) == 0)
		{
			info = styleInfos[i];
			break;
		}
	}
	if (!info.factory)
	{
		if (!silent)
		{
			player->languageService->PrintChat(true, false, "Style Not Available", styleName);
		}
		return;
	}

	for (size_t i = 0; i < player->styleServices.size(); i++)
	{
		// clang-format off
		if (HasStyle(info.incompatibleStyles, player->styleServices[i]->GetStyleName())
			|| HasStyle(info.incompatibleStyles, player->styleServices[i]->GetStyleShortName())
			|| !player->styleServices[i]->IsCompatibleWithStyle(info.shortName)
			|| !player->styleServices[i]->IsCompatibleWithStyle(info.longName))
		// clang-format on
		{
			player->languageService->PrintChat(true, false, "Style Conflict", styleName, player->styleServices[i]->GetStyleName());
			return;
		}
	}
	player->styleServices.push_back(info.factory(player));
	player->timerService->TimerStop();
	player->styleServices.back()->Init();
	if (updatePreference)
	{
		player->optionService->SetPreferenceStr("preferredStyles", styleManager.GetStylesString(player).c_str());
	}
	if (!silent)
	{
		player->languageService->PrintChat(true, false, "Style Added", info.longName);
	}

	player->profileService->UpdateClantag();
}

void KZStyleManager::RemoveStyle(KZPlayer *player, const char *styleName, bool silent, bool force, bool updatePreference)
{
	if (!styleName || !V_stricmp("", styleName))
	{
		player->languageService->PrintChat(true, false, "Remove Style Command Usage");
		return;
	}

	if (!force && !player->timerService->CheckSafeguard(!silent))
	{
		return;
	}

	for (size_t i = 0; i < player->styleServices.size(); i++)
	{
		auto style = player->styleServices[i];
		if (!V_stricmp(style->GetStyleName(), styleName) || !V_stricmp(style->GetStyleShortName(), styleName))
		{
			player->timerService->TimerStop();
			style->Cleanup();
			if (!silent)
			{
				player->languageService->PrintChat(true, false, "Style Removed", style->GetStyleName());
			}
			player->styleServices.erase(player->styleServices.begin() + i);
			delete style;
			if (updatePreference)
			{
				player->optionService->SetPreferenceStr("preferredStyles", styleManager.GetStylesString(player).c_str());
			}
			return;
		}
	}
	if (!silent)
	{
		player->languageService->PrintChat(true, false, "Style Not Active", styleName);
	}

	player->profileService->UpdateClantag();
}

void KZStyleManager::ToggleStyle(KZPlayer *player, const char *styleName, bool silent, bool updatePreference)
{
	// Don't change style if it doesn't exist.
	// Print a list of styles to the client instead.
	if (!styleName || !V_stricmp("", styleName))
	{
		player->languageService->PrintChat(true, false, "Toggle Style Command Usage");
		KZStyleManager::PrintAllStyles(player);
		return;
	}

	if (!player->timerService->CheckSafeguard(!silent))
	{
		return;
	}

	// Try to remove styles first
	for (size_t i = 0; i < player->styleServices.size(); i++)
	{
		auto style = player->styleServices[i];
		if (!V_stricmp(style->GetStyleName(), styleName) || !V_stricmp(style->GetStyleShortName(), styleName))
		{
			player->timerService->TimerStop();
			style->Cleanup();
			if (!silent)
			{
				player->languageService->PrintChat(true, false, "Style Removed", style->GetStyleName());
			}
			player->styleServices.erase(player->styleServices.begin() + i);
			delete style;
			if (updatePreference)
			{
				player->optionService->SetPreferenceStr("preferredStyles", styleManager.GetStylesString(player).c_str());
			}
			return;
		}
	}
	StylePluginInfo info;

	for (size_t i = 0; i < styleInfos.size(); i++)
	{
		if (V_stricmp(styleInfos[i].shortName, styleName) == 0 || V_stricmp(styleInfos[i].longName, styleName) == 0)
		{
			info = styleInfos[i];
			break;
		}
	}
	if (!info.factory)
	{
		if (!silent)
		{
			player->languageService->PrintChat(true, false, "Style Not Available", styleName);
		}
		return;
	}

	for (size_t i = 0; i < player->styleServices.size(); i++)
	{
		// clang-format off
		if (HasStyle(info.incompatibleStyles, player->styleServices[i]->GetStyleName())
			|| HasStyle(info.incompatibleStyles, player->styleServices[i]->GetStyleShortName())
			|| !player->styleServices[i]->IsCompatibleWithStyle(info.shortName)
			|| !player->styleServices[i]->IsCompatibleWithStyle(info.longName))
		// clang-format on
		{
			player->languageService->PrintChat(true, false, "Style Conflict", styleName, player->styleServices[i]->GetStyleName());
			return;
		}
	}
	player->styleServices.push_back(info.factory(player));
	player->timerService->TimerStop();
	player->styleServices.back()->Init();
	if (updatePreference)
	{
		player->optionService->SetPreferenceStr("preferredStyles", styleManager.GetStylesString(player).c_str());
	}
	if (!silent)
	{
		player->languageService->PrintChat(true, false, "Style Added", info.longName);
	}

	player->profileService->UpdateClantag();
}

void KZStyleManager::ClearStyles(KZPlayer *player, bool silent, bool updatePreference)
{
	if (!player->styleServices.empty())
	{
		player->timerService->TimerStop();
	}
	for (size_t i = 0; i < player->styleServices.size(); i++)
	{
		player->styleServices[i]->Cleanup();
	}
	for (KZStyleService *style : player->styleServices)
	{
		delete style;
	}
	player->styleServices.clear();
	if (updatePreference)
	{
		player->optionService->SetPreferenceStr("preferredStyles", styleManager.GetStylesString(player).c_str());
	}
	if (!silent)
	{
		player->languageService->PrintChat(true, false, "Styles Cleared");
	}

	player->profileService->UpdateClantag();
}

void KZStyleManager::RefreshStyles(KZPlayer *player, bool updatePreference)
{
	std::vector<StylePluginInfo> styles;
	for (size_t i = 0; i < player->styleServices.size(); i++)
	{
		styles.push_back(KZ::style::GetStyleInfo(player->styleServices[i]->GetStyleName()));
	}
	KZStyleManager::ClearStyles(player, true, updatePreference);
	for (const StylePluginInfo &style : styles)
	{
		KZStyleManager::AddStyle(player, style.longName, true, updatePreference);
	}
}

std::string KZStyleManager::GetStylesString(KZPlayer *player)
{
	std::string result;
	for (size_t i = 0; i < player->styleServices.size(); i++)
	{
		if (i > 0)
		{
			result += ",";
		}
		result += player->styleServices[i]->GetStyleName();
	}
	return result;
}

void KZStyleManager::PrintActiveStyles(KZPlayer *player)
{
	std::string styles = "";
	for (size_t i = 0; i < player->styleServices.size(); i++)
	{
		styles += player->styleServices[i]->GetStyleName();
		if (i != player->styleServices.size() - 1)
		{
			styles += ", ";
		}
	}
	player->languageService->PrintChat(true, false, "Current Styles", styles.c_str());
}

void KZStyleManager::PrintAllStyles(KZPlayer *player)
{
	player->languageService->PrintConsole(false, false, "Possible Styles");
	for (size_t i = 0; i < styleInfos.size(); i++)
	{
		if (styleInfos[i].id < 0)
		{
			continue;
		}
		// clang-format off
		player->PrintConsole(false, false,
			"%s (%s)",
			styleInfos[i].longName,
			styleInfos[i].shortName
		);
		// clang-format on
	}
}

void KZDatabaseServiceEventListener_Styles::OnDatabaseSetup()
{
	for (size_t i = 0; i < styleInfos.size(); i++)
	{
		if (styleInfos[i].databaseID == -1)
		{
			KZDatabaseService::InsertAndUpdateStyleIDs(styleInfos[i].longName, styleInfos[i].shortName);
		}
	}
	KZDatabaseService::UpdateStyleIDs();
}

SCMD(kz_style, SCFL_MODESTYLE)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);
	if (args->ArgC() == 1)
	{
		styleManager.PrintActiveStyles(player);
		return true;
	}
	if (args->Arg(1)[0] == '+')
	{
		const char *styleName = args->Arg(1) + 1;
		styleManager.AddStyle(player, styleName);
	}
	else if (args->Arg(1)[0] == '-')
	{
		const char *styleName = args->Arg(1) + 1;
		styleManager.RemoveStyle(player, styleName);
	}
	else
	{
		styleManager.ToggleStyle(player, args->Arg(1));
	}
	return true;
}

SCMD(kz_togglestyle, SCFL_MODESTYLE)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);
	styleManager.ToggleStyle(player, args->Arg(1));
	return true;
}

SCMD(kz_addstyle, SCFL_MODESTYLE)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);
	styleManager.AddStyle(player, args->Arg(1));
	return true;
}

SCMD(kz_removestyle, SCFL_MODESTYLE)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);
	styleManager.RemoveStyle(player, args->Arg(1));
	return true;
}

SCMD(kz_clearstyles, SCFL_MODESTYLE)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);
	styleManager.ClearStyles(player);
	return true;
}

void KZOptionServiceEventListener_Styles::OnPlayerPreferencesLoaded(KZPlayer *player)
{
	std::string styles = player->optionService->GetPreferenceStr("preferredStyles", KZOptionService::GetOptionStr("defaultStyles"));
	// Give up changing styles if the player is already in the server for a while.
	if (player->telemetryService->GetTimeInServer() < 30.0f && !player->timerService->GetTimerRunning())
	{
		styleManager.ClearStyles(player, true, false);
		for (const std::string &style : utils::Split(styles, ','))
		{
			// Applying the loaded preference is not a change to it and writing it back would mark it as one.
			styleManager.AddStyle(player, style.c_str(), false, false);
		}
	}
}

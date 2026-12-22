#include "cs2kz.h"

#include "src/common.h"
#include "utils/utils.h"
#include "utils/ctimer.h"
#include "kz/kz.h"
#include "utils/simplecmds.h"

#include "kz/anticheat/kz_anticheat.h"
#include "kz/checkpoint/kz_checkpoint.h"
#include "kz/jumpstats/kz_jumpstats.h"
#include "kz/quiet/kz_quiet.h"
#include "kz/mode/kz_mode.h"
#include "kz/language/kz_language.h"
#include "kz/style/kz_style.h"
#include "kz/mappingapi/kz_mappingapi.h"
#include "kz/noclip/kz_noclip.h"
#include "kz/hud/kz_hud.h"
#include "kz/option/kz_option.h"
#include "kz/spec/kz_spec.h"
#include "kz/goto/kz_goto.h"
#include "kz/telemetry/kz_telemetry.h"
#include "kz/timer/kz_timer.h"
#include "kz/tip/kz_tip.h"
#include "kz/profile/kz_profile.h"
#include "kz/pistol/kz_pistol.h"
#include "kz/racing/kz_racing.h"
#include "kz/away/kz_away.h"

#include "sdk/gamerules.h"
#include "sdk/physicsgamesystem.h"
#include "sdk/entity/cbasetrigger.h"
#include "sdk/cskeletoninstance.h"

#define RESTART_CHECK_INTERVAL 1800.0f
#define AWAY_RESTART_DELAY     3600.0
static_global CTimer<> *mapRestartTimer;

SCMD(kz_hidelegs, SCFL_PLAYER | SCFL_PREFERENCE)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);
	player->ToggleHideLegs();
	if (player->optionService->GetPreferenceBool("hideLegs"))
	{
		player->languageService->PrintChat(true, false, "Quiet Option - Hide Player Legs - Enable");
	}
	else
	{
		player->languageService->PrintChat(true, false, "Quiet Option - Hide Player Legs - Disable");
	}
	return true;
}

SCMD(kz_hide, SCFL_PLAYER | SCFL_PREFERENCE)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);
	player->quietService->ToggleHide();
	if (player->quietService->hideOtherPlayers)
	{
		player->languageService->PrintChat(true, false, "Quiet Option - Show Players - Disable");
	}
	else
	{
		player->languageService->PrintChat(true, false, "Quiet Option - Show Players - Enable");
	}
	return true;
}

SCMD(kz_end, SCFL_MAP)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);

	bool shouldTeleport = false;
	Vector tpOrigin;
	QAngle tpAngles;
	// We first check whether the course name the player specified is valid.
	if (V_strlen(args->ArgS()) > 0)
	{
		std::string courseArg = utils::Trim(args->ArgS());
		const KZCourseDescriptor *course = nullptr;
		if (utils::IsNumeric(courseArg.c_str()))
		{
			course = KZ::course::GetCourseByCourseID(atoi(courseArg.c_str()));
		}
		else
		{
			course = KZ::course::GetCourse(courseArg.c_str(), false, true);
		}

		if (!course || !course->hasEndPosition)
		{
			player->languageService->PrintChat(true, false, "No End Position For Course", courseArg.c_str());
			return true;
		}
		tpOrigin = course->endPosition;
		tpAngles = course->endAngles;
		shouldTeleport = true;
	}
	else if (player->timerService->GetCourse())
	{
		if (player->timerService->GetCourse()->hasEndPosition)
		{
			tpOrigin = player->timerService->GetCourse()->endPosition;
			tpAngles = player->timerService->GetCourse()->endAngles;
			shouldTeleport = true;
		}
		else
		{
			std::string courseName = player->timerService->GetCourse()->GetName();
			player->languageService->PrintChat(true, false, "No End Position For Course", courseName.c_str());
			return true;
		}
	}

	// !r should send the player to the end of the map's only course if we have no active course.
	else if (KZ::course::GetCourseCount() == 1)
	{
		const KZCourseDescriptor *descriptor = KZ::course::GetFirstCourse();
		if (descriptor->hasEndPosition)
		{
			tpOrigin = descriptor->endPosition;
			tpAngles = descriptor->endAngles;
			shouldTeleport = true;
		}
		else
		{
			std::string courseName = KZ::course::GetFirstCourse()->GetName();
			player->languageService->PrintChat(true, false, "No End Position For Course", courseName.c_str());
		}
	}
	else
	{
		player->languageService->PrintChat(true, false, "No Active Course");
		return true;
	}

	if (shouldTeleport)
	{
		if (!player->timerService->CheckSafeguard())
		{
			return true;
		}
		player->timerService->TimerStop();
		player->awayService->RestorePersistentPawn();
		if (player->GetPlayerPawn()->IsAlive())
		{
			if (player->noclipService->IsNoclipping())
			{
				player->noclipService->DisableNoclip();
				player->noclipService->HandleNoclip();
			}
		}
		else
		{
			KZ::misc::JoinTeam(player, CS_TEAM_CT, false);
		}
		player->Teleport(&tpOrigin, &tpAngles, &vec3_origin);
	}
	return true;
}

void KZ::misc::HandleTeleportToCourse(KZPlayer *player, const CCommand *args)
{
	const KZCourseDescriptor *startPosCourse = nullptr;
	// We first check whether the course name the player specified is valid.
	if (V_strlen(args->ArgS()) > 0)
	{
		// Trim whitespace
		std::string courseArg = utils::Trim(args->ArgS());
		if (utils::IsNumeric(courseArg.c_str()))
		{
			i32 courseID = atoi(courseArg.c_str());
			startPosCourse = KZ::course::GetCourseByCourseID(courseID);
		}
		else
		{
			startPosCourse = KZ::course::GetCourse(courseArg.c_str(), false, true);
		}

		if (!startPosCourse || !startPosCourse->hasStartPosition)
		{
			player->languageService->PrintChat(true, false, "No Start Position For Course", courseArg.c_str());
			return;
		}
	}
	KZ::misc::TeleportToCourse(player, startPosCourse);
}

void KZ::misc::TeleportToCourse(KZPlayer *player, const KZCourseDescriptor *startPosCourse)
{
	if (!player->timerService->CheckSafeguardRestart())
	{
		return;
	}

	player->timerService->OnTeleportToStart();
	player->awayService->RestorePersistentPawn();
	if (player->GetPlayerPawn()->IsAlive())
	{
		// Fix players spawning 500u under spawn positions.
		if (player->noclipService->IsNoclipping())
		{
			player->noclipService->DisableNoclip();
			player->noclipService->HandleNoclip();
		}
	}
	else
	{
		KZ::misc::JoinTeam(player, CS_TEAM_CT, false);
	}

	if (startPosCourse)
	{
		player->Teleport(&startPosCourse->startPosition, &startPosCourse->startAngles, &vec3_origin);
		return;
	}

	// Then prioritize custom start position.
	if (player->checkpointService->HasCustomStartPosition())
	{
		player->checkpointService->TpToStartPosition();
		return;
	}

	// We try to get the start position of the current course if we have no custom start position.
	if (player->timerService->GetCourse())
	{
		if (player->timerService->GetCourse()->hasStartPosition)
		{
			player->Teleport(&player->timerService->GetCourse()->startPosition, &player->timerService->GetCourse()->startAngles, &vec3_origin);
			return;
		}
	}

	// !r should send the player to the map's only course if we have no active course.
	if (KZ::course::GetCourseCount() == 1)
	{
		const KZCourseDescriptor *descriptor = KZ::course::GetFirstCourse();
		if (descriptor && descriptor->hasStartPosition)
		{
			player->Teleport(&descriptor->startPosition, &descriptor->startAngles, &vec3_origin);
			return;
		}
	}

	// We just try to find any valid spawn if this fails.
	Vector spawnOrigin;
	QAngle spawnAngles;
	if (utils::FindValidSpawn(spawnOrigin, spawnAngles))
	{
		player->Teleport(&spawnOrigin, &spawnAngles, &vec3_origin);
		return;
	}

	// Attempt to just find any spawn at all and ignore stuck checks.
	if (utils::FindValidSpawn(spawnOrigin, spawnAngles, true))
	{
		player->Teleport(&spawnOrigin, &spawnAngles, &vec3_origin);
		return;
	}

	// Just respawn the player as a last resort.
	player->GetPlayerPawn()->Respawn();
	player->pistolService->UpdatePistol();
}

SCMD(kz_restart, SCFL_TIMER | SCFL_MAP)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);
	KZ::misc::HandleTeleportToCourse(player, args);
	return true;
}

SCMD_LINK(kz_r, kz_restart);

SCMD(kz_lj, SCFL_JUMPSTATS | SCFL_MAP)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);

	Vector destPos;
	QAngle destAngles;
	if (g_pMappingApi->GetJumpstatArea(destPos, destAngles))
	{
		if (!player->timerService->CheckSafeguard())
		{
			return true;
		}
		player->timerService->TimerStop();
		player->Teleport(&destPos, &destAngles, &vec3_origin);
	}
	else
	{
		player->languageService->PrintChat(true, false, "No Jumpstat Area Found", args->ArgS());
	}

	return true;
}

SCMD_LINK(kz_ljarea, kz_lj);
SCMD_LINK(kz_jsarea, kz_lj);

SCMD(kz_playercheck, SCFL_PLAYER)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);
	KZPlayer *targetPlayer = nullptr;
	if (args->ArgC() < 2)
	{
		targetPlayer = player;
	}
	else
	{
		for (KZPlayer *otherPlayer : g_pKZPlayerManager->GetInGamePlayers())
		{
			if (V_stristr(otherPlayer->GetName(), args->ArgS()))
			{
				targetPlayer = otherPlayer;
				break;
			}
		}
	}
	if (!targetPlayer)
	{
		player->languageService->PrintChat(true, false, "Error Message (Player Not Found)", args->ArgS());
		return true;
	}
	player->languageService->PrintChat(
		true, false, targetPlayer->IsAuthenticated() ? "Player Authenticated (Steam)" : "Player Not Authenticated (Steam)", targetPlayer->GetName());
	return true;
}

SCMD_LINK(kz_pc, kz_playercheck);

static_function void CloseTeamMenu(KZPlayer *player)
{
	IGameEvent *event = interfaces::pGameEventManager->CreateEvent("entity_killed");
	if (event)
	{
		event->SetInt("entindex_killed", player->GetPlayerPawn()->entindex());
		IGameEventListener2 *listener = g_pKZUtils->GetLegacyGameEventListener(player->GetPlayerSlot());
		if (listener)
		{
			listener->FireGameEvent(event);
		}
		interfaces::pGameEventManager->FreeEvent(event);
	}
}

SCMD(jointeam, SCFL_HIDDEN)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);
	int newTeam = atoi(args->Arg(1));
	bool spectating = newTeam == CS_TEAM_SPECTATOR || newTeam == CS_TEAM_NONE;
	if (spectating)
	{
		if (!player->awayService->CanSpectateWithPersistentPawn() && !player->timerService->GetPaused() && !player->timerService->CanPause())
		{
			CloseTeamMenu(player);
			return true;
		}
	}
	// Leaving spectate keeps the run like it does for a spectator without a pawn.
	else if (player->IsAlive() && !player->awayService->IsObservingWithPersistentPawn() && !player->timerService->CheckSafeguard())
	{
		CloseTeamMenu(player);
		return true;
	}
	bool wasSpectating = player->awayService->IsObservingWithPersistentPawn();
	KZ::misc::JoinTeam(player, newTeam, true);
	// A spectator with a persistent pawn starts with a free camera where the player was if there is no target.
	if (spectating && !wasSpectating && player->awayService->IsObservingWithPersistentPawn())
	{
		player->specService->SpectatePlayer(player, true);
	}
	return true;
}

SCMD(switchhands, SCFL_HIDDEN)
{
	KZPlayer *player = g_pKZPlayerManager->ToPlayer(controller);
	return false;
}

SCMD_LINK(switchhandsleft, switchhands);
SCMD_LINK(switchhandsright, switchhands);

static_function f64 CheckRestart()
{
	// Away players do not count as connected.
	// An empty server keeps its map until each of them has been gone an hour.
	f64 awayTimeLeft = KZAwayService::GetAwayTimeLeft(AWAY_RESTART_DELAY);
	if (awayTimeLeft > 0.0)
	{
		return Min(awayTimeLeft, (f64)RESTART_CHECK_INTERVAL);
	}
	utils::ResetMapIfEmpty();
	return RESTART_CHECK_INTERVAL;
}

void KZ::misc::Init()
{
	KZ::misc::RegisterMenu();
	KZ::misc::EnforceTimeLimit();
	mapRestartTimer = StartTimer(CheckRestart, RESTART_CHECK_INTERVAL, true, true);
	CConVarRef<int32> sv_infinite_ammo("sv_infinite_ammo");
	if (sv_infinite_ammo.IsValidRef() && sv_infinite_ammo.IsConVarDataAvailable())
	{
		sv_infinite_ammo.RemoveFlags(FCVAR_CHEAT);
	}
	CConVarRef<CUtlString> bot_stop("bot_stop");
	if (bot_stop.IsValidRef() && bot_stop.IsConVarDataAvailable())
	{
		bot_stop.RemoveFlags(FCVAR_CHEAT);
	}
}

void KZ::misc::JoinTeam(KZPlayer *player, int newTeam, bool restorePos)
{
	int currentTeam = player->GetController()->GetTeam();

	// Don't use CS_TEAM_NONE
	if (newTeam == CS_TEAM_NONE)
	{
		newTeam = CS_TEAM_SPECTATOR;
	}

	if (player->awayService->IsObservingWithPersistentPawn())
	{
		if (newTeam == CS_TEAM_SPECTATOR)
		{
			return;
		}
		// Coming back picks the persistent pawn up again.
		// The other team takes the pawn over alive instead of respawning it so nothing the map did to it is undone.
		player->awayService->RestorePersistentPawn();
		if (newTeam != player->GetController()->GetTeam())
		{
			player->GetController()->SwitchTeam(newTeam);
		}
		player->quietService->SendFullUpdate();
		player->tipService->OnPlayerJoinTeam(newTeam);
		return;
	}

	if (newTeam == CS_TEAM_SPECTATOR && currentTeam != CS_TEAM_SPECTATOR && player->awayService->CanSpectateWithPersistentPawn())
	{
		player->awayService->StartSpectating();
		player->quietService->SendFullUpdate();
	}
	else if (newTeam == CS_TEAM_SPECTATOR && currentTeam != CS_TEAM_SPECTATOR)
	{
		if (currentTeam != CS_TEAM_NONE)
		{
			player->specService->SavePosition();
		}

		if (!player->timerService->GetPaused() && !player->timerService->CanPause())
		{
			player->timerService->TimerStop();
		}
		player->GetController()->ChangeTeam(CS_TEAM_SPECTATOR);
		player->quietService->SendFullUpdate();
	}
	else if (newTeam == CS_TEAM_CT && currentTeam != CS_TEAM_CT || newTeam == CS_TEAM_T && currentTeam != CS_TEAM_T)
	{
		if (player->GetPlayerPawn())
		{
			player->GetPlayerPawn()->CommitSuicide(false, true);
		}
		player->GetController()->SwitchTeam(newTeam);
		player->GetController()->Respawn();
		if (restorePos && player->specService->HasSavedPosition())
		{
			player->specService->LoadPosition();
		}
		else
		{
			player->timerService->TimerStop();
			// Just joining a team alone can put you into weird invalid spawns.
			// Need to teleport the player to a valid one.
			Vector spawnOrigin {};
			QAngle spawnAngles {};
			if (utils::FindValidSpawn(spawnOrigin, spawnAngles))
			{
				auto pawn = player->GetPlayerPawn();
				player->Teleport(&spawnOrigin, &spawnAngles, &vec3_origin);
				// CS2 doesn't properly initialize m_flWaterJumpTime on player spawn.
				// A player teleported on the very first tick of movement who loses the ground flag might get teleported to a random place.
				pawn->m_pWaterServices()->m_flWaterJumpTime(0.0f);
			}
		}
		player->specService->ResetSavedPosition();
	}

	// The pistol service doesn't need to do anything if the player doesn't join a playing team.
	if (newTeam >= CS_TEAM_T)
	{
		player->pistolService->OnPlayerJoinTeam();
	}
	player->tipService->OnPlayerJoinTeam(newTeam);
}

static_function void SanitizeMsg(const char *input, char *output, u32 size)
{
	int x = 0;
	for (int i = 0; input[i] != '\0'; i++)
	{
		if (x + 1 == size)
		{
			break;
		}

		int character = input[i];

		if (character > 0x10)
		{
			if (character == '\\')
			{
				output[x++] = character;
			}
			output[x++] = character;
		}
	}

	output[x] = '\0';
}

void KZ::misc::ProcessConCommand(ConCommandRef cmd, const CCommandContext &ctx, const CCommand &args)
{
	if (!GameEntitySystem())
	{
		return;
	}
	CPlayerSlot slot = ctx.GetPlayerSlot();

	CCSPlayerController *controller = (CCSPlayerController *)utils::GetController(slot);

	KZPlayer *player = NULL;

	if (!cmd.IsValidRef() || !controller || !(player = g_pKZPlayerManager->ToPlayer(controller)))
	{
		return;
	}
	const char *p {};
	const char *commandName = cmd.GetName();

	// Is it a chat message?
	if (!V_stricmp(commandName, "say") || !V_stricmp(commandName, "say_team"))
	{
		if (args.ArgC() < 2)
		{
			// no argument happens when the player just types "say" or "say_team" in console
			return;
		}
		// 3 cases:
		// say ""
		// say_team ""
		// say /<insert text>
		i32 argLen = strlen(args.ArgS());
		p = args.ArgS();
		bool wrappedInQuotes = false;
		if (args.ArgS()[0] == '"' && args.ArgS()[argLen - 1] == '"')
		{
			argLen -= 2;
			wrappedInQuotes = true;
			p += 1;
		}
		if (argLen < 1 || args[1][0] == SCMD_CHAT_SILENT_TRIGGER)
		{
			// arg is too short!
			return;
		}

		auto name = player->GetName();
		std::string text(p, strlen(p) - wrappedInQuotes);

		// We have to replace these CS2 quotes with normal quotes.
		size_t pos = 0;
		while ((pos = text.find("\xE2\x80\x8B", pos)) != std::string::npos)
		{
			text.replace(pos, 3, "\"");
		}

		std::string coloredPrefix = player->profileService->GetPrefix(true);
		std::string prefix = player->profileService->GetPrefix(false);
		std::string playerColor = player->anticheatService->isBanned ? "{grey}" : "{lime}";
		if (player->IsAlive())
		{
			utils::SayChat(player->GetController(), "%s %s%s{default}: %s", coloredPrefix.c_str(), playerColor.c_str(), name, text.c_str());
			utils::PrintConsoleAll("%s %s: %s", prefix.c_str(), name, text.c_str());
			KZ_LOG_INFO(LogChannel::General, "%s %s: %s\n", prefix.c_str(), name, text.c_str());
			player->racingService->SendChatMessage(text.c_str());
		}
		else
		{
			utils::SayChat(player->GetController(), "{grey}* %s %s%s{default}: %s", coloredPrefix.c_str(), playerColor.c_str(), name, text.c_str());
			utils::PrintConsoleAll("* %s %s: %s", prefix.c_str(), name, text.c_str());
			KZ_LOG_INFO(LogChannel::General, "* %s %s: %s\n", prefix.c_str(), name, text.c_str());
			player->racingService->SendChatMessage(text.c_str());
		}
	}

	return;
}

void KZ::misc::OnRoundStart()
{
	CCSGameRules *gameRules = g_pKZUtils->GetGameRules();
	if (gameRules)
	{
		gameRules->m_bGameRestart(true);
		gameRules->m_iRoundWinStatus(1);
		// Make sure that the round time is synchronized with the global time.
		gameRules->m_fRoundStartTime().SetTime(0.0f);
		gameRules->m_flGameStartTime().SetTime(0.0f);
	}
}

static_global bool clipsDrawn = false;
static_global bool triggersDrawn = false;

static_function void ResetOverlays()
{
	if (g_KZPlugin.loading)
	{
		return;
	}
	g_pKZUtils->ClearOverlays();
	clipsDrawn = false;
	triggersDrawn = false;
}

void OnDebugColorCvarChanged(CConVar<Color> *ref, CSplitScreenSlot nSlot, const Color *pNewValue, const Color *pOldValue)
{
	ResetOverlays();
}

void OnDebugCvarChanged(CConVar<bool> *ref, CSplitScreenSlot nSlot, const bool *bNewValue, const bool *bOldValue)
{
	ResetOverlays();
}

CConVar<bool> kz_showplayerclips("kz_showplayerclips", FCVAR_NONE, "Draw player clips (listen server only)", false, OnDebugCvarChanged);

CConVar<bool> kz_showtriggers("kz_showtriggers", FCVAR_NONE, "Draw triggers (listen server only)", false, OnDebugCvarChanged);

// clang-format off

CConVar<Color> kz_playerclip_color("kz_playerclip_color", FCVAR_NONE, "Color of player clips (rgba) drawn by kz_toggleplayerclips.", Color(0x80, 0, 0x80, 0xFF), OnDebugColorCvarChanged);
CConVar<Color> kz_trigger_teleport_color("kz_trigger_teleport_color", FCVAR_NONE, "Color of trigger_teleport (rgba) drawn by kz_showtriggers.", Color(255, 0, 255, 0x80), OnDebugColorCvarChanged);
CConVar<Color> kz_trigger_multiple_colors[KZTRIGGER_COUNT] = 
{
	{"kz_trigger_multiple_color", FCVAR_NONE, "Color of trigger_multiple (rgba) drawn by kz_showtriggers.", Color(255, 199, 105, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_modifiers_color", FCVAR_NONE, "Color of Mapping API's Modifiers trigger (rgba) drawn by kz_showtriggers.", Color(255, 255, 128, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_reset_checkpoints_color", FCVAR_NONE, "Color of Mapping API's Reset Checkpoints trigger (rgba) drawn by kz_showtriggers.", Color(255, 140, 204, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_single_bhop_reset_color", FCVAR_NONE, "Color of Mapping API's Single bhop reset trigger (rgba) drawn by kz_showtriggers.", Color(140, 255, 212, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_anti_bhop_color", FCVAR_NONE, "Color of Mapping API's Anti Bhop trigger (rgba) drawn by kz_showtriggers.", Color(255, 64, 64, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_start_zone_color", FCVAR_NONE, "Color of Mapping API's Start Zone trigger (rgba) drawn by kz_showtriggers.", Color(0, 255, 0, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_end_zone_color", FCVAR_NONE, "Color of Mapping API's End Zone trigger (rgba) drawn by kz_showtriggers.", Color(255, 0, 0, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_split_zone_color", FCVAR_NONE, "Color of Mapping API's Split Zone trigger (rgba) drawn by kz_showtriggers.", Color(0, 255, 228, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_checkpoint_zone_color", FCVAR_NONE, "Color of Mapping API's Checkpoint Zone trigger (rgba) drawn by kz_showtriggers.", Color(219, 255, 0, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_stage_zone_color", FCVAR_NONE, "Color of Mapping API's Stage Zone trigger (rgba) drawn by kz_showtriggers.", Color(255, 157, 0, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_general_teleport_color", FCVAR_NONE, "Color of Mapping API's General Teleport trigger (rgba) drawn by kz_showtriggers.", Color(230, 117, 255, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_multi_bhop_color", FCVAR_NONE, "Color of Mapping API's Multi Bhop trigger (rgba) drawn by kz_showtriggers.", Color(79, 31, 255, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_single_bhop_color", FCVAR_NONE, "Color of Mapping API's Single Bhop trigger (rgba) drawn by kz_showtriggers.", Color(31, 107, 255, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_sequential_bhop_color", FCVAR_NONE, "Color of Mapping API's Sequential Bhop trigger (rgba) drawn by kz_showtriggers.", Color(196, 84, 214, 0x80), OnDebugColorCvarChanged},
	{"kz_trigger_mappingapi_push_color", FCVAR_NONE, "Color of Mapping API's Push trigger (rgba) drawn by kz_showtriggers.", Color(155, 255, 0, 0x80), OnDebugColorCvarChanged},
};

// clang-format on

static_function void DrawClipMeshes(CPhysicsGameSystem *gs)
{
	if (clipsDrawn)
	{
		return;
	}
	const Color playerClipColor = kz_playerclip_color.Get();

	FOR_EACH_MAP(gs->m_PhysicsSpawnGroups, groupIndex)
	{
		CPhysicsGameSystem::PhysicsSpawnGroups_t &group = gs->m_PhysicsSpawnGroups[groupIndex];
		CPhysAggregateInstance *instance = group.m_pLevelAggregateInstance;
		if (!instance)
		{
			continue;
		}

		CPhysAggregateData *aggregateData = instance->aggregateData;
		if (!aggregateData)
		{
			KZ_LOG_DEBUG(LogChannel::Misc, "PhysicsSpawnGroup %i: No aggregate data found for instance %p\n", groupIndex, instance);
			continue;
		}

		FOR_EACH_VEC(aggregateData->m_Parts, partIndex)
		{
			const VPhysXBodyPart_t *part = aggregateData->m_Parts[partIndex];
			if (!part)
			{
				continue;
			}

			clipsDrawn = true;
			FOR_EACH_VEC(part->m_rnShape.m_hulls, hullIndex)
			{
				const RnHullDesc_t &hull = part->m_rnShape.m_hulls[hullIndex];
				const RnCollisionAttr_t &collisionAttr = aggregateData->m_CollisionAttributes[hull.m_nCollisionAttributeIndex];
				if (collisionAttr.HasInteractsAsLayer(LAYER_INDEX_CONTENTS_PLAYER_CLIP))
				{
					CTransform transform;
					transform.SetToIdentity();
					Ray_t ray;
					ray.Init(hull.m_Hull.m_Bounds.m_vMinBounds, hull.m_Hull.m_Bounds.m_vMaxBounds, hull.m_Hull.m_VertexPositions.Base(),
							 hull.m_Hull.m_VertexPositions.Count());
					g_pKZUtils->DebugDrawMesh(transform, ray, playerClipColor.r(), playerClipColor.g(), playerClipColor.b(), playerClipColor.a(),
											  true, false, -1.0f);
				}
			}

			FOR_EACH_VEC(part->m_rnShape.m_meshes, meshIndex)
			{
				const RnMeshDesc_t &mesh = part->m_rnShape.m_meshes[meshIndex];
				const RnCollisionAttr_t &collisionAttr = aggregateData->m_CollisionAttributes[mesh.m_nCollisionAttributeIndex];
				if (collisionAttr.HasInteractsAsLayer(LAYER_INDEX_CONTENTS_PLAYER_CLIP))
				{
					FOR_EACH_VEC(mesh.m_Mesh.m_Triangles, triangleIndex)
					{
						const RnTriangle_t &triangle = mesh.m_Mesh.m_Triangles[triangleIndex];
						g_pKZUtils->AddTriangleOverlay(mesh.m_Mesh.m_Vertices[triangle.m_nIndex[0]], mesh.m_Mesh.m_Vertices[triangle.m_nIndex[1]],
													   mesh.m_Mesh.m_Vertices[triangle.m_nIndex[2]], playerClipColor.r(), playerClipColor.g(),
													   playerClipColor.b(), playerClipColor.a(), false, -1.0f);
					}
				}
			}
		}
	}
}

static_function void DrawTriggers()
{
	if (triggersDrawn || !GameEntitySystem())
	{
		return;
	}
	EntityInstanceIter_t iter;
	for (CEntityInstance *pEnt = iter.First(); pEnt; pEnt = iter.Next())
	{
		if (V_strstr(pEnt->GetClassname(), "trigger_"))
		{
			CBaseTrigger *pTrigger = static_cast<CBaseTrigger *>(pEnt);
			CSkeletonInstance *pSkeleton = static_cast<CSkeletonInstance *>(pTrigger->m_CBodyComponent()->m_pSceneNode());
			CPhysAggregateInstance *pPhysInstance = pSkeleton ? (CPhysAggregateInstance *)pSkeleton->m_modelState().m_pVPhysicsAggregate() : nullptr;
			const KzTrigger *kzTrigger = KZ::mapapi::GetKzTrigger(pTrigger);
			Color triggerColor;
			if (KZ_STREQI(pEnt->GetClassname(), "trigger_teleport"))
			{
				triggerColor = kz_trigger_teleport_color.Get();
			}
			else if (kzTrigger)
			{
				triggerColor = kz_trigger_multiple_colors[kzTrigger->type].Get();
			}
			else
			{
				triggerColor = kz_trigger_multiple_colors[0].Get();
			}
			auto *aggregateData = pPhysInstance ? pPhysInstance->aggregateData : nullptr;
			if (!aggregateData)
			{
				KZ_LOG_DEBUG(LogChannel::Misc, "Trigger %i: No aggregate data found for instance %p\n", pTrigger->entindex(), pPhysInstance);
				continue;
			}
			FOR_EACH_VEC(aggregateData->m_Parts, i)
			{
				const VPhysXBodyPart_t *part = aggregateData->m_Parts[i];
				if (!part)
				{
					continue;
				}
				triggersDrawn = true;
				FOR_EACH_VEC(part->m_rnShape.m_hulls, j)
				{
					const RnHullDesc_t &hull = part->m_rnShape.m_hulls[j];
					const RnCollisionAttr_t &collisionAttr = aggregateData->m_CollisionAttributes[hull.m_nCollisionAttributeIndex];

					CTransform transform;
					transform.SetToIdentity();
					transform.m_vPosition = pTrigger->m_CBodyComponent()->m_pSceneNode()->m_vecAbsOrigin();
					transform.m_orientation = Quaternion(pTrigger->m_CBodyComponent()->m_pSceneNode()->m_angAbsRotation());
					Ray_t ray;
					ray.Init(hull.m_Hull.m_Bounds.m_vMinBounds, hull.m_Hull.m_Bounds.m_vMaxBounds, hull.m_Hull.m_VertexPositions.Base(),
							 hull.m_Hull.m_VertexPositions.Count());
					g_pKZUtils->DebugDrawMesh(transform, ray, triggerColor.r(), triggerColor.g(), triggerColor.b(), triggerColor.a(), true, false,
											  -1.0f);
				}
				FOR_EACH_VEC(part->m_rnShape.m_meshes, j)
				{
					const RnMeshDesc_t &mesh = part->m_rnShape.m_meshes[j];
					const RnCollisionAttr_t &collisionAttr = aggregateData->m_CollisionAttributes[mesh.m_nCollisionAttributeIndex];
					CTransform transform;
					transform.SetToIdentity();
					transform.m_vPosition = pTrigger->m_CBodyComponent()->m_pSceneNode()->m_vecAbsOrigin();
					transform.m_orientation = Quaternion(pTrigger->m_CBodyComponent()->m_pSceneNode()->m_angAbsRotation());
					FOR_EACH_VEC(mesh.m_Mesh.m_Triangles, k)
					{
						const RnTriangle_t &triangle = mesh.m_Mesh.m_Triangles[k];
						Vector tri[3] = {utils::TransformPoint(transform, mesh.m_Mesh.m_Vertices[triangle.m_nIndex[0]]),
										 utils::TransformPoint(transform, mesh.m_Mesh.m_Vertices[triangle.m_nIndex[1]]),
										 utils::TransformPoint(transform, mesh.m_Mesh.m_Vertices[triangle.m_nIndex[2]])};
						g_pKZUtils->AddTriangleOverlay(tri[0], tri[1], tri[2], triggerColor.r(), triggerColor.g(), triggerColor.b(), triggerColor.a(),
													   false, -1.0f);
					}
				}
			}
		}
	}
}

void KZ::misc::OnPhysicsGameSystemFrameBoundary(void *pThis)
{
	static_persist CPhysicsGameSystem *physicsGameSystem = nullptr;
	// Mark clips as not drawn because the map probably reloaded.
	if (pThis != physicsGameSystem)
	{
		physicsGameSystem = (CPhysicsGameSystem *)pThis;
		g_pKZUtils->ClearOverlays();
		clipsDrawn = false;
	}
	if (kz_showtriggers.Get())
	{
		DrawTriggers();
	}
	if (kz_showplayerclips.Get())
	{
		DrawClipMeshes(physicsGameSystem);
	}
}

void KZ::misc::OnActivateServer()
{
	KZ::misc::EnforceTimeLimit();
	g_pKZUtils->UpdateCurrentMapMD5();

	interfaces::pEngine->ServerCommand("exec cs2kz.cfg");
	KZ::misc::InitTimeLimit();

	// Restart round to ensure settings (e.g. mp_weapons_allow_map_placed) are applied
	interfaces::pEngine->ServerCommand("mp_restartgame 1");
	kz_showplayerclips.Set(false);
	kz_showtriggers.Set(false);
}

#include "kz.h"
#include "utils/utils.h"
#include "utils/ctimer.h"
#include "utils/hooks.h"
#include "utils/cvarquery.h"
#include "anticheat/kz_anticheat.h"
#include "away/kz_away.h"
#include "beam/kz_beam.h"
#include "checkpoint/kz_checkpoint.h"
#include "db/kz_db.h"
#include "hud/kz_hud.h"
#include "jumpstats/kz_jumpstats.h"
#include "language/kz_language.h"
#include "measure/kz_measure.h"
#include "option/menu/kz_menu.h"
#include "ui/kz_ui.h"
#include "mode/kz_mode.h"
#include "noclip/kz_noclip.h"
#include "option/kz_option.h"
#include "option/pref_registry.h"
#include "paint/kz_paint.h"
#include "progress/kz_progress.h"
#include "quiet/kz_quiet.h"
#include "spec/kz_spec.h"
#include "goto/kz_goto.h"
#include "style/kz_style.h"
#include "telemetry/kz_telemetry.h"
#include "timer/kz_timer.h"
#include "tip/kz_tip.h"
#include "trigger/kz_trigger.h"
#include "recording/kz_recording.h"
#include "replays/kz_replaysystem.h"
#include "racing/kz_racing.h"
#include "global/kz_global.h"
#include "global2/kz_global.h"
#include "profile/kz_profile.h"
#include "pistol/kz_pistol.h"
#include "fov/kz_fov.h"
#include "ztopwatch/kz_ztopwatch.h"

#include "sdk/datatypes.h"
#include "sdk/entity/cbasetrigger.h"
#include "vprof.h"
#include "steam/isteamgameserver.h"
#include "tier0/memdbgon.h"

// Same as GOKZ.
#define KZ_TURNBIND_COOLDOWN 0.3f

void KZPlayer::DestroyServices()
{
	// Runs first because no window stack may outlive the services whose windows it points at.
	delete this->uiService;
	this->uiService = nullptr;
	delete this->anticheatService;
	delete this->awayService;
	delete this->beamService;
	delete this->checkpointService;
	delete this->jumpstatsService;
	delete this->languageService;
	delete this->databaseService;
	delete this->quietService;
	delete this->hudService;
	delete this->specService;
	delete this->gotoService;
	delete this->timerService;
	delete this->optionService;
	delete this->paintService;
	delete this->progressService;
	delete this->noclipService;
	delete this->tipService;
	delete this->telemetryService;
	delete this->triggerService;
	delete this->recordingService;
	delete this->racingService;
	delete this->globalService;
	delete this->globalService2;
	delete this->measureService;
	delete this->menuService;
	delete this->profileService;
	delete this->pistolService;
	delete this->fovService;
	delete this->ztopwatchService;
	delete this->modeService;

	this->anticheatService = nullptr;
	this->beamService = nullptr;
	this->checkpointService = nullptr;
	this->jumpstatsService = nullptr;
	this->languageService = nullptr;
	this->databaseService = nullptr;
	this->quietService = nullptr;
	this->hudService = nullptr;
	this->specService = nullptr;
	this->gotoService = nullptr;
	this->timerService = nullptr;
	this->optionService = nullptr;
	this->paintService = nullptr;
	this->progressService = nullptr;
	this->noclipService = nullptr;
	this->tipService = nullptr;
	this->telemetryService = nullptr;
	this->triggerService = nullptr;
	this->recordingService = nullptr;
	this->racingService = nullptr;
	this->globalService = nullptr;
	this->globalService2 = nullptr;
	this->measureService = nullptr;
	this->menuService = nullptr;
	this->profileService = nullptr;
	this->pistolService = nullptr;
	this->fovService = nullptr;
	this->ztopwatchService = nullptr;
	this->modeService = nullptr;

	for (KZStyleService *style : this->styleServices)
	{
		delete style;
	}
	this->styleServices.clear();
}

void KZPlayer::Init()
{
	MovementPlayer::Init();

	this->DestroyServices();

	this->anticheatService = new KZAnticheatService(this);
	this->awayService = new KZAwayService(this);
	this->beamService = new KZBeamService(this);
	this->checkpointService = new KZCheckpointService(this);
	this->jumpstatsService = new KZJumpstatsService(this);
	this->databaseService = new KZDatabaseService(this);
	this->languageService = new KZLanguageService(this);
	this->noclipService = new KZNoclipService(this);
	this->quietService = new KZQuietService(this);
	this->hudService = new KZHUDService(this);
	this->specService = new KZSpecService(this);
	this->gotoService = new KZGotoService(this);
	this->timerService = new KZTimerService(this);
	this->optionService = new KZOptionService(this);
	this->paintService = new KZPaintService(this);
	this->progressService = new KZProgressService(this);
	this->tipService = new KZTipService(this);
	this->telemetryService = new KZTelemetryService(this);
	this->triggerService = new KZTriggerService(this);
	this->recordingService = new KZRecordingService(this);
	this->racingService = new KZRacingService(this);
	this->globalService = new KZGlobalService(this);
	this->globalService2 = new KZGlobalService2(this);
	this->measureService = new KZMeasureService(this);
	this->menuService = new KZMenuService(this);
	this->profileService = new KZProfileService(this);
	this->pistolService = new KZPistolService(this);
	this->fovService = new KZFOVService(this);
	this->ztopwatchService = new KZZtopwatchService(this);
	this->uiService = new KZUIService(this);

	KZ::mode::InitModeService(this);
}

void KZPlayer::Reset()
{
	MovementPlayer::Reset();

	this->lastCommandTime = 0.0f;
	this->lastTurnbindDirection = 0;
	this->turnbindStartTimes[0] = this->turnbindStartTimes[1] = -FLT_MAX;

	// Reset services that should not persist across player sessions.
	this->uiService->Reset();
	this->anticheatService->Reset();
	this->awayService->Reset();
	this->languageService->Reset();
	this->tipService->Reset();
	this->modeService->Reset();
	this->optionService->Reset();
	this->checkpointService->Reset();
	this->noclipService->Reset();
	this->quietService->Reset();
	this->jumpstatsService->Reset();
	this->hudService->Reset();
	this->timerService->Reset();
	this->specService->Reset();
	this->triggerService->Reset();
	this->measureService->Reset();
	this->menuService->Reset();
	this->beamService->Reset();
	this->telemetryService->Reset();
	this->recordingService->Reset();
	this->paintService->Reset();
	this->progressService->Reset();
	this->ztopwatchService->Reset();
	this->profileService->Reset();
	this->pistolService->Reset();

	g_pKZModeManager->SwitchToMode(this, KZOptionService::GetOptionStr("defaultMode", KZ_DEFAULT_MODE), true, true, false);
	g_pKZStyleManager->ClearStyles(this, true, false);
	for (const std::string &style : utils::Split(KZOptionService::GetOptionStr("defaultStyles"), ','))
	{
		g_pKZStyleManager->AddStyle(this, style.c_str(), true, false);
	}
}

void KZPlayer::OnPlayerConnect(u64 steamID64)
{
	this->languageService->OnPlayerConnect(steamID64);
}

void KZPlayer::OnPlayerActive()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	if (this->awayService->OnReconnect())
	{
		// The persistent services are still set up and rebuilding them would stop the timer.
		// The new client only needs their convars.
		this->modeService->Init();
		utils::SendMultipleConVarValues(this->GetPlayerSlot(), KZ::mode::modeCvarRefs, this->modeService->GetModeConVarValues(), MODECVAR_COUNT);
		for (KZStyleService *style : this->styleServices)
		{
			style->Init();
		}
		this->optionService->OnPlayerActive();
		this->profileService->OnPlayerActive();
		this->profileService->UpdateClantag();
		this->recordingService->EnsureCircularRecorderInitialized();
		return;
	}
	// Mode/Styles stuff must be here for convars to be properly replicated.
	g_pKZModeManager->SwitchToMode(this, this->modeService->GetModeName(), true, true, false);
	g_pKZStyleManager->RefreshStyles(this, false);

	this->optionService->OnPlayerActive();
	this->profileService->OnPlayerActive();
	this->recordingService->EnsureCircularRecorderInitialized();

	if (!this->IsFakeClient() && !this->IsCSTV())
	{
		this->languageService->PrintChat(true, false, "Beta Join Warning");
		this->languageService->PrintChat(true, false, "Tip - website");
	}
}

bool KZPlayer::IsAway()
{
	return this->awayService && this->awayService->IsAway();
}

void KZPlayer::CleanupPlayer()
{
	CCSPlayerPawn *pawn = this->GetPlayerPawn();
	if (pawn && this->IsAlive())
	{
		pawn->CommitSuicide(false, true);
	}
	if (this->GetController())
	{
		this->GetController()->m_LastTimePlayerWasDisconnectedForPawnsRemove().SetTime(0.01f);
		this->GetController()->SwitchTeam(0);
	}
	if (pawn)
	{
		hooks::RemoveEntityHooks(pawn);
	}
	this->timerService->OnClientDisconnect();
	this->recordingService->OnClientDisconnect();
	this->optionService->OnClientDisconnect();
	this->racingService->OnClientDisconnect();
	this->globalService->OnClientDisconnect();
	this->globalService2->OnClientDisconnect();
	this->CleanupClient();
}

void KZPlayer::CleanupClient()
{
	this->uiService->OnClientDisconnect();
	this->menuService->OnClientDisconnect();
	this->hudService->OnClientDisconnect();
	cvarquery::OnClientDisconnect(this->GetPlayerSlot());
	KZ::prefs::OnClientDisconnect(this->GetPlayerSlot());
}

void KZPlayer::OnPlayerFullyConnect()
{
	this->anticheatService->OnPlayerFullyConnect();
}

void KZPlayer::OnAuthorized()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	MovementPlayer::OnAuthorized();
	this->databaseService->SetupClient();
	this->profileService->timeToNextRatingRefresh = 0.0f; // Force immediate refresh
	this->globalService->OnPlayerAuthorized();
	this->globalService2->OnPlayerAuthorized();
}

void KZPlayer::OnPhysicsSimulate()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	if (KZ::replaysystem::BeginServerTick(this))
	{
		this->SimulateTick();
	}
}

void KZPlayer::OnPhysicsSimulatePost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	if (!KZ::replaysystem::IsHoldingTick(this))
	{
		this->SimulateTickPost();
	}
	KZ::replaysystem::EndServerTick(this);
}

bool KZPlayer::OnPlayerRunCommand(CUserCmd *cmd)
{
	if (!KZ::replaysystem::OnPlayerRunCommandPre(this, cmd))
	{
		return false;
	}
	// Fast replay playback simulates several replay ticks in one server tick.
	// The engine runs the last command and the others run here with the same per-tick logic around them.
	while (KZ::replaysystem::HasQueuedReplayTicks(this))
	{
		hooks::CallOriginalPlayerRunCommand(this->GetMoveServices(), cmd);
		this->SimulateTickPost();
		KZ::replaysystem::BeginReplayTick(this);
		this->SimulateTick();
		KZ::replaysystem::OnPlayerRunCommandPre(this, cmd);
	}
	return true;
}

void KZPlayer::SimulateTick()
{
	MovementPlayer::OnPhysicsSimulate();

	// The cvars have to be set before SetupMove because it checks sv_subtick_movement_view_angles.
	KZ::mode::ApplyModeSettings(this);
	this->recordingService->OnPhysicsSimulate();
	this->triggerService->OnPhysicsSimulate();
	this->modeService->OnPhysicsSimulate();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnPhysicsSimulate();
	}
	this->hudService->OnPhysicsSimulate();
	this->noclipService->HandleMoveCollision();
	this->EnableGodMode();
	this->UpdatePlayerModelAlpha();
	this->fovService->OnPhysicsSimulate();
	KZ::replaysystem::OnPhysicsSimulate(this);
}

void KZPlayer::SimulateTickPost()
{
	MovementPlayer::OnPhysicsSimulatePost();
	this->anticheatService->OnPhysicsSimulatePost();
	this->recordingService->OnPhysicsSimulatePost();
	this->triggerService->OnPhysicsSimulatePost();
	this->telemetryService->OnPhysicsSimulatePost();
	this->modeService->OnPhysicsSimulatePost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnPhysicsSimulatePost();
	}
	this->timerService->OnPhysicsSimulatePost();
	KZ::replaysystem::OnPhysicsSimulatePost(this);
	this->progressService->OnPhysicsSimulatePost();
	// Called even while dead and not spectating because the MHUD layout has to be told to collapse.
	// It does not fade out on its own the way the html centre panel did.
	if (this->specService->GetSpectatedPlayer())
	{
		KZHUDService::DrawPanels(this->specService->GetSpectatedPlayer(), this);
	}
	else
	{
		KZHUDService::DrawPanels(this, this);
	}
	KZ::replaysystem::UpdateControls(this);
	this->measureService->OnPhysicsSimulatePost();
	this->quietService->OnPhysicsSimulatePost();
	this->profileService->OnPhysicsSimulatePost();
}

void KZPlayer::OnProcessUsercmds(CUserCmd *cmds, int numcmds)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->hudService->OnProcessUsercmds(cmds, numcmds);
	this->recordingService->OnProcessUsercmds(cmds, numcmds);
	KZ::replaysystem::OnProcessUsercmds(this, cmds, numcmds);
	// this->anticheatService->OnProcessUsercmds(cmds, numcmds);
	this->modeService->OnProcessUsercmds(cmds, numcmds);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnProcessUsercmds(cmds, numcmds);
	}
}

void KZPlayer::OnProcessUsercmdsPost(CUserCmd *cmds, int numcmds)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnProcessUsercmdsPost(cmds, numcmds);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnProcessUsercmdsPost(cmds, numcmds);
	}
}

void KZPlayer::OnSetupMove(CUserCmd *pc)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->anticheatService->OnSetupMove(pc);
	this->hudService->OnSetupMove(pc);
	this->recordingService->OnSetupMove(pc);
	this->modeService->OnSetupMove(pc);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnSetupMove(pc);
	}
}

void KZPlayer::OnSetupMovePost(CUserCmd *pc)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnSetupMovePost(pc);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnSetupMovePost(pc);
	}
}

void KZPlayer::OnProcessMovement()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	MovementPlayer::OnProcessMovement();

	KZ::mode::ApplyModeSettings(this);
	KZ::replaysystem::OnProcessMovement(this);

	this->LimitTurnbinds();
	this->anticheatService->OnProcessMovement();
	this->triggerService->OnProcessMovement();
	this->modeService->OnProcessMovement();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnProcessMovement();
	}

	this->jumpstatsService->OnProcessMovement();
	this->checkpointService->TpHoldPlayerStill();
}

void KZPlayer::OnProcessMovementPost()
{
	VPROF_BUDGET(__func__, "CS2KZ");

	this->anticheatService->OnProcessMovementPost();
	this->jumpstatsService->UpdateJump();
	this->modeService->OnProcessMovementPost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnProcessMovementPost();
	}
	this->jumpstatsService->OnProcessMovementPost();
	this->triggerService->OnProcessMovementPost();
	KZ::replaysystem::OnProcessMovementPost(this);
	this->ztopwatchService->OnProcessMovementPost();
	this->hudService->OnProcessMovementPost();
	MovementPlayer::OnProcessMovementPost();
}

void KZPlayer::OnPlayerMove()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnPlayerMove();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnPlayerMove();
	}
}

void KZPlayer::OnPlayerMovePost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnPlayerMovePost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnPlayerMovePost();
	}
}

void KZPlayer::OnCheckParameters()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCheckParameters();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCheckParameters();
	}
}

void KZPlayer::OnCheckParametersPost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCheckParametersPost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCheckParametersPost();
	}
}

void KZPlayer::OnCanMove()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCanMove();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCanMove();
	}
}

void KZPlayer::OnCanMovePost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCanMovePost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCanMovePost();
	}
}

void KZPlayer::OnFullWalkMove(bool &ground)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnFullWalkMove(ground);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnFullWalkMove(ground);
	}
}

void KZPlayer::OnFullWalkMovePost(bool ground)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnFullWalkMovePost(ground);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnFullWalkMovePost(ground);
	}
}

void KZPlayer::OnMoveInit()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnMoveInit();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnMoveInit();
	}
}

void KZPlayer::OnMoveInitPost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnMoveInitPost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnMoveInitPost();
	}
}

void KZPlayer::OnCheckWater()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCheckWater();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCheckWater();
	}
}

void KZPlayer::OnWaterMove()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnWaterMove();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnWaterMove();
	}
}

void KZPlayer::OnWaterMovePost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnWaterMovePost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnWaterMovePost();
	}
}

void KZPlayer::OnCheckWaterPost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCheckWaterPost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCheckWaterPost();
	}
}

void KZPlayer::OnCheckVelocity(const char *a3)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCheckVelocity(a3);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCheckVelocity(a3);
	}
}

void KZPlayer::OnCheckVelocityPost(const char *a3)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCheckVelocityPost(a3);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCheckVelocityPost(a3);
	}
}

void KZPlayer::OnDuck()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnDuck();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnDuck();
	}
}

void KZPlayer::OnDuckPost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnDuckPost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnDuckPost();
	}
}

void KZPlayer::OnCanUnduck()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCanUnduck();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCanUnduck();
	}
}

void KZPlayer::OnCanUnduckPost(bool &ret)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCanUnduckPost(ret);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCanUnduckPost(ret);
	}
}

void KZPlayer::OnLadderMove()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnLadderMove();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnLadderMove();
	}
}

void KZPlayer::OnLadderMovePost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnLadderMovePost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnLadderMovePost();
	}
}

void KZPlayer::OnCheckJumpButtonLegacy()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCheckJumpButtonLegacy();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCheckJumpButtonLegacy();
	}
	this->triggerService->OnCheckJumpButton();
}

void KZPlayer::OnCheckJumpButtonLegacyPost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCheckJumpButtonLegacyPost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCheckJumpButtonLegacyPost();
	}
}

void KZPlayer::OnCheckJumpButtonModern()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCheckJumpButtonModern();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCheckJumpButtonModern();
	}
	this->triggerService->OnCheckJumpButton();
	this->hudService->OnJump(true);
}

void KZPlayer::OnCheckJumpButtonModernPost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCheckJumpButtonModernPost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCheckJumpButtonModernPost();
	}
}

void KZPlayer::OnJumpLegacy()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->telemetryService->OnJumpLegacy();
	this->modeService->OnJumpLegacy();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnJumpLegacy();
	}
	this->hudService->OnJump();
	this->ztopwatchService->OnJump();
}

void KZPlayer::OnJumpLegacyPost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->telemetryService->OnJumpLegacyPost();
	this->modeService->OnJumpLegacyPost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnJumpLegacyPost();
	}
}

void KZPlayer::OnJumpModern()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->telemetryService->OnJumpModern();
	this->modeService->OnJumpModern();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnJumpModern();
	}
	this->ztopwatchService->OnJump();
}

void KZPlayer::OnJumpModernPost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->telemetryService->OnJumpModernPost();
	this->modeService->OnJumpModernPost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnJumpModernPost();
	}
}

void KZPlayer::OnAirMove()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->anticheatService->OnAirMove();
	this->modeService->OnAirMove();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnAirMove();
	}
}

void KZPlayer::OnAirMovePost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnAirMovePost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnAirMovePost();
	}
}

void KZPlayer::OnAirAccelerate(Vector &wishdir, f32 &wishspeed, f32 &accel)
{
	this->modeService->OnAirAccelerate(wishdir, wishspeed, accel);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnAirAccelerate(wishdir, wishspeed, accel);
	}
	this->jumpstatsService->OnAirAccelerate();
}

void KZPlayer::OnAirAcceleratePost(Vector wishdir, f32 wishspeed, f32 accel)
{
	this->modeService->OnAirAcceleratePost(wishdir, wishspeed, accel);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnAirAcceleratePost(wishdir, wishspeed, accel);
	}
	this->jumpstatsService->OnAirAcceleratePost(wishdir, wishspeed, accel);
}

void KZPlayer::OnFriction()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnFriction();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnFriction();
	}
}

void KZPlayer::OnFrictionPost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnFrictionPost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnFrictionPost();
	}
}

void KZPlayer::OnWalkMove()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnWalkMove();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnWalkMove();
	}
}

void KZPlayer::OnWalkMovePost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnWalkMovePost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnWalkMovePost();
	}
}

void KZPlayer::OnTryPlayerMove(Vector *pFirstDest, trace_t *pFirstTrace, bool *bIsSurfing)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnTryPlayerMove(pFirstDest, pFirstTrace, bIsSurfing);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnTryPlayerMove(pFirstDest, pFirstTrace, bIsSurfing);
	}
	this->jumpstatsService->OnTryPlayerMove();
}

void KZPlayer::OnTryPlayerMovePost(Vector *pFirstDest, trace_t *pFirstTrace, bool *bIsSurfing)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnTryPlayerMovePost(pFirstDest, pFirstTrace, bIsSurfing);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnTryPlayerMovePost(pFirstDest, pFirstTrace, bIsSurfing);
	}
	this->jumpstatsService->OnTryPlayerMovePost();
}

void KZPlayer::OnCategorizePosition(bool bStayOnGround)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCategorizePosition(bStayOnGround);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCategorizePosition(bStayOnGround);
	}
}

void KZPlayer::OnCategorizePositionPost(bool bStayOnGround)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCategorizePositionPost(bStayOnGround);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCategorizePositionPost(bStayOnGround);
	}
}

void KZPlayer::OnFinishGravity()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnFinishGravity();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnFinishGravity();
	}
}

void KZPlayer::OnFinishGravityPost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnFinishGravityPost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnFinishGravityPost();
	}
}

void KZPlayer::OnCheckFalling()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCheckFalling();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCheckFalling();
	}
}

void KZPlayer::OnCheckFallingPost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnCheckFallingPost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnCheckFallingPost();
	}
}

void KZPlayer::OnPostPlayerMove()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnPostPlayerMove();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnPostPlayerMove();
	}
}

void KZPlayer::OnPostPlayerMovePost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnPostPlayerMovePost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnPostPlayerMovePost();
	}
}

void KZPlayer::OnPostThink()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnPostThink();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnPostThink();
	}
	MovementPlayer::OnPostThink();
}

void KZPlayer::OnPostThinkPost()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->modeService->OnPostThinkPost();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnPostThinkPost();
	}
}

void KZPlayer::OnStartTouchGround()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->anticheatService->CreateLandEvent();
	this->jumpstatsService->EndJump(true);
	this->timerService->OnStartTouchGround();
	this->modeService->OnStartTouchGround();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnStartTouchGround();
	}
}

void KZPlayer::OnStopTouchGround()
{
	VPROF_BUDGET(__func__, "CS2KZ");
	if (!inPerf && !this->GetCvarValueFromModeStyles(MODECVAR_SV_LEGACY_JUMP)->m_bValue)
	{
		f32 landingTick = this->GetMoveServices()->m_ModernJump().m_nLastLandedTick() + this->GetMoveServices()->m_ModernJump().m_flLastLandedFrac();
		f32 windowMin = landingTick - this->GetCvarValueFromModeStyles(MODECVAR_SV_BHOP_TIME_WINDOW)->m_fl32Value * 0.5f * ENGINE_FIXED_TICK_RATE;
		f32 windowMax = landingTick + this->GetCvarValueFromModeStyles(MODECVAR_SV_BHOP_TIME_WINDOW)->m_fl32Value * 0.5f * ENGINE_FIXED_TICK_RATE;
		f32 startTime = this->currentMoveData->m_flSubtickStartFraction + this->currentMoveData->m_nTickCount;

		this->inPerf = (startTime >= windowMin && startTime <= windowMax) && this->jumped;
	}
	this->timerService->OnStopTouchGround();
	this->modeService->OnStopTouchGround();
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnStopTouchGround();
	}
	this->jumpstatsService->AddJump();
	this->triggerService->OnStopTouchGround();
	this->hudService->OnStopTouchGround();
}

void KZPlayer::OnChangeMoveType(MoveType_t oldMoveType)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->anticheatService->OnChangeMoveType(oldMoveType);
	this->jumpstatsService->OnChangeMoveType(oldMoveType);
	this->timerService->OnChangeMoveType(oldMoveType);
	this->modeService->OnChangeMoveType(oldMoveType);
	for (size_t i = 0; i < this->styleServices.size(); i++)
	{
		this->styleServices[i]->OnChangeMoveType(oldMoveType);
	}
}

void KZPlayer::OnTeleportBegin(const Vector *origin, const QAngle *angles, const Vector *velocity)
{
	this->recordingService->OnTeleportBegin(origin, angles, velocity);
}

void KZPlayer::OnTeleportEnd()
{
	this->recordingService->OnTeleportEnd();
}

void KZPlayer::OnTeleport(const Vector *origin, const QAngle *angles, const Vector *velocity)
{
	VPROF_BUDGET(__func__, "CS2KZ");
	this->lastTeleportTime = g_pKZUtils->GetServerGlobals()->curtime;
	this->awayService->OnTeleport(angles);
	this->jumpstatsService->HandleTeleport();
	this->anticheatService->OnTeleport(angles);
	this->modeService->OnTeleport(origin, angles, velocity);
	this->timerService->OnTeleport(origin, angles, velocity);
	this->recordingService->OnTeleport(origin, angles, velocity);
	if (origin)
	{
		this->progressService->OnTeleport();
		this->beamService->OnTeleport();
	}
	this->triggerService->OnTeleport();
}

void KZPlayer::LimitTurnbinds()
{
	CCSPlayerPawn *pawn = this->GetPlayerPawn();
	if (!pawn)
	{
		return;
	}

	// holding both doesn't do anything. xor(1, 1) == 0
	i32 direction = 0;
	bool external = false;
	if (this->IsButtonPressed(IN_TURNLEFT) ^ this->IsButtonPressed(IN_TURNRIGHT))
	{
		direction = this->IsButtonPressed(IN_TURNLEFT) ? 1 : -1;
	}
	else
	{
		direction = this->anticheatService->GetExternalTurnDirection();
		external = direction != 0;
	}
	if (direction != 0)
	{
		this->jumpstatsService->InvalidateTurnbindJump(external);
	}

	f32 time = g_pKZUtils->GetServerGlobals()->curtime;
	i32 index = direction > 0 ? 0 : 1;
	QAngle angles;
	this->GetAngles(&angles);
	if (direction != 0 && time < this->turnbindStartTimes[1 - index] + KZ_TURNBIND_COOLDOWN)
	{
		angles.y = this->lastValidYaw;
		// NOTE(GameChaos): Using SetAngles makes player movement really weird because it uses Teleport.
		g_pKZUtils->SnapViewAngles(pawn, angles);
		return;
	}
	this->lastValidYaw = angles.y;
	if (direction != 0 && direction != this->lastTurnbindDirection)
	{
		this->turnbindStartTimes[index] = time;
	}
	this->lastTurnbindDirection = direction;
}

void KZPlayer::EnableGodMode()
{
	CCSPlayerPawn *pawn = this->GetPlayerPawn();
	if (!pawn)
	{
		return;
	}
	if (pawn->m_bTakesDamage())
	{
		pawn->m_bTakesDamage(false);
	}
}

void KZPlayer::UpdatePlayerModelAlpha()
{
	CCSPlayerPawn *pawn = this->GetPlayerPawn();
	if (!pawn)
	{
		return;
	}
	Color ogColor = pawn->m_clrRender();
	bool hideLegs = this->optionService->GetPreferenceBool("hideLegs");
	if (hideLegs && pawn->m_clrRender().a() == 255)
	{
		pawn->m_clrRender(Color(255, 255, 255, 254));
	}
	else if (!hideLegs && pawn->m_clrRender().a() != 255)
	{
		pawn->m_clrRender(Color(255, 255, 255, 255));
	}
}

bool KZPlayer::JustTeleported(f32 threshold)
{
	return g_pKZUtils->GetServerGlobals()->curtime - this->lastTeleportTime < threshold;
}

void KZPlayer::ToggleHideLegs()
{
	this->optionService->SetPreferenceBool("hideLegs", !this->optionService->GetPreferenceBool("hideLegs", false));
}

void KZPlayer::PlayErrorSound()
{
	utils::PlaySoundToClient(this->GetPlayerSlot(), MV_SND_ERROR);
}

void KZPlayer::TouchTriggersAlongPath(const Vector &start, const Vector &end, const bbox_t &bounds)
{
	this->triggerService->TouchTriggersAlongPath(start, end, bounds);
}

void KZPlayer::UpdateTriggerTouchList()
{
	this->triggerService->UpdateTriggerTouchList();
}

void KZPlayer::OnChangeTeamPost(i32 team)
{
	this->timerService->OnPlayerJoinTeam(team);
}

const CVValue_t *KZPlayer::GetCvarValueFromModeStyles(KzModeCvars cvar)
{
	const char *name = KZ::mode::modeCvarNames[cvar];
	for (size_t i = this->styleServices.size(); i-- > 0;)
	{
		if (this->styleServices[i]->GetTweakedConvarValue(name))
		{
			return this->styleServices[i]->GetTweakedConvarValue(name);
		}
	}
	return &this->modeService->GetModeConVarValues()[cvar];
}

void KZPlayer::OnPrimeStatusConfirmed()
{
	this->globalService->OnPrimeStatusConfirmed();
	this->globalService2->OnPrimeStatusConfirmed();
}

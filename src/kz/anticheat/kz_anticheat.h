#pragma once
#include "kz/kz.h"
#include "kz/recording/kz_recording.h"
#include "utils/eventlisteners.h"

class KZBaseService;
class Jump;

// Where a ban came from.
// A player can only be marked banned once per session.
// This is whichever source got there first.
enum class KZAnticheatBanSource : u8
{
	Detection = 0,  // the anticheat flagged them during this session
	GlobalDatabase, // global auth reported an existing ban
	LocalDatabase,  // this server's own ban table reported an existing ban
};

class KZAnticheatServiceEventListener
{
public:
	// Fired once when the player is first marked as banned.
	// `reason` is "" if the source didn't provide one.
	// The player may be kicked right after this returns depending on kz_ac_autokick.
	virtual void OnPlayerBannedPost(KZPlayer *player, KZAnticheatBanSource source, const char *reason) {}
};

class KZAnticheatService : public KZBaseService
{
	DECLARE_CLASS_EVENT_LISTENER(KZAnticheatServiceEventListener);

public:
	using KZBaseService::KZBaseService;

	struct Infraction
	{
		enum class Type : u8
		{
			Other = 0,
			StrafeHack = 1,   // Strafe hacking
			BhopHack = 2,     // Bhop hack/macro
			Hyperscroll = 3,  // Scrolling too much
			InvalidCvar = 4,  // Invalid client cvar values
			InvalidInput = 5, // Impossible input values
			Nulls = 6,        // Nulls/Snaptap
			SubtickSpam = 7,  // Subtick spam
			Desubtick = 8,    // Desubticking
			COUNT = 9
		};

		static inline ENetworkDisconnectionReason kickReasons[] = {
			NETWORK_DISCONNECT_KICKED_UNTRUSTEDACCOUNT, // Other
			NETWORK_DISCONNECT_KICKED_CONVICTEDACCOUNT, // StrafeHack
			NETWORK_DISCONNECT_KICKED_CONVICTEDACCOUNT, // BhopHack
			NETWORK_DISCONNECT_KICKED_INPUTAUTOMATION,  // Hyperscroll
			NETWORK_DISCONNECT_KICKED_CONVICTEDACCOUNT, // InvalidCvar
			NETWORK_DISCONNECT_KICKED_UNTRUSTEDACCOUNT, // InvalidInput
			NETWORK_DISCONNECT_KICKED_INPUTAUTOMATION,  // Nulls
			NETWORK_DISCONNECT_KICKED_INPUTAUTOMATION,  // SubtickSpam
			NETWORK_DISCONNECT_KICKED_INPUTAUTOMATION   // Desubtick
		};
		static_assert(KZ_ARRAYSIZE(kickReasons) == static_cast<u8>(Infraction::Type::COUNT));

		/*
			Ban durations in seconds
			Note that the API might not agree with these durations and the API will always take precedence.
			Big ban for players using hacked clients and medium ban for minor infractions.
			Note that the ban durations are not supposed to be long during beta because we want to avoid banning players for false positives.
			The ban durations will be increased after the beta (preferably with API having the final say on the ban durations).
			Ban durations here are the minimum durations.
		*/
		static constexpr f32 banDurations[] = {
			-1.0f,                // Other - kick without a ban
			60.0f * 24 * 60 * 30, // StrafeHack - 30 days
			60.0f * 24 * 60 * 30, // BhopHack - 30 days
			60.0f * 24 * 60 * 7,  // Hyperscroll - 7 days
			60.0f * 24 * 60 * 30, // InvalidCvar - 30 days
			60.0f * 24 * 60 * 30, // InvalidInput - 30 days
			60.0f * 10,           // Nulls - 10 minutes
			60.0f * 10,           // SubtickSpam - 10 minutes
			60.0f * 10            // Desubtick - 10 minutes
		};
		static_assert(KZ_ARRAYSIZE(banDurations) == static_cast<u8>(Infraction::Type::COUNT));

		static inline bool shouldGenerateReplay[] = {
			false, // Other
			true,  // StrafeHack
			true,  // BhopHack
			true,  // Hyperscroll
			false, // InvalidCvar
			true,  // InvalidInput
			true,  // Nulls
			true,  // SubtickSpam
			true   // Desubtick
		};
		// clang-format off
		static inline const char *kickInternalReasons[] = {
			"Other",
			"Strafe Hack",
			"Bhop Hack",
			"Hyperscroll",
			"Invalid Cvar",
			"Invalid Input",
			"Nulls",
			"Subtick Spam",
			"Desubticking"
		};
		// clang-format on
		static_assert(KZ_ARRAYSIZE(kickInternalReasons) == static_cast<u8>(Infraction::Type::COUNT));

		// Local ban reasons are stored as "<kickInternalReason>: <details>".
		std::string GetBanReason() const;
		// Kick reason for a player rejoining with an active local ban.
		static ENetworkDisconnectionReason GetRejoinKickReason(const char *banReason);

		bool submitted = false;
		Type type = Type::Other;
		UUID_t id {};
		u64 steamID {};
		std::string details;
		f32 banDuration = -1.0f; // in seconds (-1 = no ban)

		// This will be wiped after the replay is saved.
		std::unique_ptr<CheaterRecorder> replay = nullptr;
		// This will persist after the replay is saved.
		UUID_t replayUUID {};

		// Global infraction submission
		void SubmitGlobalInfraction();
		// Callbacks for global infraction submission
		void OnGlobalSubmitSuccess(const UUID_t &infractionId, const UUID_t &replayUUID, f32 banDuration);
		// Fires if the global infraction submission fails.
		void OnGlobalSubmitFailure();

		void SubmitLocalInfraction();

		void SaveReplay();

		// Finalize the infraction (ban/kick the player if needed)
		void Finalize();
	};

private:
	static inline std::vector<Infraction> pendingBans;
	u32 currentCmdNum {};

public:
	void Reset() override
	{
		isBanned = false;
		banSource = KZAnticheatBanSource::Detection;
		printedCheaterMessage = false;
		canPrintCheaterMessage = false;
		hasValidCvars = true;
		recentForwardBackwardEvents.clear();
		recentLeftRightEvents.clear();
		heldMovementButtons = 0;
		nullsFramerateBuffer.clear();
		suspiciousSubtickMoveTimes.clear();
		invalidCommandTimes.clear();
		endOfTickMoveCommandTimes.clear();
		offViewMoveCommandTimes.clear();
		hasLastFrameYaw = false;
		hitchGraceEndTime = 0.0f;
		hitched = false;
		hasLastCmd = false;
		zeroWhenCommandTimes.clear();
		numCommandsWithSubtickInputs.clear();
		recentJumpStatuses.clear();
		currentCmdNum = {};
		recentJumps.clear();
		recentLandingEvents.clear();
		lastValidMoveTypeTime = -1.0f;
		currentMaxFps = 0.0f;
		clientConnectTime = 0.0;
		ClearTurnTracking();
	}

	static void Init();
	static void CleanupSvCheatsWatcher();

	// What happens to players that join with an existing ban (see kz_ac_autokick).
	enum class AutokickMode : i32
	{
		Never = 0,
		OnJoin = 1,
		OnReoffense = 2,
	};

	static AutokickMode GetAutokickMode();

	bool isBanned = false;
	// Only meaningful while isBanned is set.
	KZAnticheatBanSource banSource = KZAnticheatBanSource::Detection;
	// A ban from an earlier session can be renewed by a new detection when kz_ac_autokick is 2.
	// A player detected during this session can't receive another infraction.
	bool CanReceiveInfraction() const;
	void ClearDetectionBuffers();
	bool ShouldRunDetections() const;
	static f64 PrintWarning(CPlayerUserId userID);

	bool canPrintCheaterMessage = false;
	bool printedCheaterMessage = false;
	void PrintCheaterMessage();

	// ==========[ Cvars ]===========
	bool hasValidCvars = true;

	bool ShouldCheckClientCvars()
	{
		return hasValidCvars && this->ShouldRunDetections();
	}

	static void InitSvCheatsWatcher();

	void MarkHasInvalidCvars()
	{
		hasValidCvars = false;
	}

	void InitCvarMonitor();

	static f64 KickPlayerInvalidSettings(CPlayerUserId userID);

	// ==========[ Nulls ]===========

	struct InputEvent
	{
		i32 cmdNum;
		f32 fraction;
		f32 framerate;
		u64 button;
		bool pressed;
		bool analog = false;
		f32 airSpeed = -1.0f;
		// A nonzero whole-number analog delta.
		// A stick sweeps continuously and never lands exactly on 1.0.
		// This only ever comes from a key bound to an analog command.
		bool synthetic = false;
	};

	std::deque<InputEvent> recentForwardBackwardEvents;
	std::deque<InputEvent> recentLeftRightEvents;
	// Direction keys the input events say are down.
	// Both directions of an axis can be down at once.
	u64 heldMovementButtons;
	std::vector<f32> nullsFramerateBuffer;

	void CreateInputEvents(CUserCmd *cmd);
	void CheckNulls();
	void AnalyzeNullsForAxis(const std::deque<InputEvent> &events, u64 button1, u64 button2);
	void CleanupOldInputEvents();

	// ===========[ Hyperscroll ]===========

	std::deque<f32> recentJumps;

	struct LandingEvent
	{
		i32 cmdNum;
		f32 landingTime;
		bool pendingPerf = true;
		bool hasPerfectBhop;
		// This is true if the jump penalty is smaller than the tick interval.
		// We should not be counting this towards perf chains then because the player can legitimately hit 100% perfs with desubticks.
		bool shouldCountTowardsPerfChains = false;
		u32 numJumpBefore;
		u32 numJumpAfter;

		std::string ToString() const
		{
			return tfm::format("(%d%s%d)", numJumpBefore, hasPerfectBhop ? "*" : " ", numJumpAfter);
		}
	};

	f32 lastValidMoveTypeTime = -1.0f;
	std::deque<LandingEvent> recentLandingEvents;
	void ParseCommandForJump(CUserCmd *cmd);

	void CreateLandEvent();
	// Update existing events.
	void CheckLandingEvents();

	void OnChangeMoveType(MoveType_t oldMoveType);

	f32 currentAirTime = 0.0f;
	bool airMovedThisFrame = false;
	void OnProcessMovement();
	void OnAirMove();
	void OnProcessMovementPost();

	// ===========[ Subtick abuses ]===========

	// Why the engine would throw away a command's entire subtick move list.
	// If that happens it falls back to the final button state for the whole tick and effectively desubticks the command.
	enum class SubtickRejection : u8
	{
		None = 0,
		MoveCount,    // more moves than the engine accepts
		When,         // out of order or outside the tick
		Button,       // more than one button at once or a button the engine does not apply
		ImpulseLimit, // the accumulated movement axis left the range a real input can reach
	};

	// `forwardAxis` and `sideAxis` are the movement impulses the command starts from.
	static SubtickRejection VerifySubtickMoves(const CUserCmd *cmd, f32 forwardAxis, f32 sideAxis);

	std::deque<f32> suspiciousSubtickMoveTimes;
	std::deque<f32> invalidCommandTimes;
	std::deque<f32> angleOnlyMoveCommandTimes;
	std::deque<f32> endOfTickMoveCommandTimes;
	std::deque<f32> offViewMoveCommandTimes;
	f32 lastFrameYaw {};
	bool hasLastFrameYaw {};
	// Moves turned away from every frame don't count until this time after the client hitched.
	f32 hitchGraceEndTime {};
	bool hitched {};
	i32 lastCmdNum {};
	i32 lastClientTick {};
	bool hasLastCmd {};
	std::deque<f32> zeroWhenCommandTimes;
	std::deque<f32> numCommandsWithSubtickInputs;
	// Clear up old entries beyond a certain duration and ban if there are too many within that timeframe.
	void CheckSubtickAbuse(CUserCmd *cmd);
	void CheckSuspiciousSubtickCommands();

	struct SubtickSplitSample
	{
		u32 serverTick {};
		u32 numSplits {};
	};

	std::deque<SubtickSplitSample> recentSubtickSplits;
	std::deque<f32> recentJumpDrillScores;
	void RecordSubtickSplits(CUserCmd *cmd);
	void CheckJumpSubtickSplits(Jump *jump);

	// ===========[ Strafe optimization ]===========

	struct AngleFrame
	{
		QAngle angle;
		float frametime;
		float yawDelta;
	};

	f32 yawAccelPercent = 0.0f;
	std::vector<AngleFrame> angleFrameHistory;

	float CalculateYawSpeed(size_t index);
	float CalculateYawAccel(size_t index);
	void DetectOptimization(CUserCmd *pc);

	// ===========[ Turn binds ]===========

	struct TurnStep
	{
		f32 counts;
		f32 frametime;
	};

	// One entry per command of the turn in progress with all of them turning the same way.
	std::vector<TurnStep> currentTurn;
	i32 currentTurnSign {};
	i32 lastTurnCmdNum = -1;
	f32 lastTurnYaw {};
	f64 ignoreTurnsUntil {};
	// Rates in counts per tick of turns that held one speed (from long turns and single strafes).
	std::deque<f32> turnWindowRates;
	std::deque<f32> strafeTurnRates;
	std::vector<f32> turnRateBuffer;
	u32 numExactTurnWindows {};
	// Rates of the turn binds found this session (in counts per tick).
	std::vector<f32> externalTurnRates;
	bool currentTurnExternal {};
	i32 numExternalTurnCommands {};
	i32 lastExternalTurnSign {};
	i32 lastExternalTurnCmdNum {};
	// 1 for left, -1 for right, 0 if the last command didn't use a turn bind.
	i32 externalTurnDirection {};
	void TrackTurn(CUserCmd *cmd);
	void ClassifyExternalTurn(f32 counts, i32 cmdNum);
	void AddExternalTurnRate(f32 rate, const std::string &reason);
	void FinishTurn();
	void ClearCurrentTurn();
	void CheckTurnRates(std::deque<f32> &rates, const char *kind);
	void ClearTurnTracking();
	void OnTeleport(const QAngle *angles);

	i32 GetExternalTurnDirection() const
	{
		return this->externalTurnDirection;
	}

	// Generic Events
	void OnJump();

	void OnSetupMove(CUserCmd *cmd);
	void OnPhysicsSimulatePost();

	struct BanInfo
	{
		UUID_t banId;
		std::string reason;
		std::string expirationDate;
	};

	void OnPlayerFullyConnect();
	// TODO Anticheat: Connect this somewhere
	void OnGlobalAuthFinished(BanInfo *banInfo);
	void OnClientSetup(bool isBanned, const char *banReason);

	// ==========[ Strafes ]===========
	enum class JumpStatus : u8
	{
		Normal = 0,
		HighStrafeCount = 1,
		VeryHighStrafeCount = 2,
		HighEfficiency = 3,
		HighSync = 4,
		COUNT = 5
	};
	std::deque<JumpStatus> recentJumpStatuses;
	void OnJumpFinish(Jump *jump);

public:
	f32 currentMaxFps = 0.0f;
	// When the current client connection fully connected, from Plat_FloatTime().
	f64 clientConnectTime = 0.0;

	// Infraction stuff
	static Infraction *GetPendingInfraction(const UUID_t &infractionId);

	Infraction *GetPendingInfraction();
	static void CleanupInfractions();

	// Mark a detection, generate a replay if specified, and optionally ban/kick the player.
	void MarkInfraction(Infraction::Type type, const std::string &reason);

private:
	// Mark the player as banned and broadcast the event.
	// Does nothing if the player is already marked.
	void MarkBanned(KZAnticheatBanSource source, const char *reason);
};

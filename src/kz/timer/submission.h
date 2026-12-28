/*
 * RunSubmission — unified run submission and announcement state machine.
 *
 * This class replaces RecordAnnounce. It owns the full lifecycle of a finished run:
 *   1. Global API submission (NewRecord → NewRecordAck)
 *   2. Waiting for the replay breather to finish (OnReplayReady)
 *   3. Writing the replay to disk and queueing it for API upload
 *   4. Local database insertion
 *   5. Announcing rank/points results to players
 *
 * All methods must be called from the main thread.
 */
#pragma once

#include "kz/timer/kz_timer.h"
#include "kz/global/kz_global.h"
#include "kz/global/messages.h"
#include "utils/uuid.h"

struct RunSubmission
{
	RunSubmission(KZPlayer *player);

	// -------------------------------------------------------------------------
	// Identity
	// -------------------------------------------------------------------------

	const u32 uid;       // unique ID for callbacks to look up this submission
	const f64 timestamp; // Plat_FloatTime at creation for timeouts

	// Value of currentMapGeneration when this run finished.
	// A mismatch means a map change has happened since and this submission belongs to a map nobody is on anymore.
	const u32 mapGeneration;

	// The player's session.
	// Unlike the userid it survives a reconnect into a held slot.
	const u32 sessionID;

	// -------------------------------------------------------------------------
	// Submission state
	// -------------------------------------------------------------------------

	// UUID generated at timer end.
	// Used immediately for local-only submissions.
	const UUID_t localUUID;

	// UUID that goes into the DB row and replay filename.
	// Equal to localUUID unless the API responded with its own recordId before finalization.
	UUID_t finalUUID;

	bool global {}; // will an API submission be attempted?
	bool local {};  // will a local DB insert be attempted?

	// Set to true if SubmitRecord returns Queued (the message is parked in KZGlobalService::callbacks.queue waiting for a reconnect).
	// CheckAll() keeps this submission alive indefinitely so the eventual ack can still reconcile the DB row and upload the replay.
	// The run itself is announced immediately without a global line instead of waiting on it.
	bool pendingQueuedSubmission {};

	// True while we don't yet know whether this run's map is global.
	// The map_change reply is still in flight or the API connection itself is down or reconnecting.
	bool mapResolutionPending {};

	bool replayReady {};         // set when the file writer delivers the buffer
	bool replayQueuedForAPI {};  // set once the replay is queued for the API
	bool apiResponseReceived {}; // set when NewRecordAck arrives
	bool finalized {};           // set once TryFinalize() actually commits
	bool runAnnounced {};        // AnnounceRun()/AnnounceLocal()/AnnounceGlobal() have been called
	bool localSubmitted {};      // set once SubmitLocal() has been called to prevent double-insert

	// Replay buffer held in RAM from OnReplayReady() onwards so the upload does not have to read back what was just written to disk.
	// Released early for a queued submission because it may park for a long time waiting on its ack.
	// DoLateAPIResponse() falls back to a disk read if it finds this empty.
	std::vector<char> replayBuffer;

	// -------------------------------------------------------------------------
	// Player / run data (snapshots taken at construction from the live KZPlayer)
	// -------------------------------------------------------------------------

	struct
	{
		std::string name {};
		u64 steamid64 {};
	} player;

	const f64 time;
	const u32 teleports;

	struct
	{
		std::string name {};
		std::string md5 {};
		u32 localID {};
	} mode;

	struct
	{
		std::string name {};
		std::string md5 {};
	} map;

	struct
	{
		std::string name {};
		u32 localID {};
	} course;

	u16 globalFilterID {};

	// Decoded API mode snapshotted at construction.
	// nullopt if this run's mode is not a valid global mode.
	// Kept around (rather than only a local KZ::api::Mode variable) so deferred filter-ID resolution in TryFinalize() can reuse it later.
	std::optional<KZ::api::Mode> apiMode;

	struct StyleInfo
	{
		std::string name {};
		std::string md5 {};
	};

	std::vector<StyleInfo> styles;
	u64 styleIDs {};

	std::string metadata;

	// Previous global PBs captured at construction for diff display
	struct
	{
		struct
		{
			f64 time {};
			f64 points {};
		} overall, pro;
	} oldGPB;

	// -------------------------------------------------------------------------
	// Global API response
	// -------------------------------------------------------------------------

	struct
	{
		bool received {};
		std::string recordId {};
		std::string replayUploadKey {};

		struct RunData
		{
			u32 rank {};
			f64 points = -1;
			u64 maxRank {};
		};

		RunData overall {};
		RunData pro {};
	} globalResponse;

	// -------------------------------------------------------------------------
	// Local DB response
	// -------------------------------------------------------------------------

	struct
	{
		bool received {};

		struct
		{
			bool firstTime {};
			f32 pbDiff {};
			u32 rank {};
			u32 maxRank {};
		} overall, pro;
	} localResponse;

	// -------------------------------------------------------------------------
	// Lifecycle callbacks
	// -------------------------------------------------------------------------

	// Called when the file writer finishes serializing the replay.
	// Main thread only.
	void OnReplayReady(std::vector<char> &&buffer);

	// Called when no replay buffer will ever arrive (serialization failed or there is no file writer).
	// Releases the replay gate in CheckAll() so the submission can finish and be freed.
	void OnReplayFailed();

	// Called when a NewRecordAck arrives from the global API. Main thread only.
	void OnAPIResponse(const KZ::api::messages::NewRecordAck &ack);

	// -------------------------------------------------------------------------
	// Static management
	// -------------------------------------------------------------------------

	static RunSubmission *Create(KZPlayer *player)
	{
		RunSubmission *sub = new RunSubmission(player);
		submissions.push_back(sub);
		return sub;
	}

	// Look up by uid (used in API/DB callbacks)
	static RunSubmission *Get(u32 uid)
	{
		auto it = std::find_if(submissions.begin(), submissions.end(), [uid](RunSubmission *s) { return s->uid == uid; });
		return (it != submissions.end()) ? *it : nullptr;
	}

	// Look up by the local UUID (used in file writer callback)
	static RunSubmission *GetByUUID(const UUID_t &uuid)
	{
		auto it = std::find_if(submissions.begin(), submissions.end(), [&uuid](RunSubmission *s) { return s->localUUID == uuid; });
		return (it != submissions.end()) ? *it : nullptr;
	}

	// Called once per frame from a timer tick to drive announcements and GC
	static void CheckAll();

	static void OnMapChange();

	bool IsFromPreviousMap() const
	{
		return this->mapGeneration != RunSubmission::currentMapGeneration;
	}

	// Whether this run took #1 on the server / global leaderboard.
	// False until the matching response arrives.
	bool IsNewServerRecord(bool pro) const;
	bool IsNewWorldRecord(bool pro) const;

private:
	// Announce the ranks to everyone and notify event listeners.
	// Runs once per submission.
	void Announce();

	// Core decision point — called after any state change.
	// Commits the run (disk write, DB insert, upload, announce) if all preconditions are met.
	void TryFinalize();

	// Called when the API responds AFTER finalization has already occurred with localUUID.
	// Renames the replay file, updates the DB row, and queues the upload.
	void DoLateAPIResponse(const std::string &apiUUID);

	// Submit to the global API; sets pendingQueuedSubmission if queued offline.
	void SubmitGlobal();

	// Attempts to resolve globalFilterID against the given confirmed map info by matching this run's course name.
	// Returns true (and sets globalFilterID) if apiMode is valid and a matching course is found.
	bool ResolveGlobalFilterID(const KZ::api::Map &mapInfo);

	// Insert the run into the local database using the provided UUID.
	void SubmitLocal(const char *uuid);

	// Update caches after receiving API / DB responses.
	void UpdateGlobalCache();
	void UpdateLocalCache();

	// Announce to all players.
	void AnnounceRun();
	void AnnounceLocal();
	void AnnounceGlobal();

	struct OnGlobalRecordSubmitted : public KZGlobalService::MessageCallback<KZ::api::messages::NewRecordAck>
	{
		u32 uid;

		OnGlobalRecordSubmitted(u32 uid);

		virtual void OnSuccess(KZ::api::messages::NewRecordAck &&) override;
	};

	static inline std::vector<RunSubmission *> submissions;

	static inline u32 idCount = 0;
	// Bumped by OnMapChange().
	// Compared against each submission's snapshotted mapGeneration to tell whether it predates the current map.
	static inline u32 currentMapGeneration = 0;
	// How long to wait for the global API to respond before finalizing with localUUID.
	static inline constexpr f64 timeout = 5.0f;
	// How long to wait before force-announcing with whatever responses have arrived.
	// Longer than timeout so the local DB still has time to respond after a global API timeout.
	static inline constexpr f64 announcementTimeout = 10.0f;
};

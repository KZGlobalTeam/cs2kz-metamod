#include "kz/mode/kz_mode.h"
#include "kz/option/kz_option.h"
#include "kz/timer/kz_timer.h"

#include "kz_global.h"

KZGlobalService2::MessageCallbackErased::MessageCallbackErased()
{
	this->createdAt = std::chrono::steady_clock::now();

	const i32 configuredResponseTimeoutSeconds = static_cast<i32>(KZOptionService::GetOptionInt("apiResponseTimeoutSeconds", 5));
	this->expiresAfter = std::chrono::seconds(5);

	if (configuredResponseTimeoutSeconds >= 1 && configuredResponseTimeoutSeconds <= 30)
	{
		this->expiresAfter = std::chrono::seconds(configuredResponseTimeoutSeconds);
	}
	else
	{
		KZ_LOG_WARN(LogChannel::Global, "`apiResponseTimeoutSeconds` (%i) is invalid: expected 1-30 seconds; using 5 seconds.\n",
					configuredResponseTimeoutSeconds);
	}
}

void KZGlobalService2::MessageCallbackErased::OnCancelled(const std::string &messageID, CancelReason reason)
{
	const char *reasonStr = "";

	switch (reason)
	{
		case CancelReason::Timeout:
		{
			reasonStr = "timed out";
		}
		break;

		case CancelReason::Disconnect:
		{
			reasonStr = "disconnected";
		}
		break;
	}

	std::chrono::milliseconds elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - this->createdAt);
	KZ_LOG_INFO(LogChannel::Global, "Cancelled WebSocket message (id=%s, %s, elapsed_ms=%lld)\n", messageID.c_str(), reasonStr,
				static_cast<long long>(elapsed.count()));
}

void KZGlobalService2::OnMapInfo::OnSuccess(KZ::api::messages::MapInfo &&mapInfo_)
{
	std::optional<KZ::api::Map> &mapInfo = mapInfo_.map;

	bool mapOk = false;
	std::string currentMapName = g_pKZUtils->GetCurrentMapName(&mapOk);

	if (mapOk && currentMapName != this->sentMapName)
	{
		KZ_LOG_INFO(LogChannel::Global, "Map changed since MapChange was sent (sent '%s', current '%s'); re-sending.\n", this->sentMapName.c_str(),
					currentMapName.c_str());
		KZGlobalService2::OnMapChange();
		return;
	}

	if (mapInfo.has_value())
	{
		char md5[33];
		g_pKZUtils->GetCurrentMapMD5(md5, sizeof(md5));
		if (mapInfo.has_value() && mapInfo.value().vpkChecksum != md5)
		{
			KZ_LOG_WARN(LogChannel::Global, "Checksum mismatch for current map (expected %s, got %s); treating as unapproved.\n", md5,
						mapInfo.value().vpkChecksum.c_str());
			mapOk = false;
		}
		else if (mapOk)
		{
			KZ_LOG_INFO(LogChannel::Global, "%s is approved.\n", mapInfo->name.c_str());
			RegisterGlobalCourseIDs(*mapInfo);
		}
		else
		{
			KZ_LOG_INFO(LogChannel::Global, "Failed to get current map name.\n");
		}
	}
	else
	{
		KZ_LOG_INFO(LogChannel::Global, "%s is not approved.\n", this->sentMapName.c_str());
		mapOk = false;
	}

	{
		std::lock_guard _guard(KZGlobalService2::currentMap.mutex);
		KZGlobalService2::currentMap.info = mapOk ? std::move(mapInfo) : std::nullopt;
		KZGlobalService2::currentMap.confirmed = true;
	}

	if (!mapOk)
	{
		return;
	}

	// The map change cleared every record cache.
	// Players who stayed connected get no new join ack to refill theirs.
	KZGlobalService2::UpdateRecordCache();
	for (KZPlayer *player : g_pKZPlayerManager->GetAllSlots())
	{
		if (player->IsAuthenticated())
		{
			player->globalService2->UpdatePlayerRecordCache();
		}
	}
}

void KZGlobalService2::OnPlayerJoinAck::OnSuccess(KZ::api::messages::PlayerJoinAck &&ack)
{
	KZ_LOG_INFO(LogChannel::Global, "Received `player_join_ack` response. (player.id=%llu, player.is_banned=%s, player.has_prime=%s)\n",
				this->steamID, ack.isBanned ? "true" : "false", ack.hasPrime ? "true" : "false");

	KZPlayer *player = g_pKZPlayerManager->SteamIdToPlayer(this->steamID);
	if (player == nullptr)
	{
		return;
	}

	player->globalService2->playerInfo.isBanned = ack.isBanned;
	player->hasPrime |= ack.hasPrime; // Players cannot lose Prime status.
	player->optionService->InitializeGlobalPrefs(ack.preferences.ToString());

	player->globalService2->UpdatePlayerRecordCache();
}

void KZGlobalService2::OnWorldRecordsForCache::OnSuccess(KZ::api::messages::WorldRecordsForCache &&records)
{
	for (const KZ::api::Record &record : records.records)
	{
		const KZCourseDescriptor *course = KZ::course::GetCourseByGlobalCourseID(record.course.id);

		if (course == nullptr)
		{
			KZ_LOG_WARN(LogChannel::Global, "Could not find current course?\n");
			continue;
		}

		PluginId modeID = KZ::mode::GetModeInfo(record.mode).id;

		// Never let a slower record overwrite a faster one.
		const PBData *cached = KZTimerService::GetGlobalCachedRecord(course, modeID);

		if (!cached || cached->overall.pbTime == 0 || record.time < cached->overall.pbTime)
		{
			KZTimerService::InsertRecordToCache(record.time, course, modeID, true, true, "", record.player.name.c_str(), record.id.c_str());
		}

		// Inserting may rehash the cache and invalidate the pointer above.
		cached = KZTimerService::GetGlobalCachedRecord(course, modeID);

		if (record.teleports == 0 && (!cached || cached->pro.pbTime == 0 || record.time < cached->pro.pbTime))
		{
			KZTimerService::InsertRecordToCache(record.time, course, modeID, false, true, "", record.player.name.c_str(), record.id.c_str());
		}
	}
}

void KZGlobalService2::OnPlayerRecords::OnSuccess(KZ::api::messages::PlayerRecords &&records)
{
	KZPlayer *player = g_pKZPlayerManager->SteamIdToPlayer(this->steamID);

	if (player == nullptr)
	{
		return;
	}

	for (const KZ::api::Record &record : records.records)
	{
		const KZCourseDescriptor *course = KZ::course::GetCourseByGlobalCourseID(record.course.id);

		if (course == nullptr)
		{
			continue;
		}

		PluginId modeID = KZ::mode::GetModeInfo(record.mode).id;

		// Never let a slower record overwrite a faster one.
		const PBData *cached = player->timerService->GetGlobalCachedPB(course, modeID);

		if (record.nubRank != 0 && (!cached || cached->overall.pbTime == 0 || record.time < cached->overall.pbTime))
		{
			player->timerService->InsertPBToCache(record.time, course, modeID, true, true, "", record.nubPoints);
		}

		// Inserting may rehash the cache and invalidate the pointer above.
		cached = player->timerService->GetGlobalCachedPB(course, modeID);

		if (record.proRank != 0 && record.teleports == 0 && (!cached || cached->pro.pbTime == 0 || record.time < cached->pro.pbTime))
		{
			player->timerService->InsertPBToCache(record.time, course, modeID, false, true, "", record.proPoints);
		}
	}
}

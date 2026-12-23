#include "cs2kz.h"

#include "kz/mode/kz_mode.h"
#include "kz/option/kz_option.h"
#include "kz/style/kz_style.h"

#include "kz_global.h"

static_function bool GetAPIKey(std::string &);

bool KZGlobalService::IsCurrentMapConfirmedNotGlobal()
{
	if (KZGlobalService::state.load() == State::Disconnected)
	{
		return true;
	}

	std::scoped_lock _guard(KZGlobalService::currentMap.mutex);
	return KZGlobalService::currentMap.confirmed && !KZGlobalService::currentMap.info.has_value();
}

void KZGlobalService::OnMapChange()
{
	bool mapNameOk = false;
	std::string currentMapName = g_pKZUtils->GetCurrentMapName(&mapNameOk);

	if (!mapNameOk)
	{
		KZ_LOG_WARN(LogChannel::Global, "Failed to get current map name. Cannot send `map_change` event.\n");
		return;
	}

	// Clear immediately so stale global map data isn't used for run submissions
	// while waiting for the API response.
	KZ_LOG_INFO(LogChannel::Global, "Sending map change for '%s'...\n", currentMapName.c_str());
	{
		std::scoped_lock _guard(KZGlobalService::currentMap.mutex);
		KZGlobalService::currentMap.info = std::nullopt;
		KZGlobalService::currentMap.confirmed = false;
	}

	KZ::api::messages::MapChange message;
	message.name = currentMapName;

	KZGlobalService::SendMessageToAPI(message, OnMapInfo(currentMapName));
}

void KZGlobalService::QueueReplayUpload(const UUID_t &recordID, const std::string &uploadKey, std::vector<char> &&replayData)
{
	KZGlobalService::replayManager.QueueUpload({recordID, uploadKey, std::move(replayData)});
}

KZGlobalService::GlobalCheck KZGlobalService::CheckGlobalStatus(KZPlayer *player)
{
	GlobalCheck status;
	status.playerAuthenticated = player->IsAuthenticated();
	if (!KZGlobalService::IsAvailable())
	{
		return status;
	}

	status.apiOnline = true;
	status.serverConnected = true;
	status.mapGlobal = KZGlobalService::WithCurrentMap([](const std::optional<KZ::api::Map> &mapInfo) { return mapInfo.has_value(); });
	status.playerGlobal = status.playerAuthenticated && !player->globalService->IsBanned();

	KZGlobalService::WithGlobalModes(
		[&](const GlobalModeChecksums &checksums)
		{
			const char *modeName = player->modeService->GetModeShortName();
			KZModeManager::ModePluginInfo modeInfo = KZ::mode::GetModeInfo(modeName);

			if (KZ_STREQ(modeName, "VNL"))
			{
				status.modeGlobal = KZ_STREQ(modeInfo.md5, checksums.vanilla.c_str());
			}
			else if (KZ_STREQ(modeName, "CKZ"))
			{
				status.modeGlobal = KZ_STREQ(modeInfo.md5, checksums.classic.c_str());
			}
		});

	KZGlobalService::WithGlobalStyles(
		[&](const std::vector<GlobalStyleChecksum> &checksums)
		{
			bool allValid = true;

			for (size_t i = 0; i < player->styleServices.size(); i++)
			{
				bool isValid = false;

				for (const GlobalStyleChecksum &checksum : checksums)
				{
					if (KZ::api::GetStyleApiName(player->styleServices[i]->GetStyleShortName()) == checksum.style)
					{
						auto styleInfo = KZ::style::GetStyleInfo(player->styleServices[i]);
						isValid = KZ_STREQ(styleInfo.md5, checksum.checksum.c_str());
						break;
					}
				}

				if (!isValid)
				{
					allValid = false;
					break;
				}
			}

			status.stylesGlobal = allValid;
		});

	return status;
}

void KZGlobalService::UpdateRecordCache()
{
	// clang-format off
	u16 currentMapID = KZGlobalService::WithCurrentMap([](const std::optional<KZ::api::Map> &mapInfo) {
		return mapInfo ? mapInfo->id : 0;
	});
	// clang-format on

	if (currentMapID == 0)
	{
		KZ_LOG_INFO(LogChannel::Global, "Current map is not global; not updating record cache\n");
		return;
	}

	KZ::api::messages::WantWorldRecordsForCache message {currentMapID};
	KZGlobalService::SendMessageToAPI(message, OnWorldRecordsForCache());
}

void KZGlobalService::UpdatePlayerRecordCache()
{
	u16 currentMapID = KZGlobalService::WithCurrentMap([](const std::optional<KZ::api::Map> &map) { return map ? map->id : 0; });

	if (currentMapID == 0)
	{
		return;
	}

	u64 steamID = this->player->GetSteamId64();

	KZ::api::messages::WantPlayerRecords message;
	message.mapID = currentMapID;
	message.playerID = steamID;

	KZGlobalService::SendMessageToAPI(message, OnPlayerRecords(steamID));
}

void KZGlobalService::SubmitBan(u64 steamID, std::string reason, std::string details)
{
	// TODO Anticheat: Implement this!
}

void KZGlobalService::Init()
{
	if (KZGlobalService::state.load() != State::Uninitialized)
	{
		return;
	}

	KZ_LOG_INFO(LogChannel::Global, "Initializing GlobalService...\n");

	std::shared_ptr<KZWebSocket> socket = std::make_shared<KZWebSocket>();

	if (!KZGlobalService::ConfigureWebSocket(socket))
	{
		KZGlobalService::state.store(State::Disconnected);
		return;
	}

	KZGlobalService::socket = std::make_unique<KZWebSocket::Handle>(KZWebSocket::SpawnDispatchThread(socket));

	KZGlobalService::EnforceConVars();

	KZ_LOG_INFO(LogChannel::Global, "GlobalService configured.\n");
}

void KZGlobalService::Cleanup()
{
	if (KZGlobalService::socket)
	{
		KZGlobalService::socket->Shutdown();
		KZGlobalService::state.store(State::Disconnected);
		KZGlobalService::socket.reset(nullptr);
	}

	KZGlobalService::state.store(State::Uninitialized);
	KZGlobalService::RestoreConVars();

	KZ_LOG_INFO(LogChannel::Global, "GlobalService cleaned up.\n");
}

void KZGlobalService::OnActivateServer()
{
	if (KZGlobalService::state.load() == State::Uninitialized)
	{
		KZGlobalService::Init();
	}

	// Ensure that no stale map data survives map changes.
	{
		std::scoped_lock _guard(KZGlobalService::currentMap.mutex);
		KZGlobalService::currentMap.info = {};
		KZGlobalService::currentMap.confirmed = {};
	}

	switch (KZGlobalService::state.load())
	{
		case State::Configured:
		{
			KZ_LOG_INFO(LogChannel::Global, "Starting WebSocket...\n");
			KZGlobalService::socket->Start();
			KZGlobalService::state.store(State::Connecting);
		}
		break;

		case State::HandshakeCompleted:
		{
			KZGlobalService::OnMapChange();
		}
		break;
	}
}

void KZGlobalService::OnServerGamePostSimulate()
{
	// Replays go over HTTP and don't have to wait for the WebSocket connection.
	KZGlobalService::replayManager.ProcessUploads();

	// Main-thread drain for everything the WebSocket thread queued up.
	// The callbacks run here and whatever they allocate belongs to Global too.

	if (KZGlobalService::socket)
	{
		State state = KZGlobalService::state.load();

		// TODO: make this a member so the allocation is reused?
		std::vector<KZWebSocket::Message> receivedMessages;

		switch (state)
		{
			case State::Connected:
			{
				KZGlobalService::InitiateWebSocketHandshake();
			}
			break;

			case State::HandshakeInitiated:
			{
				if (KZGlobalService::socket->ReceiveMessages(receivedMessages, 1) > 0)
				{
					KZWebSocket::Message receivedMessage = std::move(receivedMessages.back());
					receivedMessages.pop_back();

					if (!CompleteWebSocketHandshake(std::move(receivedMessage)))
					{
						// TODO
						assert(0);
					}
				}
			}
			break;

			case State::HandshakeCompleted:
			{
				KZGlobalService::socket->ReceiveMessages(receivedMessages);

				// pull out all callbacks collected so far
				std::unordered_map<std::string, std::unique_ptr<MessageCallbackErased>> callbacks;
				{
					std::scoped_lock _guard(KZGlobalService::socketMessageCallbacks.mutex);
					KZGlobalService::socketMessageCallbacks.callbacks.swap(callbacks);
				}

				for (const KZWebSocket::Message &message : receivedMessages)
				{
					KZ_LOG_DEBUG(LogChannel::Global, "processing message %s (%s)\n", message.id.c_str(), message.tag.c_str());

					{
						auto callbackHandle = callbacks.extract(message.id);

						if (callbackHandle)
						{
							KZ_LOG_INFO(LogChannel::Global, "Running callback for message %s...\n", message.id.c_str());

							if ((std::chrono::steady_clock::now() - callbackHandle.mapped()->createdAt) > callbackHandle.mapped()->expiresAfter)
							{
								callbackHandle.mapped()->OnCancelled(message.id, MessageCallbackErased::CancelReason::Timeout);
							}
							else
							{
								callbackHandle.mapped()->OnResponse(message);
							}
						}
						else
						{
							KZ_LOG_WARN(LogChannel::Global, "unrecognized incoming message (tag=%s)\n", message.tag.c_str());
						}
					}
				}

				// Time out callbacks whose response never arrived.
				// Without this they would sit in the map forever on a connection that stays open.
				const auto now = std::chrono::steady_clock::now();
				for (auto it = callbacks.begin(); it != callbacks.end();)
				{
					if ((now - it->second->createdAt) > it->second->expiresAfter)
					{
						it->second->OnCancelled(it->first, MessageCallbackErased::CancelReason::Timeout);
						it = callbacks.erase(it);
					}
					else
					{
						++it;
					}
				}

				// put back any callbacks we didn't end up processing
				if (!callbacks.empty())
				{
					std::scoped_lock _guard(KZGlobalService::socketMessageCallbacks.mutex);
					KZGlobalService::socketMessageCallbacks.callbacks.merge(callbacks);
				}
			}
			break;
		}
	}
}

void KZGlobalService::OnPlayerAuthorized()
{
	if (KZGlobalService::state.load() != State::HandshakeCompleted)
	{
		return;
	}

	if (!this->player->IsConnected())
	{
		return;
	}
	assert(this->player->IsAuthenticated());

	u64 steamID = this->player->GetSteamId64();
	std::string stringifiedSteamID = std::to_string(steamID);

	KZ::api::messages::PlayerJoin message;
	message.id = stringifiedSteamID;
	message.name = this->player->GetOriginalName();
	const char *ipAddress = this->player->GetIpAddress();
	if (ipAddress && !KZ_STREQI(ipAddress, "unknown"))
	{
		message.ipAddress = ipAddress;
	}
	else
	{
		message.ipAddress = "";
	}
	message.hasPrime = this->player->CheckPrime();

	KZGlobalService::SendMessageToAPI(message, OnPlayerJoinAck(steamID));
}

void KZGlobalService::OnClientDisconnect()
{
	if (KZGlobalService::state.load() != State::HandshakeCompleted)
	{
		return;
	}

	// A player who stays away already left the API when their client disconnected and joins it again once they are back.
	if (this->player->IsAway() || !this->player->IsAuthenticated())
	{
		return;
	}

	// The API replaces the stored preferences with whatever this message carries and will not take one without them.
	// Before the join ack arrives there is nothing safe to send and the next join covers the API's session bookkeeping.
	if (!this->player->optionService->CanSaveGlobalPrefs())
	{
		return;
	}

	u64 steamID = this->player->GetSteamId64();
	std::string stringifiedSteamID = std::to_string(steamID);

	KZ::api::messages::PlayerLeave message;
	message.id = stringifiedSteamID;
	message.name = this->player->GetOriginalName();

	std::string getPrefsError;
	std::string getPrefsResult;
	this->player->optionService->GetPreferencesAsJSON(&getPrefsError, &getPrefsResult);
	if (getPrefsError.empty())
	{
		message.preferences = Json(getPrefsResult.c_str());
	}

	KZGlobalService::SendMessageToAPI(message);
}

void KZGlobalService::OnPrimeStatusConfirmed()
{
	if (KZGlobalService::state.load() != State::HandshakeCompleted)
	{
		return;
	}

	KZ::api::messages::PlayerPrimeConfirmed message;
	message.id = this->player->GetSteamId64();

	KZGlobalService::SendMessageToAPI(message);
}

void KZGlobalService::PrintAnnouncements()
{
	std::scoped_lock _guard(KZGlobalService::globalAnnouncements.mutex);
	for (const KZ::api::messages::handshake::HelloAck::Announcement &announcement : KZGlobalService::globalAnnouncements.announcements)
	{
		time_t now = std::time(nullptr);
		if (announcement.startsAt > (u64)now || announcement.expiresAt < (u64)now)
		{
			continue;
		}
		if (!announcement.title.empty())
		{
			this->player->PrintChat(false, false, "{yellow}GLOBAL {grey}| %s", announcement.title.c_str());
		}
		if (!announcement.body.empty())
		{
			this->player->PrintChat(false, false, "%s", announcement.body.c_str());
		}
	}
}

void KZGlobalService::ReloadConfig()
{
	KZGlobalService::Cleanup();
	KZGlobalService::Init();

	if (KZGlobalService::state.load() != State::Configured)
	{
		return;
	}

	KZ_LOG_INFO(LogChannel::Global, "Starting WebSocket...\n");
	KZGlobalService::state.store(State::Connecting);
	KZGlobalService::socket->Start();
}

bool KZGlobalService::GetApiUrl(std::string &url)
{
	url = KZOptionService::GetOptionStr("apiUrl", "https://api.cs2kz.org");

	if (url.empty())
	{
		KZ_LOG_INFO(LogChannel::Global, "`apiUrl` is empty. GlobalService will be disabled.\n");
		return false;
	}

	if (url.size() < 4 || url.substr(0, 4) != "http")
	{
		KZ_LOG_INFO(LogChannel::Global, "`apiUrl` is invalid. GlobalService will be disabled.\n");
		return false;
	}

	return true;
}

bool KZGlobalService::ConfigureWebSocket(std::shared_ptr<KZWebSocket> &socket)
{
	std::string url;
	if (!GetApiUrl(url))
	{
		return false;
	}

	if (url.back() != '/')
	{
		url += "/";
	}

	url.replace(0, 4, "ws");
	url += "auth/cs2";

	KZ_LOG_DEBUG(LogChannel::Global, "API URL is `%s`.\n", url.c_str());

	std::string key;
	if (!GetAPIKey(key))
	{
		return false;
	}

	const i32 configuredPingIntervalSeconds = static_cast<i32>(KZOptionService::GetOptionInt("apiPingIntervalSeconds", 45));
	std::chrono::seconds pingInterval(45);

	if (configuredPingIntervalSeconds >= 5 && configuredPingIntervalSeconds <= 55)
	{
		pingInterval = std::chrono::seconds(configuredPingIntervalSeconds);
	}
	else
	{
		KZ_LOG_WARN(LogChannel::Global, "`apiPingIntervalSeconds` (%i) is invalid: expected 5-55 seconds; using 45 seconds.\n",
					configuredPingIntervalSeconds);
	}

	// clang-format off
	socket->Configure(url, {{"Authorization", std::string("Bearer ") + key}}, [=](const ix::WebSocketMessagePtr& message) {
		return KZGlobalService::OnWebSocketMessage(*socket, message);
	});
	// clang-format on

	socket->ConfigurePingInterval(pingInterval);

	KZGlobalService::state.store(State::Configured);

	return true;
}

void KZGlobalService::OnWebSocketMessage(KZWebSocket &socket, const ix::WebSocketMessagePtr &message)
{
	// Runs on the ixwebsocket thread.

	socket.OnMessage(message);

	switch (message->type)
	{
		case ix::WebSocketMessageType::Open:
			return KZGlobalService::OnWebSocketOpenMessage();

		case ix::WebSocketMessageType::Close:
			return KZGlobalService::OnWebSocketCloseMessage(message->closeInfo);

		case ix::WebSocketMessageType::Error:
			return KZGlobalService::OnWebSocketErrorMessage(message->errorInfo);

		default:
			return;
	}
}

void KZGlobalService::OnWebSocketOpenMessage()
{
	KZGlobalService::state.store(State::Connected);
}

void KZGlobalService::OnWebSocketCloseMessage(const ix::WebSocketCloseInfo &info)
{
	switch (info.code)
	{
		case 1008 /* POLICY VIOLATION */:
		{
			// These can be spurious.
			if ((info.reason.find("timeout") != info.reason.npos) || (info.reason.find("already connected") != info.reason.npos))
			{
				KZGlobalService::socket->EnableAutomaticReconnection();
				KZGlobalService::socket->SetMinWaitBetweenReconnectionRetries(std::chrono::seconds(5));
			}
		}
		break;
	}

	if (KZGlobalService::socket->MayReconnect())
	{
		KZGlobalService::state.store(State::Configured);
	}
	else
	{
		KZGlobalService::state.store(State::Disconnected);
	}
}

void KZGlobalService::OnWebSocketErrorMessage(const ix::WebSocketErrorInfo &info)
{
	if (!KZGlobalService::socket->MayReconnect())
	{
		KZGlobalService::state.store(State::Disconnected);
	}
}

void KZGlobalService::InitiateWebSocketHandshake()
{
	State currentState = KZGlobalService::state.load();

	if (currentState != State::Connected)
	{
		return;
	}

	if (!KZGlobalService::state.compare_exchange_strong(currentState, State::HandshakeInitiated))
	{
		return;
	}

	KZ_LOG_INFO(LogChannel::Global, "Initiating WebSocket handshake...\n");

	bool mapNameOk = false;
	KZGlobalService::socketHandshakeState.expectedMapName = g_pKZUtils->GetCurrentMapName(&mapNameOk);

	if (!mapNameOk)
	{
		KZ_LOG_WARN(LogChannel::Global, "Failed to get current map name.\n");
		KZGlobalService::state.store(State::Disconnected);
		return;
	}

	KZ::api::messages::handshake::Hello hello(g_KZPlugin.GetMD5(), KZGlobalService::socketHandshakeState.expectedMapName.c_str(),
											  g_pKZUtils->GetServerGlobals()->maxClients);

	for (Player *player : g_pPlayerManager->GetAllSlots())
	{
		if (player->IsAuthenticated())
		{
			hello.AddPlayer(player->GetSteamId64(), player->GetOriginalName());
		}
	}

	KZWebSocket::Message helloMessage(hello);
	KZGlobalService::socketHandshakeState.helloMessageID = helloMessage.id;

	KZGlobalService::socket->SendMessage(std::move(helloMessage));
}

bool KZGlobalService::CompleteWebSocketHandshake(KZWebSocket::Message &&receivedMessage)
{
	if (receivedMessage.id != KZGlobalService::socketHandshakeState.helloMessageID)
	{
		KZ_LOG_WARN(LogChannel::Global, "First message received has an unexpected ID\n");
		return false;
	}

	if (receivedMessage.tag != "hello_ack")
	{
		KZ_LOG_WARN(LogChannel::Global, "First message received is not a hello ack?\n");
		return false;
	}

	KZ::api::messages::handshake::HelloAck ack;

	if (!ack.FromJson(receivedMessage.data))
	{
		KZ_LOG_WARN(LogChannel::Global, "Failed to decode hello ack\n");
		return false;
	}

	KZ_LOG_INFO(LogChannel::Global, "Completing WebSocket handshake...\n");

	State currentState = KZGlobalService::state.load();

	bool mapMismatch = false;

	{
		bool mapOk = false;
		std::string currentMapName = g_pKZUtils->GetCurrentMapName(&mapOk);

		if (mapOk && currentMapName == KZGlobalService::socketHandshakeState.expectedMapName)
		{
			char md5[33];
			g_pKZUtils->GetCurrentMapMD5(md5, sizeof(md5));
			if (!ack.mapInfo.has_value())
			{
				KZ_LOG_WARN(LogChannel::Global, "Current map %s is not approved.\n", currentMapName.c_str());
				mapOk = false;
			}
			else if (ack.mapInfo.value().vpkChecksum != md5)
			{
				KZ_LOG_WARN(LogChannel::Global, "Checksum mismatch for current map (expected %s, got %s); treating as unapproved.\n", md5,
							ack.mapInfo.value().vpkChecksum.c_str());
				mapOk = false;
			}
		}
		else
		{
			KZ_LOG_INFO(LogChannel::Global, "Map changed during handshake (sent '%s', current '%s'); re-sending map_change.\n",
						KZGlobalService::socketHandshakeState.expectedMapName.c_str(), mapOk ? currentMapName.c_str() : "<unknown>");
			mapOk = false;
			mapMismatch = true;
		}

		if (mapOk)
		{
			KZGlobalService::RegisterGlobalCourseIDs(ack.mapInfo.value());
		}

		{
			std::scoped_lock _guard(KZGlobalService::currentMap.mutex);
			KZGlobalService::currentMap.info = mapOk ? std::move(ack.mapInfo) : std::nullopt;
			KZGlobalService::currentMap.confirmed = true;
		}
	}

	{
		std::scoped_lock _guard(KZGlobalService::globalModes.mutex);

		for (const KZ::api::messages::handshake::HelloAck::ModeInfo &modeInfo : ack.modes)
		{
			switch (modeInfo.mode)
			{
				case KZ::api::Mode::Vanilla:
				{
#ifdef _WIN32
					KZGlobalService::globalModes.checksums.vanilla = modeInfo.windowsChecksum;
#else
					KZGlobalService::globalModes.checksums.vanilla = modeInfo.linuxChecksum;
#endif
				}
				break;

				case KZ::api::Mode::Classic:
				{
#ifdef _WIN32
					KZGlobalService::globalModes.checksums.classic = modeInfo.windowsChecksum;
#else
					KZGlobalService::globalModes.checksums.classic = modeInfo.linuxChecksum;
#endif
				}
				break;
			}
		}
	}

	{
		std::scoped_lock _guard(KZGlobalService::globalStyles.mutex);
		KZGlobalService::globalStyles.checksums.clear();

		for (const KZ::api::messages::handshake::HelloAck::StyleInfo &styleInfo : ack.styles)
		{
#ifdef _WIN32
			const std::string &checksum = styleInfo.windowsChecksum;
#else
			const std::string &checksum = styleInfo.linuxChecksum;
#endif

			KZGlobalService::globalStyles.checksums.emplace_back(KZGlobalService::GlobalStyleChecksum {styleInfo.style, checksum});
		}
	}

	{
		std::scoped_lock _guard(KZGlobalService::globalAnnouncements.mutex);
		KZGlobalService::globalAnnouncements.announcements.swap(ack.announcements);
	}

	if (!KZGlobalService::state.compare_exchange_strong(currentState, KZGlobalService::State::HandshakeCompleted))
	{
		KZ_LOG_INFO(LogChannel::Global, "State changed unexpectedly during `CompleteHandshake()`.\n");
	}

	if (mapMismatch)
	{
		KZGlobalService::OnMapChange();
	}
	else
	{
		KZGlobalService::UpdateRecordCache();
	}

	for (KZPlayer *player : g_pKZPlayerManager->GetAllSlots())
	{
		if (player->IsAuthenticated())
		{
			player->globalService->OnPlayerAuthorized();
		}
	}

	return true;
}

void KZGlobalService::RegisterGlobalCourseIDs(const KZ::api::Map &mapInfo)
{
	for (const auto &course : mapInfo.courses)
	{
		KZ::course::UpdateCourseGlobalID(course.name.c_str(), course.id);
		KZ_LOG_INFO(LogChannel::Global, "Registered course '%s' with ID %i!\n", course.name.c_str(), course.id);
	}
}

bool GetAPIKey(std::string &key)
{
	key = KZOptionService::GetOptionStr("apiKey");

	if (key.empty())
	{
		KZ_LOG_INFO(LogChannel::Global, "`apiKey` is empty. GlobalService will be disabled.\n");
		return false;
	}

	return true;
}

#pragma once

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

#include "kz/kz.h"

#include "utils/json.h"
#include "utils/ws.h"

#include "kz/global/api.h"
#include "kz/global/messages.h"

class KZGlobalService : public KZBaseService
{
public:
	using KZBaseService::KZBaseService;

	struct PlayerIdentifier
	{
		static PlayerIdentifier SteamID(u64 steamID)
		{
			PlayerIdentifier identifier;
			identifier.value = std::to_string(steamID);
			return identifier;
		}

		static PlayerIdentifier Name(std::string_view name)
		{
			PlayerIdentifier identifier;
			identifier.value = name;
			return identifier;
		}

		std::string_view Value() const
		{
			return this->value;
		}

	private:
		std::string value;
	};

	struct GlobalModeChecksums
	{
		std::string vanilla;
		std::string classic;
	};

	struct GlobalStyleChecksum
	{
		std::string style;
		std::string checksum;
	};

private:
	enum class State
	{
		Uninitialized,
		Configured,
		Connecting,
		Connected,

		/**
		 * The state after we sent our `hello` message to the API.
		 */
		HandshakeInitiated,

		/**
		 * The state after we received a `hello_ack` response to our `hello` message from the API.
		 *
		 * This is the final "in operation" state when the connection can actually be "used" for normal message exchange.
		 */
		HandshakeCompleted,

		Disconnected,
	};

	/**
	 * The current connection state
	 */
	static inline std::atomic<State> state = State::Uninitialized;

	// is `nullptr` only when `state == Uninitialized`
	static inline std::unique_ptr<KZWebSocket::Handle> socket = nullptr;

	static inline struct
	{
		std::string helloMessageID;
		std::string expectedMapName;
	} socketHandshakeState;

	class MessageCallbackErased
	{
		friend class KZGlobalService;

		enum class CancelReason
		{
			Timeout,
			Disconnect,
		};

		std::chrono::time_point<std::chrono::steady_clock> createdAt;
		std::chrono::seconds expiresAfter;

	public:
		MessageCallbackErased();
		virtual ~MessageCallbackErased() = default;

	protected:
		virtual void OnResponse(const KZWebSocket::Message &) = 0;
		virtual void OnCancelled(const std::string &messageID, CancelReason reason);
	};

	static inline struct
	{
		std::mutex mutex;
		std::unordered_map<std::string, std::unique_ptr<MessageCallbackErased>> callbacks;
	} socketMessageCallbacks;

	/**
	 * Information about the current player we received from the API when the player connected.
	 */
	struct PlayerInfo
	{
		bool isBanned;
	} playerInfo;

	/**
	 * API information about the current map.
	 */
	static inline struct CurrentMap
	{
		std::mutex mutex;
		std::optional<KZ::api::Map> info;
		// Set to false when a map_change request is in-flight (info is pending).
		// Set to true once the API response has been processed (global or not).
		bool confirmed;
	} currentMap;

	static void OnMapChange();

	/**
	 * API information about modes.
	 */
	static inline struct GlobalModes
	{
		std::mutex mutex;
		GlobalModeChecksums checksums;
	} globalModes;

	/**
	 * API information about styles.
	 */
	static inline struct GlobalStyles
	{
		std::mutex mutex;
		std::vector<GlobalStyleChecksum> checksums;
	} globalStyles;

	/**
	 * API announcements.
	 */
	static inline struct GlobalAnnouncements
	{
		std::mutex mutex;
		std::vector<KZ::api::messages::handshake::HelloAck::Announcement> announcements;
	} globalAnnouncements;

	static inline struct ReplayManager
	{
		// Replays are uploaded with `POST {apiUrl}/records/{record_id}/replay`.
		// The single-use key from the record's `new-record` ack authorizes them.
		struct PendingUpload
		{
			UUID_t recordID;
			std::string uploadKey;
			std::vector<char> replayData;
			u32 attempts {};
			std::chrono::steady_clock::time_point notBefore {};
		};

		static constexpr u32 maxUploadAttempts = 3;
		static constexpr std::chrono::seconds uploadRetryDelay = std::chrono::seconds(2);

		std::mutex mutex;
		std::vector<PendingUpload> pendingUploads;

		void QueueUpload(PendingUpload &&upload);
		void ProcessUploads();
		static void RetryUpload(std::shared_ptr<PendingUpload> upload, const char *reason);
	} replayManager;

public:
	template<typename Data>
	class MessageCallback : public MessageCallbackErased
	{
	protected:
		virtual void OnResponse(const KZWebSocket::Message &message) override
		{
			if (message.tag == "error")
			{
				KZ::api::messages::Error error;

				if (error.FromJson(message.data))
				{
					this->OnError(error);
				}
				else
				{
					KZ_LOG_WARN(LogChannel::Global, "Failed to decode error message data.\n");
				}
			}
			else if (message.tag == Data::tag)
			{
				Data data;

				if (data.FromJson(message.data))
				{
					this->OnSuccess(std::move(data));
				}
				else
				{
					KZ_LOG_WARN(LogChannel::Global, "Failed to decode `%s` message data.\n", message.tag.c_str());
				}
			}
			else
			{
				KZ_LOG_WARN(LogChannel::Global, "Received unexpected tag `%s` (expected `%s`).\n", message.tag.c_str(), Data::tag);
			}
		}

		virtual void OnCancelled(const std::string &messageID, CancelReason reason) override
		{
			MessageCallbackErased::OnCancelled(messageID, reason);
			this->OnCancelled();
		}

		virtual void OnSuccess(Data &&messageData) = 0;

		virtual void OnError(const KZ::api::messages::Error &error)
		{
			KZ_LOG_WARN(LogChannel::Global, "Received error response to WebSocket message: %s\n", error.message.c_str());
		}

		virtual void OnCancelled() {}
	};

	template<typename F>
	static auto WithCurrentMap(F &&f)
	{
		std::scoped_lock _guard(currentMap.mutex);
		const std::optional<KZ::api::Map> &mapInfo = currentMap.info;
		bool confirmed = currentMap.confirmed;

		if constexpr (std::is_invocable_v<F, const std::optional<KZ::api::Map> &>)
		{
			return f(mapInfo);
		}
		else if constexpr (std::is_invocable_v<F, const std::optional<KZ::api::Map> &, bool>)
		{
			return f(mapInfo, confirmed);
		}
		else
		{
			static_assert(false, "function must be invocable with `const std::optional<KZ::api::Map> &`");
		}
	}

	template<typename F>
	static auto WithGlobalModes(F &&f)
	{
		std::scoped_lock _guard(globalModes.mutex);
		const GlobalModeChecksums &checksums = globalModes.checksums;
		return f(checksums);
	}

	template<typename F>
	static auto WithGlobalStyles(F &&f)
	{
		std::scoped_lock _guard(globalStyles.mutex);
		const std::vector<GlobalStyleChecksum> &checksums = globalStyles.checksums;
		return f(checksums);
	}

	static void Init();
	static void Cleanup();

	// Frees the heap-allocated ConVar references.
	// Plugin unload only.
	static void CleanupConVars();

	static void OnActivateServer();
	static void OnServerGamePostSimulate();
	void OnPlayerAuthorized();
	void OnClientDisconnect();

	/**
	 * Sends a message to the API that the player has been confirmed to have prime status.
	 */
	void OnPrimeStatusConfirmed();

	void PrintAnnouncements();

	static void UpdateRecordCache();

	// Fetches this player's global records on the current map into their PB cache.
	void UpdatePlayerRecordCache();

	struct GlobalCheck
	{
		bool apiOnline = false;
		bool serverConnected = false;
		bool mapGlobal = false;
		bool playerAuthenticated = false;
		bool playerGlobal = false;
		bool modeGlobal = false;
		bool stylesGlobal = false;

		bool RunsGlobal() const
		{
			return this->serverConnected && this->mapGlobal && this->playerGlobal && this->modeGlobal && this->stylesGlobal;
		}
	};

	// Runs the checks of !gc for the player's mode and styles.
	// Everything but the player's authentication fails while the server isn't connected to the API.
	static GlobalCheck CheckGlobalStatus(KZPlayer *player);

	static void QueueReplayUpload(const UUID_t &recordID, const std::string &uploadKey, std::vector<char> &&replayData);

	struct QueryPBParams
	{
		PlayerIdentifier player;
		std::string_view map;
		std::string_view course;
		KZ::api::Mode mode;
		std::vector<std::string_view> styles;
	};

	template<typename CB>
	static bool QueryPB(const QueryPBParams &params, CB &&callback)
	{
		if (!IsAvailable())
		{
			return false;
		}

		KZ::api::messages::WantPersonalBest message;
		message.player = params.player.Value();
		message.map = params.map;
		message.course = params.course;
		message.mode = params.mode;
		for (std::string_view style : params.styles)
		{
			message.styles.push_back(KZ::api::GetStyleApiName(style));
		}

		return SendMessageToAPI(message, std::forward<CB>(callback));
	}

	struct QueryCourseTopParams
	{
		std::string_view map;
		std::string_view course;
		KZ::api::Mode mode;
		u32 limit;
		u32 offset;
	};

	template<typename CB>
	static bool QueryCourseTop(const QueryCourseTopParams &params, CB &&callback)
	{
		if (!IsAvailable())
		{
			return false;
		}

		KZ::api::messages::WantCourseTop message;
		message.map = params.map;
		message.course = params.course;
		message.mode = params.mode;
		message.limit = params.limit;
		message.offset = params.offset;

		return SendMessageToAPI(message, std::forward<CB>(callback));
	}

	// Fetches any map's details.
	// The callback receives a std::optional<KZ::api::Map>.
	template<typename CB>
	static bool QueryMapInfo(std::string_view map, CB &&callback)
	{
		if (!IsAvailable())
		{
			return false;
		}

		KZ::api::messages::WantMapInfo message;
		message.map = map;

		return SendMessageToAPI(message, std::forward<CB>(callback));
	}

	template<typename CB>
	static bool QueryWorldRecords(std::string_view map, std::string_view course, KZ::api::Mode mode, CB &&callback)
	{
		if (!IsAvailable())
		{
			return false;
		}

		KZ::api::messages::WantWorldRecords message;
		message.map = map;
		message.course = course;
		message.mode = mode;

		return SendMessageToAPI(message, std::forward<CB>(callback));
	}

	struct RecordData
	{
		u16 filterID;
		f64 time;
		u32 teleports;
		std::string modeMD5;
		std::vector<KZ::api::StyleInfo> styles;
		std::string metadata;
	};

	enum class SubmitRecordResult
	{
		/**
		 * We are not connected to the API and also won't connect later.
		 */
		NotConnected,

		/**
		 * The player is not authenticated / does not have prime status.
		 */
		PlayerNotAuthenticated,

		/**
		 * The current map is not global.
		 */
		MapNotGlobal,

		/**
		 * We queued up the record to be submitted as soon as possible.
		 */
		Queued,

		/**
		 * We queued up the record to be submitted as soon as possible, and it's likely that it will actually get sent reasonably soon.
		 */
		QueuedAndWillProbablyBeSentVerySoon
	};

	template<typename CB>
	SubmitRecordResult SubmitRecord(const RecordData &data, CB &&callback)
	{
		if (!this->player->IsAuthenticated() || !this->player->CheckPrime())
		{
			return SubmitRecordResult::PlayerNotAuthenticated;
		}

		// clang-format off
		bool currentMapIsGlobal = WithCurrentMap([](const std::optional<KZ::api::Map> &mapInfo) {
			return mapInfo.has_value();
		});
		// clang-format on

		if (!currentMapIsGlobal)
		{
			KZ_LOG_INFO(LogChannel::Global, "Cannot submit record on non-global map.\n");
			return SubmitRecordResult::MapNotGlobal;
		}

		KZ::api::messages::NewRecord message;
		message.playerID = this->player->GetSteamId64();
		message.filterID = data.filterID;
		message.modeChecksum = data.modeMD5;
		message.styles = data.styles;
		message.teleports = data.teleports;
		message.time = data.time;
		message.metadata = data.metadata;

		SendMessageToAPI(message, std::forward<CB>(callback));

		switch (KZGlobalService::state.load())
		{
			case State::Configured:
				return SubmitRecordResult::Queued;

			case State::Connecting: /* fallthrough */
			case State::Connected:
				return SubmitRecordResult::QueuedAndWillProbablyBeSentVerySoon;

			default:
				return SubmitRecordResult::NotConnected;
		}
	}

	static void SubmitBan(u64 steamID, std::string reason, std::string details);

	/**
	 * Applies a reloaded server configuration by restarting the WebSocket connection.
	 *
	 * Must be called on the main thread. Blocks until the WebSocket thread has been joined.
	 */
	static void ReloadConfig();

	static bool GetApiUrl(std::string &);

	static bool IsAvailable()
	{
		return state.load() == State::HandshakeCompleted;
	}

	static bool MayBecomeAvailable()
	{
		return state.load() != State::Disconnected;
	}

	/**
	 * Returns true only when the API has confirmed the current map is NOT global.
	 * Returns false if the map IS global or if the API response is still pending.
	 * Also returns true when the service is permanently disconnected because a global confirmation will never arrive in that case.
	 */
	static bool IsCurrentMapConfirmedNotGlobal();

	/**
	 * Whether the player is globally banned.
	 */
	bool IsBanned() const
	{
		return this->playerInfo.isBanned;
	}

private:
	static void EnforceConVars();
	static void RestoreConVars();

	static bool ConfigureWebSocket(std::shared_ptr<KZWebSocket> &);

	// Called on the WS thread and is therefore async.
	static void OnWebSocketMessage(KZWebSocket &, const ix::WebSocketMessagePtr &);

	/**
	 * Helper function called by `OnWebSocketMessage()` if we get an `Open` message.
	 */
	static void OnWebSocketOpenMessage();

	/**
	 * Helper function called by `OnWebSocketMessage()` if we get a `Close` message.
	 */
	static void OnWebSocketCloseMessage(const ix::WebSocketCloseInfo &);

	/**
	 * Helper function called by `OnWebSocketMessage()` if we get an `Error` message.
	 */
	static void OnWebSocketErrorMessage(const ix::WebSocketErrorInfo &);

	static void InitiateWebSocketHandshake();
	static bool CompleteWebSocketHandshake(KZWebSocket::Message &&helloAckMessage);

	/**
	 * Sends a message to the API.
	 */
	template<typename T>
	static bool SendMessageToAPI(const T &data)
	{
		if (!KZGlobalService::socket || (!KZGlobalService::socket->IsConnected() && KZGlobalService::socket->MayReconnect()))
		{
			return false;
		}

		return KZGlobalService::socket->SendMessage(KZWebSocket::Message(data));
	}

	template<typename T, typename CB>
	static bool SendMessageToAPI(const T &data, CB &&callback)
	{
		if (!KZGlobalService::socket || (!KZGlobalService::socket->IsConnected() && KZGlobalService::socket->MayReconnect()))
		{
			return false;
		}

		KZWebSocket::Message message(data);
		std::string messageID(message.id);

		if (!KZGlobalService::socket->SendMessage(std::move(message)))
		{
			return false;
		}

		{
			std::scoped_lock _guard(KZGlobalService::socketMessageCallbacks.mutex);

			// clang-format off
			KZGlobalService::socketMessageCallbacks.callbacks.emplace(std::move(messageID),
			                                                           std::make_unique<CB>(std::forward<CB>(callback)));
			// clang-format on
		}

		return true;
	}

	static void RegisterGlobalCourseIDs(const KZ::api::Map &mapInfo);

private:
	struct OnMapInfo : public MessageCallback<KZ::api::messages::MapInfo>
	{
		std::string sentMapName;

		OnMapInfo(const std::string &sentMapName) : sentMapName(sentMapName) {}

		virtual void OnSuccess(KZ::api::messages::MapInfo &&) override;
	};

	struct OnPlayerJoinAck : public MessageCallback<KZ::api::messages::PlayerJoinAck>
	{
		u64 steamID;

		OnPlayerJoinAck(u64 steamID) : steamID(steamID) {}

		virtual void OnSuccess(KZ::api::messages::PlayerJoinAck &&) override;
	};

	struct OnWorldRecordsForCache : public MessageCallback<KZ::api::messages::WorldRecordsForCache>
	{
		virtual void OnSuccess(KZ::api::messages::WorldRecordsForCache &&) override;
	};

	struct OnPlayerRecords : public MessageCallback<KZ::api::messages::PlayerRecords>
	{
		u64 steamID;

		OnPlayerRecords(u64 steamID) : steamID(steamID) {}

		virtual void OnSuccess(KZ::api::messages::PlayerRecords &&) override;
	};
};

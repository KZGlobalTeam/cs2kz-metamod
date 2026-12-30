#pragma once

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

#include <vendor/ixwebsocket/ixwebsocket/IXWebSocket.h>

#include "common.h"
#include "cs2kz.h"
#include "kz/kz.h"
#include "kz/timer/submission.h"
#include "utils/json.h"
#include "messages.h"

class KZGlobalService : public KZBaseService
{
	using KZBaseService::KZBaseService;

public:
	enum class MessageCallbackCancelReason
	{
		Timeout,
		Disconnect,
		SendFailed,
	};

	struct PlayerIdentifier
	{
		inline static PlayerIdentifier SteamID(u64 steamID)
		{
			PlayerIdentifier identifier;
			identifier.value = std::to_string(steamID);
			return identifier;
		}

		inline static PlayerIdentifier Name(std::string_view name)
		{
			PlayerIdentifier identifier;
			identifier.value = name;
			return identifier;
		}

		inline std::string_view Value() const
		{
			return this->value;
		}

	private:
		std::string value;
	};

private:
	class MessageCallbackInternal
	{
	public:
		using CancelReason = MessageCallbackCancelReason;

		MessageCallbackInternal();
		virtual ~MessageCallbackInternal() = default;

		const char *requestEvent = "";
		std::chrono::time_point<std::chrono::steady_clock> sentAt;
		std::chrono::seconds expiresAfter;

		virtual void OnResponse(u32 messageID, const Json &payload) = 0;

		virtual void OnError(u32 messageID, const KZ::api::messages::Error &error)
		{
			KZ_LOG_WARN(LogChannel::Global, "Received error response to WebSocket message (id=%u): %s\n", messageID, error.message.c_str());
		}

		virtual void OnCancelled(u32 messageID, CancelReason reason)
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

				case CancelReason::SendFailed:
				{
					reasonStr = "send failed";
				}
				break;
			}

			const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - sentAt);
			KZ_LOG_INFO(LogChannel::Global, "Cancelled WebSocket message (id=%u, event=%s, %s, elapsed_ms=%lld)\n", messageID, requestEvent,
						reasonStr, static_cast<long long>(elapsed.count()));
		}
	};

public:
	template<typename Response>
	class MessageCallback : public MessageCallbackInternal
	{
		std::function<void(const Response &)> onResponse;
		std::function<void(const KZ::api::messages::Error &)> onError;
		std::function<void(CancelReason)> onCancelled;

		void OnResponse(u32 messageID, const Json &payload) override
		{
			Response response;

			if (payload.Decode(response))
			{
				this->onResponse(response);
			}
			else
			{
				KZ_LOG_WARN(LogChannel::Global, "Received unknown payload as WebSocket response. (id=%u)\n", messageID);
			}
		}

		void OnError(u32 messageID, const KZ::api::messages::Error &error) override
		{
			MessageCallbackInternal::OnError(messageID, error);
			this->onError(error);
		}

		void OnCancelled(u32 messageID, CancelReason reason) override
		{
			MessageCallbackInternal::OnCancelled(messageID, reason);
			this->onCancelled(reason);
		}

	public:
		// clang-format off
		template<typename OnResponse, typename... Args>
		explicit MessageCallback(OnResponse &&onResponse, Args &&...args)
			: onResponse([cb = std::bind(std::move(onResponse), std::placeholders::_1, std::forward<Args>(args)...)] (const Response &response) { cb(response); })
			, onError([](const KZ::api::messages::Error &) {})
			, onCancelled([](CancelReason) {})
		// clang-format on
		{
		}

		inline void Timeout(std::chrono::seconds duration)
		{
			this->expiresAfter = duration;
		}

		template<typename CB>
		void OnError(CB &&onError)
		{
			this->onError = std::move(onError);
		}

		template<typename CB>
		void OnCancelled(CB &&onCancelled)
		{
			this->onCancelled = std::move(onCancelled);
		}
	};

private:
	enum class State
	{
		/**
		 * The state before `Init()` is called and after `Cleanup()` has been called.
		 */
		Uninitialized,

		/**
		 * The state after `Init()` has been called when the WebSocket has been configured but not yet started.
		 */
		Configured,

		/**
		 * The state after `WS::socket->start()` has been called.
		 */
		Connecting,

		/**
		 * The state after the WebSocket connection has been fully established.
		 */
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

		/**
		 * The state after we've been disconnected but haven't yet reconnected.
		 */
		Reconnecting,

		/**
		 * The state when we're not connected and don't plan on connecting anymore either.
		 */
		Disconnected,
	};

	static inline std::atomic<State> state = State::Uninitialized;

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

	/**
	 * Functions that must be executed on the main thread.
	 *
	 * These are used for lifecycle management and state transitions that need to happen on the main thread
	 * (e.g. because we need to get the curren map name).
	 */
	static inline struct Callbacks
	{
		std::mutex mutex;
		std::optional<KZ::api::messages::handshake::HelloAck> helloAck;
		std::vector<std::function<void()>> queue;
	} callbacks;

	template<typename CB>
	inline static void QueueCallback(CB &&callback)
	{
		{
			std::lock_guard _guard(KZGlobalService::callbacks.mutex);
			KZGlobalService::callbacks.queue.emplace_back(std::move(callback));
		}
	}

	/**
	 * All the WebSocket-related state.
	 */
	static inline struct WS
	{
		/**
		 * A partially parsed WebSocket message.
		 */
		struct ReceivedMessage
		{
			/**
			 * The message ID.
			 *
			 * This is either the same ID as a message we sent earlier (indicating a response) or 0.
			 */
			u32 id;

			/**
			 * The message we sent earlier (to which this is the reply) triggered an error.
			 */
			bool isError;

			/**
			 * The rest of the payload to be parsed according to `MessageType` later.
			 */
			Json payload;
		};

		// INVARIANT: should be `nullptr` when `state == Uninitialized`, and a valid pointer otherwise
		static inline std::unique_ptr<ix::WebSocket> socket = nullptr;

		// The API refused this connection because it still has an older one from us.
		static inline std::atomic<bool> alreadyConnected = false;

		/**
		 * WebSocket messages we have received but not yet processed.
		 *
		 * These are processed on the main thread and potentially passed into callbacks stored in
		 * `messageCallbacks.queue`.
		 */
		static inline struct ReceivedMessages
		{
			std::mutex mutex;
			std::vector<ReceivedMessage> queue;
		} receivedMessages;

		/**
		 * Callbacks for sent messages we expect to get a reply to.
		 *
		 * The key is the message ID we used to send the original message.
		 * The API will respond with a message that has the same ID.
		 * The callback itself is given the message data extracted when we received the message.
		 */
		static inline struct MessageCallbacks
		{
			std::mutex mutex;
			std::unordered_map<u32, std::unique_ptr<MessageCallbackInternal>> callbacks;
		} messageCallbacks;

		/**
		 * Callback for `IXWebSocket`; called on every received message.
		 */
		static void OnMessage(const ix::WebSocketMessagePtr &message);

		/**
		 * Helper function called by `OnMessage()` if we get an `Open` message.
		 */
		static void OnOpenMessage();

		/**
		 * Helper function called by `WS_OnMessage()` if we get a `Close` message.
		 */
		static void OnCloseMessage(const ix::WebSocketCloseInfo &closeInfo);

		/**
		 * Helper function called by `WS_OnMessage()` if we get an `Error` message.
		 */
		static void OnErrorMessage(const ix::WebSocketErrorInfo &errorInfo);

		/**
		 * The map name sent in the `hello` message to validate the `hello_ack` response.
		 */
		static inline std::string handshakeMapName;

		/**
		 * Initiates the WebSocket handshake with the API.
		 *
		 * This sends the `hello` message.
		 */
		static void InitiateHandshake();

		/**
		 * Completes the WebSocket handshake with the API.
		 *
		 * This is called once we have received the `hello_ack` response to our `hello` message we sent earlier in
		 * `WS_InitiateHandshake()`.
		 */
		static void CompleteHandshake(KZ::api::messages::handshake::HelloAck &&ack);

		/**
		 * Sends the given payload as a WebSocket message.
		 */
		template<typename Payload>
		static bool SendMessage(const Payload &payload)
		{
			u32 messageID;
			const char *messageType;
			Json messagePayload;
			if (!SendMessageImpl(messageID, messageType, messagePayload, payload))
			{
				KZ_LOG_WARN(LogChannel::Global, "WebSocket send failed (id=%u, event=%s)\n", messageID, messageType);
				return false;
			}
			return true;
		}

		/**
		 * Sends the given payload as a WebSocket message and queues the given `callback` to be executed when a response is received.
		 * On failure, cancels the callback synchronously and returns false without queuing it.
		 */
		template<typename Payload, typename Callback>
		static bool SendMessage(const Payload &payload, Callback &&callback)
		{
			u32 messageID;
			const char *messageType;
			Json messagePayload;

			std::unique_ptr<MessageCallbackInternal> erasedCallback = std::make_unique<Callback>(std::move(callback));
			erasedCallback->requestEvent = Payload::Name();
			erasedCallback->sentAt = std::chrono::steady_clock::now();

			if (!SendMessageImpl(messageID, messageType, messagePayload, payload))
			{
				erasedCallback->OnCancelled(messageID, MessageCallbackCancelReason::SendFailed);
				return false;
			}

			{
				std::lock_guard _guard(messageCallbacks.mutex);
				messageCallbacks.callbacks.emplace(messageID, std::move(erasedCallback));
			}

			return true;
		}

	private:
		static inline std::atomic<u32> nextMessageID = 1;

		static inline u32 NextMessageID()
		{
			return nextMessageID.fetch_add(1, std::memory_order_relaxed);
		}

		/**
		 * Implementation detail of `SendMessage()`.
		 *
		 * It initializes the first 3 parameters and encodes `Payload`.
		 */
		template<typename Payload>
		static bool SendMessageImpl(u32 &messageID, const char *&messageType, Json &messagePayload, const Payload &payload)
		{
			messageID = NextMessageID();
			KZ_LOG_DEBUG(LogChannel::Global, "assigned message ID %u\n", messageID);
			messageType = Payload::Name();

			if (!messagePayload.Set("id", messageID))
			{
				return false;
			}

			if (!messagePayload.Set("event", messageType))
			{
				return false;
			}

			if (!messagePayload.Set("data", payload))
			{
				return false;
			}

			std::string encodedPayload = messagePayload.ToString();
			if (!socket->send(encodedPayload).success)
			{
				return false;
			}

			// clang-format off
			KZ_LOG_DEBUG(LogChannel::Global, "Sent WebSocket message. (id=%u, type=%s)\n"
				"------------------------------------\n"
				"%s\n"
				"------------------------------------\n",
				messageID, messageType, encodedPayload.c_str());
			// clang-format on

			return true;
		}
	} ws;

	/**
	 * Information about the current player we received from the API when the player connected.
	 */
	struct
	{
		bool isBanned;
	} playerInfo;

public:
	static void Init();
	static void Cleanup();

	/**
	 * Applies a reloaded server configuration by restarting the WebSocket connection.
	 *
	 * Must be called on the main thread. Blocks until the WebSocket thread has been joined.
	 */
	static void ReloadConfig();

	inline static bool IsAvailable()
	{
		return state.load() == State::HandshakeCompleted;
	}

	inline static bool MayBecomeAvailable()
	{
		return state.load() != State::Disconnected;
	}

	template<typename F>
	inline static auto WithCurrentMap(F &&f)
	{
		std::lock_guard _guard(currentMap.mutex);
		const std::optional<KZ::api::Map> &mapInfo = currentMap.info;
		return f(mapInfo);
	}

	/**
	 * Like WithCurrentMap() but also exposes whether the current map has been confirmed yet.
	 * WithCurrentMap() alone can't distinguish "confirmed not-global" from "not yet known" because both look like an empty optional.
	 * Use this when that distinction matters (e.g. deciding whether to keep waiting instead of assuming non-global).
	 */
	template<typename F>
	inline static auto WithCurrentMapState(F &&f)
	{
		std::lock_guard _guard(currentMap.mutex);
		const std::optional<KZ::api::Map> &mapInfo = currentMap.info;
		return f(mapInfo, currentMap.confirmed);
	}

	/**
	 * Returns true only when the API has confirmed the current map is NOT global.
	 * Returns false if the map IS global or if the API response is still pending.
	 * Also returns true when the service is permanently disconnected because a global confirmation will never arrive in that case.
	 */
	inline static bool IsCurrentMapConfirmedNotGlobal()
	{
		if (state.load() == State::Disconnected)
		{
			return true;
		}
		std::lock_guard _guard(currentMap.mutex);
		return currentMap.confirmed && !currentMap.info.has_value();
	}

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

	template<typename F>
	inline static auto WithGlobalModes(F &&f)
	{
		std::lock_guard _guard(globalModes.mutex);
		const GlobalModeChecksums &checksums = globalModes.checksums;
		return f(checksums);
	}

	template<typename F>
	inline static auto WithGlobalStyles(F &&f)
	{
		std::lock_guard _guard(globalStyles.mutex);
		const std::vector<GlobalStyleChecksum> &checksums = globalStyles.checksums;
		return f(checksums);
	}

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

	static void UpdateRecordCache();
	// Fetches this player's global records on the current map into their PB cache.
	void UpdatePlayerRecordCache();

	struct RecordData
	{
		u16 filterID;
		f64 time;
		u32 teleports;
		std::string modeMD5;
		std::vector<RunSubmission::StyleInfo> styles;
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
		 * We are not currently connected to the API but we queued up the record to be submitted later (if possible).
		 */
		Queued,

		/**
		 * The record was submitted.
		 */
		Submitted,
	};

	template<typename CB>
	SubmitRecordResult SubmitRecord(const RecordData &data, CB &&callback)
	{
		if (!this->player->IsAuthenticated() || !this->player->CheckPrime())
		{
			return SubmitRecordResult::PlayerNotAuthenticated;
		}

		// clang-format off
		bool currentMapIsGlobal = KZGlobalService::WithCurrentMap([](const std::optional<KZ::api::Map> &mapInfo) {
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
		for (const RunSubmission::StyleInfo &style : data.styles)
		{
			message.styles.push_back({std::string(KZ::api::GetStyleApiName(style.name)), style.md5});
		}
		message.teleports = data.teleports;
		message.time = data.time;
		message.metadata = data.metadata;

		// clang-format off
		auto sendMessage = [message = std::move(message), callback = std::move(callback)]() mutable {
			KZGlobalService::WS::SendMessage(message, std::move(callback));
		};
		// clang-format on

		switch (KZGlobalService::state.load())
		{
			case KZGlobalService::State::HandshakeCompleted:
				sendMessage();
				return SubmitRecordResult::Submitted;

			case KZGlobalService::State::Disconnected:
				return SubmitRecordResult::NotConnected;

			default:
				KZGlobalService::QueueCallback(std::move(sendMessage));
				return SubmitRecordResult::Queued;
		}
	}

	static void SubmitBan(u64 steamID, std::string reason, std::string details);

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
		if (!KZGlobalService::IsAvailable())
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

		return KZGlobalService::WS::SendMessage(message, std::move(callback));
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
		if (!KZGlobalService::IsAvailable())
		{
			return false;
		}

		KZ::api::messages::WantCourseTop message;
		message.map = params.map;
		message.course = params.course;
		message.mode = params.mode;
		message.limit = params.limit;
		message.offset = params.offset;

		return KZGlobalService::WS::SendMessage(std::move(message), std::move(callback));
	}

	// Fetches any map's details.
	// The callback receives a std::optional<KZ::api::Map>.
	template<typename CB>
	static bool QueryMapInfo(std::string_view map, CB &&callback)
	{
		if (!KZGlobalService::IsAvailable())
		{
			return false;
		}

		KZ::api::messages::WantMapInfo message;
		message.map = map;

		return KZGlobalService::WS::SendMessage(std::move(message), std::move(callback));
	}

	template<typename CB>
	static bool QueryWorldRecords(std::string_view map, std::string_view course, KZ::api::Mode mode, CB &&callback)
	{
		if (!KZGlobalService::IsAvailable())
		{
			return false;
		}

		KZ::api::messages::WantWorldRecords message;
		message.map = map;
		message.course = course;
		message.mode = mode;

		return KZGlobalService::WS::SendMessage(std::move(message), std::move(callback));
	}

	void PrintAnnouncements();

	static void OnActivateServer();
	static void OnServerGamePostSimulate();

	static void EnforceConVars();
	static void RestoreConVars();

	// Frees the heap-allocated ConVar references.
	// Plugin unload only.
	static void CleanupConVars();

	void OnPlayerAuthorized();
	void OnClientDisconnect();

	/**
	 * Whether the player is globally banned.
	 */
	bool IsBanned() const
	{
		return this->playerInfo.isBanned;
	}

private:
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

private:
	static void SendMapChange();
	static void OnMapInfo(const std::optional<KZ::api::Map> &mapInfo, std::string sentMapName);
	static void OnPlayerJoinAck(const KZ::api::messages::PlayerJoinAck &ack, u64 steamID);
	static void OnWorldRecordsForCache(const KZ::api::messages::WorldRecordsForCache &records);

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
	static void QueueReplayUpload(const UUID_t &recordID, const std::string &uploadKey, std::vector<char> &&replayData)
	{
		replayManager.QueueUpload({recordID, uploadKey, std::move(replayData)});
	}

	/**
	 * Reads `apiUrl` from the server config and validates it. The result always ends with a `/`.
	 */
	static bool GetApiHttpUrl(std::string &url);

	/**
	 * Called when the player has been re-confirmed to have prime status.
	 */
	void OnPrimeStatusConfirmed();
};

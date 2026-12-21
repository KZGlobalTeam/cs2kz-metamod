#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "api.h"

namespace KZ::api::messages
{
	namespace handshake
	{
		struct Hello
		{
			struct PlayerInfo
			{
				u64 id;
				std::string_view name;

				bool ToJson(Json &json) const;
			};

			inline static constexpr const char *tag = "hello";

			std::string_view checksum;
			std::string_view currentMapName;
			std::unordered_map<u64, PlayerInfo> players;
			u8 maxPlayers;

			Hello(std::string_view checksum, std::string_view currentMapName, u8 maxPlayers)
				: checksum(checksum), currentMapName(currentMapName), maxPlayers(maxPlayers)
			{
			}

			void AddPlayer(u64 id, std::string_view name)
			{
				this->players[id] = {id, name};
			}

			bool ToJson(Json &json) const;
		};

		struct HelloAck
		{
			struct ModeInfo
			{
				KZ::api::Mode mode;
				std::string linuxChecksum {};
				std::string windowsChecksum {};

				bool FromJson(const Json &json);
			};

			struct StyleInfo
			{
				std::string style {};
				std::string linuxChecksum {};
				std::string windowsChecksum {};

				bool FromJson(const Json &json);
			};

			struct Announcement
			{
				u64 id;
				std::string title;
				std::string body;
				u64 startsAt;
				u64 expiresAt;

				bool FromJson(const Json &json);
			};

			inline static constexpr const char *tag = "hello_ack";

			std::optional<KZ::api::Map> mapInfo {};
			std::vector<ModeInfo> modes {};
			std::vector<StyleInfo> styles {};
			std::vector<Announcement> announcements {};

			bool FromJson(const Json &json);
		};

	}; // namespace handshake

	struct Error
	{
		inline static constexpr const char *tag = "error";

		std::string message;

		bool FromJson(const Json &json);
	};

	struct MapChange
	{
		inline static constexpr const char *tag = "map_change";

		std::string_view name;

		inline static const char *Name()
		{
			return "map-change";
		}

		bool ToJson(Json &json) const;
	};

	struct MapInfo
	{
		inline static constexpr const char *tag = "map_info";

		std::optional<KZ::api::Map> map;

		bool FromJson(const Json &json);
	};

	struct WantMapInfo
	{
		inline static constexpr const char *tag = "want_map_info";

		std::string_view map;

		inline static const char *Name()
		{
			return "want-map-info";
		}

		bool ToJson(Json &json) const;
	};

	struct PlayerJoin
	{
		inline static constexpr const char *tag = "player_join";

		std::string_view id;
		std::string_view name;
		std::string_view ipAddress;
		bool hasPrime;

		inline static const char *Name()
		{
			return "player-join";
		}

		bool ToJson(Json &json) const;
	};

	struct PlayerPrimeConfirmed
	{
		inline static constexpr const char *tag = "player_prime_confirmed";

		u64 id;

		inline static const char *Name()
		{
			return "player-prime-confirmed";
		}

		bool ToJson(Json &json) const;
	};

	struct PlayerJoinAck
	{
		inline static constexpr const char *tag = "player_join_ack";

		Json preferences;
		bool isBanned;
		bool hasPrime;

		bool FromJson(const Json &json);
	};

	struct PlayerLeave
	{
		inline static constexpr const char *tag = "player_leave";

		std::string_view id;
		std::string_view name;
		std::optional<Json> preferences;

		inline static const char *Name()
		{
			return "player-leave";
		}

		bool ToJson(Json &json) const;
	};

	struct WantWorldRecordsForCache
	{
		inline static constexpr const char *tag = "want_world_records_for_cache";

		u16 mapID;

		inline static const char *Name()
		{
			return "want-world-records-for-cache";
		}

		bool ToJson(Json &json) const;
	};

	struct WorldRecordsForCache
	{
		inline static constexpr const char *tag = "world_records_for_cache";

		std::vector<KZ::api::Record> records {};

		bool FromJson(const Json &json);
	};

	struct NewRecord
	{
		struct StyleInfo
		{
			std::string name;
			std::string checksum;

			bool ToJson(Json &json) const;
		};

		inline static constexpr const char *tag = "new_record";

		u64 playerID;
		u16 filterID;
		std::string modeChecksum;
		u32 teleports;
		f64 time;
		std::vector<StyleInfo> styles;
		std::string metadata;

		inline static const char *Name()
		{
			return "new-record";
		}

		bool ToJson(Json &json) const;
	};

	struct NewRecordAck
	{
		struct RecordData
		{
			u32 rank {};
			f64 points = -1;
			u64 leaderboardSize {};
		};

		inline static constexpr const char *tag = "new_record_ack";

		std::string recordId {};
		// Single-use bearer token for `POST /records/{record_id}/replay`.
		// Expires shortly after the ack is sent.
		std::string replayUploadKey {};
		RecordData overallData {};
		RecordData proData {};

		bool FromJson(const Json &json);
	};

	struct MapDetails
	{
		u16 id;
		std::string name;

		bool FromJson(const Json &json);
	};

	struct CourseDetails
	{
		u16 id;
		std::string name;
		KZ::api::Map::Course::Filter::Tier nubTier;
		KZ::api::Map::Course::Filter::Tier proTier;

		bool FromJson(const Json &json);
	};

	struct WantPersonalBest
	{
		inline static constexpr const char *tag = "want_personal_best";

		std::string_view player;
		std::string_view map;
		std::string_view course;
		Mode mode;
		std::vector<std::string_view> styles;

		inline static const char *Name()
		{
			return "want-personal-best";
		}

		bool ToJson(Json &json) const;
	};

	struct PersonalBest
	{
		inline static constexpr const char *tag = "persona_best";

		std::optional<Player> player;
		std::optional<MapDetails> map;
		std::optional<CourseDetails> course;
		std::optional<KZ::api::Record> overall;
		std::optional<KZ::api::Record> pro;

		bool FromJson(const Json &json);
	};

	struct WantCourseTop
	{
		inline static constexpr const char *tag = "want_course_top";

		std::string_view map;
		std::string_view course;
		KZ::api::Mode mode;
		u32 limit;
		u32 offset;

		inline static const char *Name()
		{
			return "want-course-top";
		}

		bool ToJson(Json &json) const;
	};

	struct CourseTop
	{
		inline static constexpr const char *tag = "course_top";

		std::optional<MapDetails> map;
		std::optional<CourseDetails> course;
		std::vector<KZ::api::Record> overall;
		std::vector<KZ::api::Record> pro;

		bool FromJson(const Json &json);
	};

	struct WantWorldRecords
	{
		inline static constexpr const char *tag = "want_world_records";

		std::string_view map;
		std::string_view course;
		Mode mode;

		inline static const char *Name()
		{
			return "want-world-records";
		}

		bool ToJson(Json &json) const;
	};

	struct WorldRecords
	{
		inline static constexpr const char *tag = "world_records";

		std::optional<MapDetails> map;
		std::optional<CourseDetails> course;
		std::optional<KZ::api::Record> overall;
		std::optional<KZ::api::Record> pro;

		bool FromJson(const Json &json);
	};

	struct WantPlayerRecords
	{
		inline static constexpr const char *tag = "want_player_records";

		u16 mapID;
		u64 playerID;

		inline static const char *Name()
		{
			return "want-player-records";
		}

		bool ToJson(Json &json) const;
	};

	struct PlayerRecords
	{
		inline static constexpr const char *tag = "player_records";

		std::vector<Record> records {};

		bool FromJson(const Json &json);
	};
}; // namespace KZ::api::messages

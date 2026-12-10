#include "stdafx.h"
#include "ra_internal.h"

#ifdef RPCS3_RA_ENABLED

#include <charconv>

namespace rpcs3::ra
{
	// These helpers search the text instead of parsing it, so \uXXXX escapes stay undecoded.

	static std::string json_next_object(const std::string& json, size_t& pos)
	{
		while (pos < json.size() && json[pos] != '{')
			++pos;
		if (pos >= json.size())
			return {};

		int depth = 0;
		bool in_string = false, escaped = false;
		const size_t start = pos;
		for (; pos < json.size(); ++pos)
		{
			const char c = json[pos];
			if (escaped)
			{
				escaped = false;
			}
			else if (in_string && c == '\\')
			{
				escaped = true;
			}
			else if (c == '"')
			{
				in_string = !in_string;
			}
			else if (!in_string && c == '{')
			{
				++depth;
			}
			else if (!in_string && c == '}' && --depth == 0)
			{
				++pos;
				return json.substr(start, pos - start);
			}
		}
		return {};
	}

	static size_t json_find_value(const std::string& obj, const std::string& key)
	{
		const std::string search = "\"" + key + "\":";
		size_t pos = obj.find(search);
		if (pos == std::string::npos)
			return std::string::npos;

		pos += search.size();
		while (pos < obj.size() && obj[pos] == ' ')
			++pos;
		return pos;
	}

	static std::string json_str(const std::string& obj, const std::string& key)
	{
		size_t pos = json_find_value(obj, key);
		if (pos == std::string::npos || pos >= obj.size() || obj[pos] != '"')
			return {};

		std::string result;
		bool escaped = false;
		for (++pos; pos < obj.size(); ++pos)
		{
			const char c = obj[pos];
			if (escaped)
			{
				escaped = false;
				result += c;
			}
			else if (c == '\\')
			{
				escaped = true;
			}
			else if (c == '"')
			{
				break;
			}
			else
			{
				result += c;
			}
		}
		return result;
	}

	// Numbers can arrive quoted.
	static int json_int(const std::string& obj, const std::string& key)
	{
		size_t pos = json_find_value(obj, key);
		if (pos == std::string::npos || pos >= obj.size() || obj.compare(pos, 4, "null") == 0)
			return 0;

		if (obj[pos] == '"')
			++pos;

		int value = 0;
		const auto [end, ec] = std::from_chars(obj.data() + pos, obj.data() + obj.size(), value);
		return ec == std::errc{} ? value : 0;
	}

	static bool json_non_null(const std::string& obj, const std::string& key)
	{
		const size_t pos = json_find_value(obj, key);
		return pos != std::string::npos && pos < obj.size() && obj.compare(pos, 4, "null") != 0;
	}

	static void ra_api_get(const std::string& url, const std::string& token,
		std::function<void(std::string, bool)> callback)
	{
		if (!s_client_alive)
		{
			callback({}, false);
			return;
		}

		begin_background_job();
		std::thread([url, token, callback = std::move(callback)]()
		{
			const background_job_scope job;
			http_result http = http_perform(url, {}, token, web_api_timeout_seconds);
			callback(std::move(http.body), http.code == CURLE_OK && http.status == 200);
		}).detach();
	}

	ra_game_item get_current_game_item()
	{
		std::lock_guard lock(s_mutex);
		ra_game_item item{};
		item.is_current_game = true;
		if (!s_client)
			return item;

		const rc_client_game_t* game = rc_client_get_game_info(s_client);
		if (game)
		{
			item.id = game->id;
			item.title = game->title ? game->title : "";
		}

		rc_client_user_game_summary_t summary{};
		rc_client_get_user_game_summary(s_client, &summary);
		item.num_achievements = summary.num_promoted_achievements;
		item.num_unlocked = summary.num_unlocked_achievements;
		return item;
	}

	static bool get_web_api_credentials(std::string& username, std::string& token)
	{
		std::lock_guard lock(s_mutex);
		if (!s_client)
			return false;

		const rc_client_user_t* user = rc_client_get_user_info(s_client);
		if (!user)
			return false;

		username = user->username ? user->username : "";
		token = user->token ? user->token : "";
		return true;
	}

	static std::vector<ra_game_item> parse_recently_played(const std::string& body)
	{
		std::vector<ra_game_item> games;
		size_t pos = 0;
		while (pos < body.size())
		{
			const std::string obj = json_next_object(body, pos);
			if (obj.empty())
				break;

			const int id = json_int(obj, "GameID");
			if (id <= 0)
				continue;

			ra_game_item game{};
			game.id = static_cast<u32>(id);
			game.title = json_str(obj, "Title");
			game.num_achievements = static_cast<u32>(json_int(obj, "NumAchievements"));
			game.num_unlocked = static_cast<u32>(json_int(obj, "NumAchievementsWon"));
			game.is_current_game = false;
			games.push_back(std::move(game));
		}
		return games;
	}

	static std::vector<ra_achievement_item> parse_game_achievements(const std::string& body)
	{
		const std::string ach_key = "\"Achievements\":";
		size_t map_pos = body.find(ach_key);
		if (map_pos == std::string::npos)
			return {};

		map_pos += ach_key.size();
		while (map_pos < body.size() && body[map_pos] != '{')
			++map_pos;

		std::vector<ra_achievement_item> result;
		size_t pos = map_pos + 1;
		while (pos < body.size() && body[pos] != '}')
		{
			const std::string obj = json_next_object(body, pos);
			if (obj.empty())
				break;

			const int id = json_int(obj, "ID");
			if (id <= 0)
				continue;

			ra_achievement_item item{};
			item.id = static_cast<u32>(id);
			item.title = json_str(obj, "Title");
			item.description = json_str(obj, "Description");
			item.badge_name = json_str(obj, "BadgeName");
			item.points = static_cast<u32>(json_int(obj, "Points"));
			item.measured_percent = 0.f;

			const bool earned = json_non_null(obj, "DateEarned");
			const bool earned_hc = json_non_null(obj, "DateEarnedHardcore");
			item.state = earned ? RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED : RC_CLIENT_ACHIEVEMENT_STATE_ACTIVE;
			item.unlocked = earned ? (earned_hc ? 2 : 1) : 0;
			item.bucket = earned ? RC_CLIENT_ACHIEVEMENT_BUCKET_UNLOCKED : RC_CLIENT_ACHIEVEMENT_BUCKET_LOCKED;
			// The endpoint only returns date strings, so unlock_time stays unset.
			result.push_back(std::move(item));
		}
		return result;
	}

	void fetch_recently_played_games(std::function<void(std::vector<ra_game_item>, bool)> callback)
	{
		std::string username, token;
		if (!get_web_api_credentials(username, token))
		{
			callback({}, false);
			return;
		}

		const std::string url = fmt::format(
			"https://retroachievements.org/API/API_GetUserRecentlyPlayedGames.php?u=%s&c=25", username);

		ra_api_get(url, token, [callback = std::move(callback)](std::string body, bool ok)
		{
			if (!ok)
			{
				callback({}, false);
				return;
			}
			callback(parse_recently_played(body), true);
		});
	}

	void fetch_game_achievements_for_id(u32 game_id,
		std::function<void(std::vector<ra_achievement_item>, std::string, bool)> callback)
	{
		std::string username, token;
		if (!get_web_api_credentials(username, token))
		{
			callback({}, {}, false);
			return;
		}

		const std::string url = fmt::format(
			"https://retroachievements.org/API/API_GetGameInfoAndUserProgress.php?g=%u&u=%s",
			game_id, username);

		ra_api_get(url, token, [callback = std::move(callback)](std::string body, bool ok)
		{
			if (!ok)
			{
				callback({}, {}, false);
				return;
			}
			callback(parse_game_achievements(body), json_str(body, "Title"), true);
		});
	}
} // namespace rpcs3::ra

#endif

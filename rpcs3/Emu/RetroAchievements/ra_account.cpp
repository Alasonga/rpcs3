#include "stdafx.h"
#include "ra_internal.h"

#ifdef RPCS3_RA_ENABLED

namespace rpcs3::ra
{
	bool has_user_locked()
	{
		return (s_client && rc_client_get_user_info(s_client)) || !g_cfg_ra.token.get().empty();
	}

	bool is_logged_in_or_pending()
	{
		std::lock_guard lock(s_mutex);
		return has_user_locked();
	}

	bool is_logged_in()
	{
		std::lock_guard lock(s_mutex);
		return s_client != nullptr && rc_client_get_user_info(s_client) != nullptr;
	}

	bool is_integration_loaded()
	{
		return s_integration_loaded.load();
	}

	void set_hardcore(bool enabled)
	{
		std::lock_guard lock(s_mutex);
		if (s_client)
			rc_client_set_hardcore_enabled(s_client, enabled ? 1 : 0);
	}

	void set_unofficial(bool enabled)
	{
		std::lock_guard lock(s_mutex);
		if (s_client)
			rc_client_set_unpromoted_enabled(s_client, enabled ? 1 : 0);
	}

	void set_encore(bool enabled)
	{
		std::lock_guard lock(s_mutex);
		if (s_client)
			rc_client_set_encore_mode_enabled(s_client, enabled ? 1 : 0);
	}

	void set_spectator(bool enabled)
	{
		std::lock_guard lock(s_mutex);
		if (s_client)
			rc_client_set_spectator_mode_enabled(s_client, enabled ? 1 : 0);
	}

	std::string get_game_icon_url()
	{
		std::lock_guard lock(s_mutex);
		if (s_game_badge_url.empty() && s_client && s_game_loaded)
		{
			const rc_client_game_t* game = rc_client_get_game_info(s_client);
			if (game && game->id != 0 && game->badge_url && game->badge_url[0])
			{
				s_game_badge_url = game->badge_url;
			}
		}
		return s_game_badge_url;
	}

	std::string get_discord_state()
	{
		if (!g_cfg_ra.discord.get() || !s_game_loaded.load())
			return {};
		std::lock_guard lock(s_mutex);
		if (!s_client || !rc_client_has_rich_presence(s_client))
			return {};
		char buf[256] = {};
		rc_client_get_rich_presence_message(s_client, buf, sizeof(buf));
		return buf;
	}

	std::string get_token()
	{
		std::lock_guard lock(s_mutex);
		if (!s_client)
			return {};
		const rc_client_user_t* user = rc_client_get_user_info(s_client);
		return user && user->token ? user->token : std::string{};
	}

	u32 get_user_score()
	{
		std::lock_guard lock(s_mutex);
		if (!s_client)
			return 0;
		const rc_client_user_t* user = rc_client_get_user_info(s_client);
		return user ? user->score : 0;
	}

	static void log_login_result(int result, const char* error_message, rc_client_t* client)
	{
		if (result == RC_OK)
		{
			const rc_client_user_t* user = rc_client_get_user_info(client);
			ra_log.success("Logged in as %s", user ? user->display_name : "Unknown");
		}
		else
		{
			ra_log.error("Login failed: %s", error_message ? error_message : "Unknown error");
		}
	}

	void login(const std::string& username, const std::string& password,
		std::function<void(bool)> callback)
	{
		std::lock_guard lock(s_mutex);
		if (!s_client)
		{
			if (callback)
				callback(false);
			return;
		}

		// The callback deletes the pointer when rcheevos hands it back.
		auto* cb_ptr = callback ? new std::function<void(bool)>(std::move(callback)) : nullptr;
		rc_client_begin_login_with_password(s_client, username.c_str(), password.c_str(), [](int result, const char* error_message, rc_client_t* client, void* userdata)
		{
			log_login_result(result, error_message, client);
			if (auto* cb = static_cast<std::function<void(bool)>*>(userdata))
			{
				(*cb)(result == RC_OK);
				delete cb;
			}
		},
		cb_ptr);
	}

	void login_with_token(const std::string& username, const std::string& token)
	{
		std::lock_guard lock(s_mutex);
		if (!s_client)
			return;

		rc_client_begin_login_with_token(s_client, username.c_str(), token.c_str(), [](int result, const char* error_message, rc_client_t* client, void* /*userdata*/)
		{
			log_login_result(result, error_message, client);
		},
		nullptr);
	}

	void logout()
	{
		std::lock_guard lock(s_mutex);
		if (s_client)
		{
			rc_client_logout(s_client);
			ra_log.notice("Logged out from RetroAchievements");
		}
	}

	bool is_hardcore_enforced()
	{
		return g_cfg_ra.hardcore.get() && is_logged_in_or_pending();
	}

	bool check_can_pause()
	{
		if (!s_client || !is_hardcore_enforced())
			return true;

		u32 frames_remaining = 0;
		if (rc_client_can_pause(s_client, &frames_remaining))
			return true;

		rsx::overlays::queue_message(fmt::format("Pause throttled: %u frames remaining", frames_remaining), pause_blocked_popup_us);
		return false;
	}

	bool consume_pending_hardcore_restart()
	{
		return s_pending_hardcore_restart.exchange(false);
	}
} // namespace rpcs3::ra

#endif

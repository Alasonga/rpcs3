
#pragma once

#ifdef RPCS3_RA_ENABLED

#include "util/types.hpp"
#include "rc_client.h"
#include <ctime>
#include <functional>
#include <string>
#include <vector>

namespace rpcs3::ra
{
	struct ra_achievement_item
	{
		u32 id;
		std::string title;
		std::string description;
		std::string badge_name;
		std::string measured_progress;
		float measured_percent;
		u32 points;
		float rarity;
		float rarity_hardcore;
		time_t unlock_time;
		uint8_t state;  // RC_CLIENT_ACHIEVEMENT_STATE_*
		uint8_t bucket; // RC_CLIENT_ACHIEVEMENT_BUCKET_*
		uint8_t unlocked;
	};

	struct ra_game_item
	{
		u32 id;
		std::string title;
		u32 num_achievements;
		u32 num_unlocked;
		bool is_current_game;
	};

	std::vector<ra_achievement_item> get_achievement_list();
	ra_game_item get_current_game_item();

	// The callback runs on a background thread.
	void fetch_recently_played_games(std::function<void(std::vector<ra_game_item>, bool /*success*/)> callback);
	void fetch_game_achievements_for_id(u32 game_id,
		std::function<void(std::vector<ra_achievement_item>, std::string /*title*/, bool /*success*/)> callback);

	void initialize();
	// This blocks for up to 5 seconds while background requests finish.
	void shutdown();

	void on_game_start();
	void on_game_stop();
	void on_frame_end();

	bool is_logged_in();
	bool is_logged_in_or_pending();
	bool is_integration_loaded();
	std::string get_token();
	u32 get_user_score();

	void login(const std::string& username, const std::string& password,
		std::function<void(bool)> callback = nullptr);
	void logout();

	// This doesn't write the config.
	void set_hardcore(bool enabled);
	void set_unofficial(bool enabled);
	void set_encore(bool enabled);
	void set_spectator(bool enabled);
	bool is_hardcore_enforced();
	bool check_can_pause();
	bool consume_pending_hardcore_restart();

	void on_savestate_load(const std::string& savestate_path);
	void save_progress(const std::string& savestate_path);

	std::string get_badge_cache_dir();
	std::string get_game_icon_url();
	std::string get_discord_state();

#ifdef RC_CLIENT_SUPPORTS_RAINTEGRATION
	struct RAIntegrationMenuItem
	{
		u32 id;
		std::string label;
		bool checked;
		bool enabled;
	};
	std::vector<RAIntegrationMenuItem> get_menu_items();
	void load_integration(void* hwnd);
	void set_main_window(void* hwnd);
	// This blocks while the DLL dialog is open, so it needs a background thread.
	void activate_menu_item(u32 id);
	// The setting can differ while the DLL is toggling hardcore.
	bool query_client_hardcore_state();
#endif

	void cancel_hardcore_enable();
	// Always false without the RAIntegration DLL.
	bool has_modifications();

} // namespace rpcs3::ra

#endif

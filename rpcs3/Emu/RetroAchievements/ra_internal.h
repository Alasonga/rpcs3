
#pragma once

#ifdef RPCS3_RA_ENABLED

#include "Emu/RetroAchievements.h"
#include "Emu/System.h"
#include "Emu/Memory/vm.h"
#include "Emu/RSX/Overlays/overlay_message.h"
#include "Emu/RSX/Overlays/overlay_ra_indicators.h"
#include "Emu/ra_config.h"
#include "Utilities/File.h"
#include "util/logs.hpp"
#include "rc_client.h"
#include "rc_consoles.h"
#include "rpcs3_version.h"

#include <chrono>
#include <curl/curl.h>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef RC_CLIENT_SUPPORTS_RAINTEGRATION
#include "rc_client_raintegration.h"
#include <shlwapi.h>
#endif

LOG_CHANNEL(ra_log, "RA");

namespace rpcs3::ra
{
	extern rc_client_t* s_client;
	extern std::mutex s_mutex;
	extern atomic_t<bool> s_game_loaded;
	extern atomic_t<u32> s_banks_game_id; // UINT32_MAX means the banks are not installed yet
	extern atomic_t<bool> s_integration_loaded;
	extern atomic_t<bool> s_pending_hardcore_restart;
	extern atomic_t<bool> s_dll_dialog_active;
	extern atomic_t<bool> s_client_alive;
	extern atomic_t<u32> s_background_jobs;
	extern std::string s_game_badge_url;
	extern std::string s_game_badge_path;
	extern std::string s_game_title;
	extern std::string s_user_agent;
	extern std::vector<u8> s_pending_deserialize_data;
	extern bool s_is_savestate_boot;
	extern atomic_t<bool> s_savestate_restoring;
#ifdef RC_CLIENT_SUPPORTS_RAINTEGRATION
	extern HWND s_main_hwnd;
#endif

	inline constexpr u64 achievement_popup_us = 8'000'000;
	inline constexpr u64 mastery_popup_us = 10'000'000;
	inline constexpr u64 leaderboard_popup_us = 5'000'000;
	inline constexpr u64 scoreboard_popup_us = 8'000'000;
	inline constexpr u64 connection_lost_popup_us = 5'000'000;
	inline constexpr u64 connection_restored_popup_us = 3'000'000;
	inline constexpr u64 game_placard_popup_us = 8'000'000;
	inline constexpr u64 pause_blocked_popup_us = 2'000'000;
	inline constexpr u64 hardcore_changed_popup_us = 3'000'000;

	// shutdown() waits for every job started this way.
	inline void begin_background_job()
	{
		s_background_jobs++;
	}

	struct background_job_scope
	{
		~background_job_scope()
		{
			s_background_jobs--;
		}
	};

	u32 read_memory(u32 address, u8* buffer, u32 num_bytes, rc_client_t* client);
#ifdef RC_CLIENT_SUPPORTS_RAINTEGRATION
	void install_memory_banks();
#endif

	inline constexpr long rcheevos_request_timeout_seconds = 30;
	inline constexpr long web_api_timeout_seconds = 15;
	inline constexpr long badge_download_timeout_seconds = 15;

	struct http_result
	{
		CURLcode code = CURLE_FAILED_INIT;
		long status = 0;
		std::string body;
	};

	http_result http_perform(const std::string& url, const std::string& post_data, const std::string& bearer_token, long timeout_seconds);
	void server_call(const rc_api_request_t* request, rc_client_server_callback_t callback, void* callback_data, rc_client_t* client);

	void event_handler(const rc_client_event_t* event, rc_client_t* client);
	void show_game_placard(const rc_client_game_t* game, rc_client_t* client);

	// A saved token counts as a user, since token login is async.
	bool has_user_locked();
	void login_with_token(const std::string& username, const std::string& token);
}

#endif

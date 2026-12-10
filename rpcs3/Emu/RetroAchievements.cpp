#include "stdafx.h"
#include "RetroAchievements/ra_internal.h"

#ifdef RPCS3_RA_ENABLED

namespace rpcs3::ra
{
	// Everything here except the atomics needs s_mutex.
	rc_client_t* s_client = nullptr;
	std::mutex s_mutex;
	atomic_t<bool> s_game_loaded = false;
	atomic_t<u32> s_banks_game_id{UINT32_MAX};
	atomic_t<bool> s_integration_loaded = false;
	atomic_t<bool> s_pending_hardcore_restart = false;
	atomic_t<bool> s_dll_dialog_active = false;
	// Tasks queued on the main thread check this before touching the client.
	atomic_t<bool> s_client_alive = false;
	atomic_t<u32> s_background_jobs = 0;
	std::string s_game_badge_url;
	std::string s_game_badge_path;
	std::string s_game_title;
	std::string s_user_agent;
	std::vector<u8> s_pending_deserialize_data;
	bool s_is_savestate_boot = false;
	atomic_t<bool> s_savestate_restoring = false; // Stays set until the game load callback runs.
#ifdef RC_CLIENT_SUPPORTS_RAINTEGRATION
	HWND s_main_hwnd = nullptr;
#endif

	static constexpr u32 shutdown_wait_seconds = 5;
	static constexpr u64 max_progress_sidecar_bytes = 1024 * 1024;

	std::string get_badge_cache_dir()
	{
		return fs::get_executable_dir() + "RACache/Badge/";
	}

	static void log_message(const char* message, const rc_client_t* /*client*/)
	{
		ra_log.notice("%s", message);
	}

	void initialize()
	{
		g_cfg_ra.load();

		{
			std::lock_guard lock(s_mutex);
			if (s_client)
				return;

			s_client = rc_client_create(read_memory, server_call);
			if (!s_client)
			{
				ra_log.error("Failed to create rc_client");
				return;
			}

			{
				char rc_ua_clause[128];
				rc_client_get_user_agent_clause(s_client, rc_ua_clause, sizeof(rc_ua_clause));
				s_user_agent = fmt::format("RPCS3/%s %s", rpcs3::get_version_and_branch(), rc_ua_clause);
			}

			rc_client_enable_logging(s_client, RC_CLIENT_LOG_LEVEL_VERBOSE, log_message);
			rc_client_set_event_handler(s_client, event_handler);
			rc_client_set_hardcore_enabled(s_client, g_cfg_ra.hardcore ? 1 : 0);
			rc_client_set_unpromoted_enabled(s_client, g_cfg_ra.unofficial ? 1 : 0);
			rc_client_set_encore_mode_enabled(s_client, g_cfg_ra.encore ? 1 : 0);
			rc_client_set_spectator_mode_enabled(s_client, g_cfg_ra.spectator ? 1 : 0);
			s_client_alive = true;
			ra_log.notice("RetroAchievements initialized");
		}
	}

	void shutdown()
	{
		s_client_alive = false;

		// The background jobs take s_mutex, so the wait has to happen without it.
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(shutdown_wait_seconds);
		while (s_background_jobs.load() != 0 && std::chrono::steady_clock::now() < deadline)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}

		if (s_background_jobs.load() != 0)
		{
			ra_log.warning("RetroAchievements shutdown: %u background requests still running, client not destroyed", s_background_jobs.load());
			return;
		}

		std::lock_guard lock(s_mutex);
		if (s_client)
		{
			rc_client_destroy(s_client);
			s_client = nullptr;
		}
		s_game_loaded = false;
	}

	static void restore_savestate_progress(rc_client_t* client)
	{
		std::lock_guard lock(s_mutex);
		if (!s_pending_deserialize_data.empty())
		{
			if (rc_client_deserialize_progress_sized(client, s_pending_deserialize_data.data(), s_pending_deserialize_data.size()) != RC_OK)
			{
				ra_log.warning("Failed to deserialize RA progress from savestate, resetting");
				rc_client_reset(client);
			}
			else
			{
				ra_log.notice("RA progress restored from savestate");
			}
			s_pending_deserialize_data.clear();
		}
		else if (s_is_savestate_boot)
		{
			rc_client_reset(client);
		}
	}

	// rcheevos may call this before begin_identify returns, so the caller can't hold s_mutex.
	static void on_game_load_finished(int result, const char* error_message, rc_client_t* client, void* /*userdata*/)
	{
		s_savestate_restoring = false;
		if (result == RC_OK)
		{
			const rc_client_game_t* game = rc_client_get_game_info(client);
			ra_log.success("Game loaded: %s", game ? game->title : "Unknown");
			{
				std::lock_guard lock(s_mutex);
				s_game_badge_url = (game && game->badge_url) ? game->badge_url : "";
			}
			restore_savestate_progress(client);
			show_game_placard(game, client);
		}
		else
		{
			ra_log.warning("Game load failed: %s", error_message ? error_message : "Unknown error");
			std::lock_guard lock(s_mutex);
			s_pending_deserialize_data.clear();
		}

		s_game_loaded = true;
	}

	void on_game_start()
	{
		rc_client_t* client = nullptr;
		std::string disc_path;
		{
			std::lock_guard lock(s_mutex);
			if (!s_client || s_game_loaded)
				return;
			client = s_client;
			disc_path = Emu.GetLastBoot();
		}

		rc_client_begin_identify_and_load_game(client, RC_CONSOLE_PLAYSTATION_3,
			disc_path.c_str(), nullptr, 0,
			on_game_load_finished, nullptr);
	}

	void on_game_stop()
	{
		std::lock_guard lock(s_mutex);
		if (!s_client)
			return;

		rc_client_unload_game(s_client);
		s_game_loaded = false;
		s_banks_game_id = UINT32_MAX;
		s_game_badge_url = {};
		s_game_badge_path = {};
		s_game_title = {};
		s_is_savestate_boot = false;
		s_savestate_restoring = false;
		s_pending_deserialize_data.clear();
		rsx::overlays::ra_indicators_clear();
		ra_log.notice("RetroAchievements game session ended");
	}

#ifdef RC_CLIENT_SUPPORTS_RAINTEGRATION
	// The caller holds s_mutex.
	static void fetch_game_badge(const rc_client_game_t* game)
	{
		const std::string badge_name = (game->badge_name && *game->badge_name) ? game->badge_name : "";
		const std::string badge_url = (game->badge_url && *game->badge_url) ? game->badge_url : "";
		if (badge_name.empty())
			return;

		const std::string badge_path = get_badge_cache_dir() + "game_" + badge_name + ".png";
		if (fs::exists(badge_path))
		{
			s_game_badge_path = badge_path;
			return;
		}

		if (badge_url.empty())
			return;

		s_game_badge_url = badge_url;
		begin_background_job();
		std::thread([badge_path, badge_url]()
		{
			const background_job_scope job;
			const http_result http = http_perform(badge_url, {}, {}, badge_download_timeout_seconds);
			if (http.code != CURLE_OK || http.status != 200)
				return;

			fs::create_path(fs::get_parent_dir(badge_path));
			if (fs::file f(badge_path, fs::rewrite); f)
				f.write(http.body.data(), http.body.size());

			std::lock_guard lock(s_mutex);
			s_game_badge_path = badge_path;
		}).detach();
	}

	// The caller holds s_mutex.
	static void refresh_for_game_change(const rc_client_game_t* game, u32 game_id)
	{
		s_banks_game_id = game_id;
		install_memory_banks();

		if (game_id == 0 || !game)
			return;

		s_game_title = game->title ? game->title : "";
		fetch_game_badge(game);
	}
#endif

	void on_frame_end()
	{
		std::lock_guard lock(s_mutex);
		if (!s_client || s_dll_dialog_active)
			return;
#ifdef RC_CLIENT_SUPPORTS_RAINTEGRATION
		if (s_game_loaded && !s_savestate_restoring)
		{
			const rc_client_game_t* game = rc_client_get_game_info(s_client);
			const u32 gid = game ? game->id : 0;
			if (gid != s_banks_game_id)
			{
				refresh_for_game_change(game, gid);
			}

			// Posting a task per frame for an unidentified game would flood the main thread.
			if (gid == 0)
				return;

			Emu.CallFromMainThread([client = s_client]()
			{
				if (!s_client_alive || s_dll_dialog_active || !client)
					return;

				rc_client_do_frame(client);
				rc_client_raintegration_update_main_window_handle(client, s_main_hwnd);
			});
		}
#else
		if (!s_game_loaded)
			return;
		rc_client_do_frame(s_client);
#endif
	}

	std::vector<ra_achievement_item> get_achievement_list()
	{
		std::lock_guard lock(s_mutex);
		if (!s_client)
			return {};

		rc_client_achievement_list_t* list = rc_client_create_achievement_list(
			s_client,
			RC_CLIENT_ACHIEVEMENT_CATEGORY_PROMOTED_AND_UNPROMOTED,
			RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);

		if (!list)
			return {};

		std::vector<ra_achievement_item> result;
		for (u32 b = 0; b < list->num_buckets; ++b)
		{
			const rc_client_achievement_bucket_t& bucket = list->buckets[b];
			for (u32 i = 0; i < bucket.num_achievements; ++i)
			{
				const rc_client_achievement_t* ach = bucket.achievements[i];
				ra_achievement_item item{};
				item.id = ach->id;
				item.title = ach->title ? ach->title : "";
				item.description = ach->description ? ach->description : "";
				item.badge_name = ach->badge_name;
				item.measured_progress = ach->measured_progress;
				item.measured_percent = ach->measured_percent;
				item.points = ach->points;
				item.rarity = ach->rarity;
				item.rarity_hardcore = ach->rarity_hardcore;
				item.unlock_time = static_cast<time_t>(ach->unlock_time);
				item.state = ach->state;
				item.bucket = ach->bucket;
				item.unlocked = ach->unlocked;
				result.push_back(std::move(item));
			}
		}

		rc_client_destroy_achievement_list(list);
		return result;
	}

	void on_savestate_load(const std::string& savestate_path)
	{
		std::lock_guard lock(s_mutex);
		if (!has_user_locked())
			return;
		s_is_savestate_boot = true;
		s_savestate_restoring = true;
		s_pending_deserialize_data.clear();

		const std::string sidecar = savestate_path + ".RA";
		if (fs::file f{sidecar}; f)
		{
			const u64 size = f.size();
			if (size > 0 && size <= max_progress_sidecar_bytes)
			{
				s_pending_deserialize_data.resize(static_cast<usz>(size));
				f.read(s_pending_deserialize_data.data(), s_pending_deserialize_data.size());
				ra_log.notice("RA progress sidecar found: %s (%u bytes)", sidecar, size);
			}
		}
	}

	void save_progress(const std::string& savestate_path)
	{
		std::lock_guard lock(s_mutex);
		if (!s_client || !rc_client_get_user_info(s_client))
			return;

		const size_t data_size = rc_client_progress_size(s_client);
		if (data_size == 0)
			return;

		std::vector<u8> buffer(data_size);
		if (rc_client_serialize_progress_sized(s_client, buffer.data(), data_size) != RC_OK)
		{
			ra_log.error("Failed to serialize RA progress");
			return;
		}

		const std::string sidecar = savestate_path + ".RA";
		if (fs::file f{sidecar, fs::rewrite}; f)
		{
			f.write(buffer.data(), buffer.size());
			ra_log.notice("RA progress saved: %s (%u bytes)", sidecar, data_size);
		}
		else
		{
			ra_log.error("Failed to write RA progress sidecar: %s", sidecar);
		}
	}
} // namespace rpcs3::ra

#endif

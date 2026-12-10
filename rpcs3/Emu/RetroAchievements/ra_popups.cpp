#include "stdafx.h"
#include "ra_internal.h"

#ifdef RPCS3_RA_ENABLED
#include "Emu/emu_callbacks.h"
#include "Emu/RSX/Overlays/overlay_controls.h"
#include "Emu/RSX/Overlays/overlay_manager.h"

namespace rpcs3::ra
{
	static constexpr s16 badge_size = 64;
	static constexpr s16 ribbon_size = 26;

	struct badge_icon : public rsx::overlays::image_view
	{
		std::unique_ptr<rsx::overlays::image_info> m_img;

		explicit badge_icon(const std::string& path)
			: m_img(std::make_unique<rsx::overlays::image_info>(path))
		{
			if (valid())
			{
				set_raw_image(m_img.get());
				set_size(badge_size, badge_size);
			}
		}

		bool valid() const
		{
			return m_img && m_img->w > 0 && m_img->h > 0;
		}
	};

	struct mastered_badge_icon final : public badge_icon
	{
		rsx::overlays::image_view m_ribbon_view;
		bool m_has_ribbon = false;

		static const rsx::overlays::image_info* get_ribbon_img()
		{
			static const rsx::overlays::image_info img(fs::get_config_dir() + "RAIntegration/images/ra_mastery.png");
			return img.w > 0 ? &img : nullptr;
		}

		explicit mastered_badge_icon(const std::string& path)
			: badge_icon(path)
		{
			if (const auto* ribbon = get_ribbon_img())
			{
				m_ribbon_view.set_raw_image(ribbon);
				m_ribbon_view.set_size(ribbon_size, ribbon_size);
				m_has_ribbon = true;
			}
		}

		rsx::overlays::compiled_resource& get_compiled() override
		{
			if (m_is_compiled)
				return compiled_resources;

			image_view::get_compiled();

			if (m_has_ribbon)
			{
				m_ribbon_view.set_pos(static_cast<s16>(x - ribbon_size / 2), static_cast<s16>(y + h - ribbon_size / 2));
				compiled_resources.add(m_ribbon_view.get_compiled());
			}

			return compiled_resources;
		}
	};

	template <typename Icon>
	static std::shared_ptr<rsx::overlays::overlay_element> make_icon_if_valid(const std::string& path)
	{
		auto icon = std::make_shared<Icon>(path);
		if (!icon->valid())
			return {};
		return icon;
	}

	static color4f popup_background()
	{
		return g_cfg_ra.hardcore.get() ? color4f(0.f, 0.f, 0.f, 0.85f) : color4f(0.25f, 0.25f, 0.25f, 0.85f);
	}

	static void queue_mastery_popup()
	{
		rc_client_user_game_summary_t summary{};
		rc_client_get_user_game_summary(s_client, &summary);

		std::string title;
		std::shared_ptr<rsx::overlays::overlay_element> game_icon;
		{
			std::lock_guard lock(s_mutex);
			title = s_game_title;
			if (!s_game_badge_path.empty())
				game_icon = make_icon_if_valid<mastered_badge_icon>(s_game_badge_path);
		}
		if (title.empty())
		{
			if (const rc_client_game_t* g = rc_client_get_game_info(s_client))
				title = g->title ? g->title : "";
		}
		if (title.empty())
			title = "Unknown";

		ra_log.success("Game '%s': %s", title, g_cfg_ra.hardcore.get() ? "mastered" : "completed");
		rsx::overlays::queue_mastery_message(
			title,
			fmt::format("Game complete.\n%d/%d achievements, %d points",
				summary.num_unlocked_achievements,
				summary.num_promoted_achievements,
				summary.points_unlocked),
			mastery_popup_us, {}, rsx::overlays::message_pin_location::top_left,
			std::move(game_icon), popup_background());
	}

	static void play_ra_sound(const char* file_name, std::optional<rsx::overlays::sound_effect> fallback = std::nullopt)
	{
		const std::string path = fs::get_config_dir() + "RAIntegration/sounds/" + file_name;

		// The emulator sound plays only while the user has not provided a file of their own.
		if (fallback && !fs::is_file(path))
		{
			rsx::overlays::play_sound(*fallback);
			return;
		}

		g_emu_callbacks.play_sound(path, std::nullopt);
	}

	static void show_achievement_popup(const rc_client_achievement_t* achievement)
	{
		ra_log.success("Achievement unlocked: %s", achievement->title);
		play_ra_sound("ra_unlock.wav", rsx::overlays::sound_effect::trophy);

		std::string text = "You have earned a trophy.\n";
		text += achievement->title;
		if (achievement->description && *achievement->description)
		{
			text += '\n';
			text += achievement->description;
		}

		const color4f bg = popup_background();

		std::shared_ptr<rsx::overlays::overlay_element> icon;
		if (achievement->badge_name && *achievement->badge_name)
		{
			const std::string badge_path = get_badge_cache_dir() + achievement->badge_name + ".png";
			if (fs::exists(badge_path))
				icon = make_icon_if_valid<badge_icon>(badge_path);
		}

		rsx::overlays::queue_message(text, achievement_popup_us, {}, rsx::overlays::message_pin_location::top_left, std::move(icon), false, false, bg);
	}

	static void queue_leaderboard_message(std::string text)
	{
		if (g_cfg_ra.leaderboard_trackers.get())
			rsx::overlays::queue_message(std::move(text), leaderboard_popup_us, {}, rsx::overlays::message_pin_location::top_right);
	}

	static void on_leaderboard_event(const rc_client_event_t* event)
	{
		switch (event->type)
		{
		case RC_CLIENT_EVENT_LEADERBOARD_STARTED:
			ra_log.notice("Leaderboard started: %s", event->leaderboard->title);
			play_ra_sound("ra_lbsta.wav");
			queue_leaderboard_message(fmt::format("Leaderboard attempt started.\n%s", event->leaderboard->title));
			break;
		case RC_CLIENT_EVENT_LEADERBOARD_FAILED:
			ra_log.notice("Leaderboard failed: %s", event->leaderboard->title);
			play_ra_sound("ra_lbcan.wav");
			queue_leaderboard_message(fmt::format("Leaderboard attempt failed.\n%s", event->leaderboard->title));
			break;
		case RC_CLIENT_EVENT_LEADERBOARD_TRACKER_SHOW:
			if (g_cfg_ra.leaderboard_trackers.get())
				rsx::overlays::ra_tracker_show(event->leaderboard_tracker->id, event->leaderboard_tracker->display);
			break;
		case RC_CLIENT_EVENT_LEADERBOARD_TRACKER_UPDATE:
			if (g_cfg_ra.leaderboard_trackers.get())
				rsx::overlays::ra_tracker_update(event->leaderboard_tracker->id, event->leaderboard_tracker->display);
			break;
		case RC_CLIENT_EVENT_LEADERBOARD_TRACKER_HIDE:
			if (g_cfg_ra.leaderboard_trackers.get())
				rsx::overlays::ra_tracker_hide(event->leaderboard_tracker->id);
			break;
		case RC_CLIENT_EVENT_LEADERBOARD_SUBMITTED:
			ra_log.success("Leaderboard submitted: %s = %s", event->leaderboard->title, event->leaderboard->tracker_value);
			play_ra_sound("ra_lbsub.wav");
			{
				const char* value = event->leaderboard->tracker_value ? event->leaderboard->tracker_value : "";
				const char* suffix = g_cfg_ra.spectator.get() ? " (Not submitted)" : "";
				queue_leaderboard_message(fmt::format("%s\n%s%s", event->leaderboard->title, value, suffix));
			}
			break;
		case RC_CLIENT_EVENT_LEADERBOARD_SCOREBOARD:
			ra_log.notice("Leaderboard scoreboard: %s rank %u of %u",
				event->leaderboard->title,
				event->leaderboard_scoreboard->new_rank,
				event->leaderboard_scoreboard->num_entries);
			if (g_cfg_ra.leaderboard_trackers.get())
				rsx::overlays::queue_message(
					fmt::format("%s\n#%u of %u\n%s (Best: %s)",
						event->leaderboard->title,
						event->leaderboard_scoreboard->new_rank,
						event->leaderboard_scoreboard->num_entries,
						event->leaderboard_scoreboard->submitted_score,
						event->leaderboard_scoreboard->best_score),
					scoreboard_popup_us, {}, rsx::overlays::message_pin_location::top_left, {}, false, false, popup_background());
			break;
		default:
			break;
		}
	}

	void event_handler(const rc_client_event_t* event, rc_client_t* /*client*/)
	{
		switch (event->type)
		{
		case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED:
			show_achievement_popup(event->achievement);
			break;
		case RC_CLIENT_EVENT_GAME_COMPLETED:
			queue_mastery_popup();
			break;
		case RC_CLIENT_EVENT_RESET:
			// A running game only restarts after the user confirms the reset.
			ra_log.warning("rcheevos requested emulator reset");
			if (!Emu.IsStopped())
				s_pending_hardcore_restart = true;
			else
				Emu.Restart(false);
			break;
		case RC_CLIENT_EVENT_ACHIEVEMENT_CHALLENGE_INDICATOR_SHOW:
			if (g_cfg_ra.challenge_indicators.get())
				rsx::overlays::ra_challenge_show(event->achievement);
			break;
		case RC_CLIENT_EVENT_ACHIEVEMENT_CHALLENGE_INDICATOR_HIDE:
			if (g_cfg_ra.challenge_indicators.get())
				rsx::overlays::ra_challenge_hide(event->achievement);
			break;
		case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_SHOW:
			if (g_cfg_ra.progress_notifications.get())
				rsx::overlays::ra_progress_show(event->achievement);
			break;
		case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_UPDATE:
			if (g_cfg_ra.progress_notifications.get())
				rsx::overlays::ra_progress_update(event->achievement);
			break;
		case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_HIDE:
			if (g_cfg_ra.progress_notifications.get())
				rsx::overlays::ra_progress_hide();
			break;
		case RC_CLIENT_EVENT_LEADERBOARD_STARTED:
		case RC_CLIENT_EVENT_LEADERBOARD_FAILED:
		case RC_CLIENT_EVENT_LEADERBOARD_TRACKER_SHOW:
		case RC_CLIENT_EVENT_LEADERBOARD_TRACKER_UPDATE:
		case RC_CLIENT_EVENT_LEADERBOARD_TRACKER_HIDE:
		case RC_CLIENT_EVENT_LEADERBOARD_SUBMITTED:
		case RC_CLIENT_EVENT_LEADERBOARD_SCOREBOARD:
			on_leaderboard_event(event);
			break;
		case RC_CLIENT_EVENT_DISCONNECTED:
			ra_log.warning("Server disconnected, unlock pending - retrying");
			rsx::overlays::queue_message(std::string("Achievement unlock pending - retrying..."), connection_lost_popup_us, {}, rsx::overlays::message_pin_location::top_right);
			break;
		case RC_CLIENT_EVENT_RECONNECTED:
			ra_log.success("Server reconnected, unlocks synced");
			rsx::overlays::queue_message(std::string("Achievement unlocks synced"), connection_restored_popup_us, {}, rsx::overlays::message_pin_location::top_right);
			break;
		default:
			ra_log.notice("rcheevos event: %d", event->type);
			break;
		}
	}

	void show_game_placard(const rc_client_game_t* game, rc_client_t* client)
	{
		rc_client_user_game_summary_t summary{};
		rc_client_get_user_game_summary(client, &summary);
		rsx::overlays::queue_message(
			fmt::format("%s\n%d/%d achievements%s",
				game ? game->title : "Unknown",
				summary.num_unlocked_achievements,
				summary.num_promoted_achievements,
				g_cfg_ra.hardcore.get() ? "\nHardcore Mode" : ""),
			game_placard_popup_us, {}, rsx::overlays::message_pin_location::top_right);
	}
} // namespace rpcs3::ra

#endif

#include "stdafx.h"
#ifdef RPCS3_RA_ENABLED

#include "overlay_ra_achievement_list.h"
#include "overlay_manager.h"
#include "Emu/System.h"

#include <algorithm>
#include <ctime>

namespace rsx::overlays
{
	static constexpr u16 list_x = 0;
	static constexpr u16 list_y = 80;
	static constexpr u16 list_w = overlay::virtual_width;
	static constexpr u16 list_h = 590;
	static constexpr u16 page_step = 10;

	static constexpr color4f col_transparent = {0.f, 0.f, 0.f, 0.f};
	static constexpr color4f col_text_dim = {0.6f, 0.6f, 0.6f, 1.f};
	static constexpr color4f col_text_hint = {0.5f, 0.5f, 0.5f, 1.f};
	static constexpr color4f col_white = {1.f, 1.f, 1.f, 1.f};
	static constexpr color4f col_green = {0.2f, 0.9f, 0.2f, 1.f};
	static constexpr color4f col_gold = {0.9f, 0.75f, 0.2f, 1.f};

	static std::string format_local_time(std::time_t time)
	{
		std::tm local{};
#ifdef _WIN32
		localtime_s(&local, &time);
#else
		localtime_r(&time, &local);
#endif
		char buf[32] = {};
		std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &local);
		return buf;
	}

	ra_achievement_list_overlay::ra_ach_entry::ra_ach_entry(const rpcs3::ra::ra_achievement_item& item)
	{
		const bool locked = (item.state != RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED);

		back_color = col_transparent;

		std::unique_ptr<overlay_element> img = std::make_unique<image_view>();
		img->set_size(110, 110);
		img->set_padding(11, 11, 11, 11);
		img->back_color = col_transparent;

		const std::string badge_path = rpcs3::ra::get_badge_cache_dir() + item.badge_name + ".png";
		if (!item.badge_name.empty() && fs::exists(badge_path))
		{
			icon_data = std::make_unique<image_info>(badge_path, locked);
			static_cast<image_view*>(img.get())->set_raw_image(icon_data.get());
		}

		std::unique_ptr<overlay_element> col = std::make_unique<vertical_layout>();
		std::unique_ptr<overlay_element> pad = std::make_unique<spacer>();
		std::unique_ptr<overlay_element> header = std::make_unique<label>();
		std::unique_ptr<overlay_element> sub = std::make_unique<label>(item.description);

		col->back_color = col_transparent;
		pad->set_size(1, 8);

		std::string title_str = item.title;
		if (!locked)
			title_str += fmt::format("  (%u pts)", item.points);
		else if (item.measured_percent > 0.f && !item.measured_progress.empty())
			title_str += "  " + item.measured_progress;

		header->set_size(1050, 36);
		header->set_font(16, "Arial");
		header->set_wrap_text(true);
		static_cast<label*>(header.get())->set_text(title_str);
		header->back_color = col_transparent;
		header->fore_color = locked ? col_text_dim : col_white;

		sub->set_size(1050, 0);
		sub->set_font(14, "Arial");
		sub->set_wrap_text(true);
		static_cast<label*>(sub.get())->auto_resize(true);
		sub->back_color = col_transparent;
		sub->fore_color = locked ? color4f{0.45f, 0.45f, 0.45f, 1.f} : col_text_dim;

		auto* col_layout = static_cast<vertical_layout*>(col.get());
		col_layout->pack_padding = 4;
		col_layout->add_element(pad);
		col_layout->add_element(header);
		col_layout->add_element(sub);

		pack_padding = 12;
		add_element(img);
		add_element(col);
	}

	ra_achievement_list_overlay::ra_game_entry::ra_game_entry(const rpcs3::ra::ra_game_item& item)
		: game_id(item.id), is_current(item.is_current_game)
	{
		back_color = col_transparent;

		std::unique_ptr<overlay_element> col = std::make_unique<vertical_layout>();
		std::unique_ptr<overlay_element> pad = std::make_unique<spacer>();
		std::unique_ptr<overlay_element> title = std::make_unique<label>(item.title);
		std::unique_ptr<overlay_element> stats = std::make_unique<label>();

		col->back_color = col_transparent;
		pad->set_size(1, 10);

		title->set_size(1180, 36);
		title->set_font(18, "Arial");
		title->back_color = col_transparent;
		title->fore_color = item.is_current_game ? col_gold : col_white;

		const float pct = item.num_achievements > 0 ? 100.f * item.num_unlocked / item.num_achievements : 0.f;
		static_cast<label*>(stats.get())->set_text(fmt::format("%u / %u Unlocked  (%.0f%%)", item.num_unlocked, item.num_achievements, pct));
		stats->set_size(1180, 28);
		stats->set_font(14, "Arial");
		stats->back_color = col_transparent;
		stats->fore_color = col_text_dim;
		static_cast<label*>(stats.get())->auto_resize();

		auto* col_layout = static_cast<vertical_layout*>(col.get());
		col_layout->pack_padding = 4;
		col_layout->add_element(pad);
		col_layout->add_element(title);
		col_layout->add_element(stats);

		pack_padding = 20;
		set_size(list_w, 80);
		add_element(col);
	}

	ra_achievement_list_overlay::ra_achievement_list_overlay()
	{
		m_allow_input_on_pause = true;
		m_keyboard_input_enabled = true;

		m_bg = std::make_unique<overlay_element>();
		m_bg->set_size(virtual_width, virtual_height);
		m_bg->back_color = {0.04f, 0.04f, 0.08f, 0.80f};

		m_title_label = std::make_unique<label>();
		m_title_label->set_font(22, "Arial");
		m_title_label->set_pos(20, 18);
		m_title_label->set_size(900, 34);
		m_title_label->back_color = col_transparent;

		m_subtitle_label = std::make_unique<label>();
		m_subtitle_label->set_font(15, "Arial");
		m_subtitle_label->set_pos(20, 55);
		m_subtitle_label->set_size(900, 22);
		m_subtitle_label->back_color = col_transparent;
		m_subtitle_label->fore_color = col_text_dim;

		m_list = std::make_unique<list_view>(list_w, list_h, false);
		m_list->set_pos(list_x, list_y);
		m_list->back_color = col_transparent;
		m_list->hide_prompt_buttons();
		m_list->hide_scroll_indicator();

		m_det_icon = std::make_unique<image_view>();
		m_det_icon->set_size(160, 160);
		m_det_icon->set_pos(40, 140);
		m_det_icon->set_padding(0, 0, 0, 0);
		m_det_icon->back_color = col_transparent;

		auto init_label = [](std::unique_ptr<label>& lbl, u16 y, u16 h, u16 fs)
		{
			lbl = std::make_unique<label>();
			lbl->set_font(fs, "Arial");
			lbl->set_pos(220, y);
			lbl->set_size(1000, h);
			lbl->set_wrap_text(true);
			lbl->back_color = col_transparent;
		};
		init_label(m_det_title, 140, 56, 20);
		init_label(m_det_desc, 205, 90, 15);
		init_label(m_det_points, 310, 28, 15);
		init_label(m_det_rarity, 345, 28, 15);
		init_label(m_det_status, 380, 28, 15);
		m_det_desc->fore_color = col_text_dim;
		m_det_points->fore_color = col_text_dim;
		m_det_rarity->fore_color = col_text_dim;

		m_loading_label = std::make_unique<label>("Loading...");
		m_loading_label->set_font(18, "Arial");
		m_loading_label->set_pos(30, list_y + list_h / 2 - 12);
		m_loading_label->auto_resize();
		m_loading_label->back_color = col_transparent;
		m_loading_label->fore_color = col_text_dim;

		m_hint = std::make_unique<label>();
		m_hint->set_font(13, "Arial");
		m_hint->set_pos(20, 690);
		m_hint->set_size(virtual_width - 40, 22);
		m_hint->back_color = col_transparent;
		m_hint->fore_color = col_text_hint;

		m_fade.duration_sec = 0.12f;
		return_code = selection_code::canceled;
	}

	void ra_achievement_list_overlay::rebuild_ach_list()
	{
		m_list->clear_items();
		for (const auto& item : m_achievements)
		{
			auto entry = std::make_unique<ra_ach_entry>(item);
			m_list->add_entry(entry);
		}
		if (!m_achievements.empty())
			m_list->select_entry(0);
	}

	void ra_achievement_list_overlay::rebuild_games_list()
	{
		m_list->clear_items();

		{
			auto entry = std::make_unique<ra_game_entry>(m_current_game_item);
			m_list->add_entry(entry);
		}

		for (const auto& g : m_games)
		{
			if (g.id == m_current_game_item.id)
				continue;
			auto entry = std::make_unique<ra_game_entry>(g);
			m_list->add_entry(entry);
		}

		if (m_list->get_elements_count() > 0)
			m_list->select_entry(0);
	}

	void ra_achievement_list_overlay::open_detail(s32 index)
	{
		if (index < 0 || index >= static_cast<s32>(m_achievements.size()))
		{
			rsx_log.warning("RA overlay: achievement index %d out of range (%zu entries)", index, m_achievements.size());
			return;
		}

		const auto& item = m_achievements[index];
		const bool locked = (item.state != RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED);

		m_det_icon_data.reset();
		const std::string badge = rpcs3::ra::get_badge_cache_dir() + item.badge_name + ".png";
		if (!item.badge_name.empty() && fs::exists(badge))
		{
			m_det_icon_data = std::make_unique<image_info>(badge, locked);
			m_det_icon->set_raw_image(m_det_icon_data.get());
		}
		else
		{
			m_det_icon->clear_image();
		}

		m_det_title->set_text(item.title);
		m_det_title->fore_color = locked ? col_text_dim : col_white;

		m_det_desc->set_text(item.description);
		m_det_points->set_text(fmt::format("Points: %u", item.points));

		if (item.rarity > 0.f)
			m_det_rarity->set_text(fmt::format("Rarity: %.1f%%  (%.1f%% hardcore)", item.rarity, item.rarity_hardcore));
		else
			m_det_rarity->set_text("Rarity: N/A");

		update_detail_status(item, locked);
	}

	void ra_achievement_list_overlay::update_detail_status(const rpcs3::ra::ra_achievement_item& item, bool locked)
	{
		if (!locked)
		{
			std::string status = "Unlocked";
			if (item.unlock_time)
				status += fmt::format(" on %s", format_local_time(item.unlock_time));
			m_det_status->set_text(status);
			m_det_status->fore_color = col_green;
		}
		else if (item.measured_percent > 0.f && !item.measured_progress.empty())
		{
			m_det_status->set_text(fmt::format("Locked: %s", item.measured_progress));
			m_det_status->fore_color = col_gold;
		}
		else
		{
			m_det_status->set_text("Locked");
			m_det_status->fore_color = col_text_dim;
		}
	}

	void ra_achievement_list_overlay::update_hint()
	{
		if (m_in_detail)
		{
			m_hint->set_text("O: Back");
			return;
		}
		switch (m_view)
		{
		case view_state::current_game:
		case view_state::other_game:
			m_hint->set_text("X: Details   O: Games   L1/R1: Page   Start: Close");
			break;
		case view_state::games_list:
			m_hint->set_text("X: Open   O: Close   L1/R1: Page   Start: Close");
			break;
		}
	}

	void ra_achievement_list_overlay::update_title()
	{
		if (m_in_detail)
			return;

		const bool hardcore = rpcs3::ra::is_hardcore_enforced();

		switch (m_view)
		{
		case view_state::games_list:
			m_title_label->set_text(hardcore ? "RetroAchievements (Hardcore Mode)" : "RetroAchievements");
			m_subtitle_label->set_text("Recently played games");
			break;
		case view_state::current_game:
		case view_state::other_game:
		{
			const std::string& game_title = m_view.load() == view_state::current_game ? m_current_game_item.title : m_other_game_title;
			m_title_label->set_text((game_title.empty() ? "Achievements" : game_title) + (hardcore ? " (Hardcore Mode)" : ""));
			m_subtitle_label->set_text(fmt::format("%u / %zu Unlocked", count_unlocked(), m_achievements.size()));
			break;
		}
		}
	}

	void ra_achievement_list_overlay::start_load_games()
	{
		if (m_games_loading.exchange(true))
			return;
		m_games_ready = false;

		rpcs3::ra::fetch_recently_played_games([this](std::vector<rpcs3::ra::ra_game_item> games, bool /*success*/)
		{
			m_games = std::move(games);
			m_games_ready = true;
			m_games_loading = false;
		});
	}

	void ra_achievement_list_overlay::start_load_other_ach(u32 game_id)
	{
		if (m_ach_loading.exchange(true))
			return;
		m_ach_ready = false;

		rpcs3::ra::fetch_game_achievements_for_id(game_id,
			[this](std::vector<rpcs3::ra::ra_achievement_item> achs, std::string title, bool ok)
			{
				if (ok)
				{
					m_achievements = std::move(achs);
					m_other_game_title = std::move(title);
				}
				m_ach_ready = true;
				m_ach_loading = false;
			});
	}

	void ra_achievement_list_overlay::close_overlay()
	{
		m_fade.current = color4f(1.f);
		m_fade.end = color4f(0.f);
		m_fade.active = true;
		m_fade.on_finish = [this]
		{
			close(true, true);
		};
	}

	void ra_achievement_list_overlay::update(u64 timestamp_us)
	{
		if (m_fade.active)
			m_fade.update(timestamp_us);

		if (m_view == view_state::games_list && m_games_ready.exchange(false))
		{
			rebuild_games_list();
			update_title();
		}

		if (m_view == view_state::other_game && m_ach_ready.exchange(false))
		{
			rebuild_ach_list();
			update_title();
		}
	}

	u32 ra_achievement_list_overlay::count_unlocked() const
	{
		return static_cast<u32>(std::count_if(m_achievements.begin(), m_achievements.end(), [](const rpcs3::ra::ra_achievement_item& a)
		{
			return a.state == RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED;
		}));
	}

	void ra_achievement_list_overlay::move_selection(pad_button btn, bool is_auto_repeat)
	{
		switch (btn)
		{
		case pad_button::dpad_up:
		case pad_button::ls_up:
			if (!is_auto_repeat)
				play_sound(sound_effect::cursor);
			m_list->select_previous();
			break;
		case pad_button::dpad_down:
		case pad_button::ls_down:
			if (!is_auto_repeat)
				play_sound(sound_effect::cursor);
			m_list->select_next();
			break;
		case pad_button::L1:
			play_sound(sound_effect::cursor);
			m_list->select_previous(page_step);
			break;
		case pad_button::R1:
			play_sound(sound_effect::cursor);
			m_list->select_next(page_step);
			break;
		default:
			break;
		}
	}

	void ra_achievement_list_overlay::on_achievements_button(pad_button btn, bool is_auto_repeat)
	{
		switch (btn)
		{
		case pad_button::circle:
			play_sound(sound_effect::cancel);
			m_view = view_state::games_list;
			if (!m_games_ready && !m_games_loading)
				start_load_games();
			m_list_dirty = true;
			break;

		case pad_button::cross:
			if (m_list->get_elements_count() > 0 && !m_achievements.empty())
			{
				play_sound(sound_effect::accept);
				m_detail_index = m_list->get_selected_index();
			}
			break;

		default:
			move_selection(btn, is_auto_repeat);
			break;
		}
	}

	void ra_achievement_list_overlay::on_games_button(pad_button btn, bool is_auto_repeat)
	{
		switch (btn)
		{
		case pad_button::circle:
			play_sound(sound_effect::cancel);
			close_overlay();
			break;

		case pad_button::cross:
		{
			if (m_ach_loading || m_list->get_elements_count() == 0)
				break;

			const auto* entry = dynamic_cast<const ra_game_entry*>(m_list->get_selected_entry());
			if (!entry)
				break;

			play_sound(sound_effect::accept);

			if (entry->is_current)
			{
				m_view = view_state::current_game;
			}
			else
			{
				m_view = view_state::other_game;
				start_load_other_ach(entry->game_id);
				m_achievements.clear();
			}
			m_list_dirty = true;
			break;
		}

		default:
			move_selection(btn, is_auto_repeat);
			break;
		}
	}

	void ra_achievement_list_overlay::on_button_pressed(pad_button btn, bool is_auto_repeat)
	{
		if (m_fade.active)
			return;

		if (btn == pad_button::start)
		{
			close_overlay();
			return;
		}

		if (m_in_detail)
		{
			if (btn == pad_button::circle)
			{
				play_sound(sound_effect::cancel);
				m_in_detail = false;
				m_hint_dirty = true;
			}
			return;
		}

		if (m_view.load() == view_state::games_list)
			on_games_button(btn, is_auto_repeat);
		else
			on_achievements_button(btn, is_auto_repeat);
	}

	compiled_resource ra_achievement_list_overlay::get_compiled()
	{
		if (!visible)
			return {};

		if (m_list_dirty.exchange(false))
		{
			const auto v = m_view.load();
			m_detail_index = -1;
			switch (v)
			{
			case view_state::current_game:
			case view_state::other_game:
				rebuild_ach_list();
				break;
			case view_state::games_list:
				rebuild_games_list();
				break;
			}
			update_title();
			update_hint();
		}
		else
		{
			const s32 detail_idx = m_detail_index.exchange(-1);
			if (detail_idx >= 0)
			{
				open_detail(detail_idx);
				m_in_detail = true;
				update_hint();
			}
			else if (m_hint_dirty.exchange(false))
			{
				update_hint();
			}
		}

		compiled_resource result;
		result.add(m_bg->get_compiled());
		result.add(m_title_label->get_compiled());
		result.add(m_subtitle_label->get_compiled());

		if (m_in_detail)
		{
			result.add(m_det_icon->get_compiled());
			result.add(m_det_title->get_compiled());
			result.add(m_det_desc->get_compiled());
			result.add(m_det_points->get_compiled());
			result.add(m_det_rarity->get_compiled());
			result.add(m_det_status->get_compiled());
		}
		else if (m_ach_loading || (m_view == view_state::games_list && m_games_loading))
		{
			result.add(m_loading_label->get_compiled());
		}
		else
		{
			result.add(m_list->get_compiled());
		}

		result.add(m_hint->get_compiled());
		m_fade.apply(result);
		return result;
	}

	void ra_achievement_list_overlay::show(std::vector<rpcs3::ra::ra_achievement_item> achievements,
		rpcs3::ra::ra_game_item current_game)
	{
		m_current_game_item = std::move(current_game);
		m_achievements = std::move(achievements);
		m_view = view_state::current_game;
		m_in_detail = false;

		rebuild_ach_list();
		update_title();
		update_hint();

		m_fade.current = color4f(0.f);
		m_fade.end = color4f(1.f);
		m_fade.active = true;
		visible = true;

		const auto notify = std::make_shared<atomic_t<u32>>(0);
		auto& overlayman = g_fxo->get<rsx::overlays::display_manager>();

		overlayman.attach_thread_input(
			uid, "RA Achievement List",
			[notify]()
			{
				*notify = 1;
				notify->notify_one();
			});

		while (!Emu.IsStopped() && !*notify)
		{
			notify->wait(0, atomic_wait_timeout{1'000'000});
		}
	}

} // namespace rsx::overlays

#endif

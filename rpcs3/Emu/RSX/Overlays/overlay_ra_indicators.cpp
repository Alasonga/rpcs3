#include "stdafx.h"
#ifdef RPCS3_RA_ENABLED

#include "overlay_ra_indicators.h"
#include "overlays.h"
#include "overlay_manager.h"
#include "overlay_message.h"
#include "Emu/IdManager.h"
#include "Emu/RetroAchievements.h"
#include "Utilities/File.h"
#include "Utilities/Timer.h"

#include "rc_client.h"

#include <algorithm>
#include <mutex>
#include <optional>
#include <vector>

namespace rsx::overlays
{
	static constexpr u16 icon_size = 32;
	static constexpr u16 icon_gap = 6;
	static constexpr s16 edge_padding = 10;
	static constexpr float fade_seconds = 2.0f;
	static constexpr s16 progress_box_height = icon_size + 8;

	static constexpr color4f s_tracker_colors[] = {
		{1.f, 0.f, 0.f, 0.12f},
		{0.f, 0.f, 1.f, 0.12f},
		{0.f, 1.f, 0.f, 0.12f},
	};

	struct challenge_entry
	{
		const rc_client_achievement_t* achievement = nullptr;
		std::unique_ptr<image_info> badge_data;
		Timer hide_timer;
		bool active = true;
	};

	struct progress_entry
	{
		const rc_client_achievement_t* achievement = nullptr;
		std::unique_ptr<image_info> badge_data;
		std::string text;
		Timer hide_timer;
		bool active = true;
	};

	struct leaderboard_tracker_entry
	{
		u32 tracker_id = 0;
		std::string text;
		color4f fill_color{};
		Timer hide_timer;
		bool active = true;
	};

	static std::mutex s_indicator_mutex;
	static std::vector<challenge_entry> s_challenges;
	static std::optional<progress_entry> s_progress;
	static std::vector<leaderboard_tracker_entry> s_trackers;

	static std::unique_ptr<image_info> load_badge(const rc_client_achievement_t* ach)
	{
		if (!ach || !ach->badge_name || !*ach->badge_name)
			return {};
		const std::string path = rpcs3::ra::get_badge_cache_dir() + ach->badge_name + ".png";
		if (!fs::exists(path))
			return {};
		auto img = std::make_unique<image_info>(path);
		if (img->w <= 0 || img->h <= 0)
			return {};
		return img;
	}

	static float fade_alpha(const Timer& hide_timer, bool active)
	{
		if (active)
			return 1.0f;
		const float elapsed = static_cast<float>(hide_timer.GetElapsedTimeInMicroSec()) / 1'000'000.f;
		return std::max(0.f, 1.f - elapsed / fade_seconds);
	}

	template <typename Entry>
	static void start_fade_out(Entry& entry)
	{
		if (!entry.active)
			return;
		entry.active = false;
		entry.hide_timer.Start();
	}

	static void apply_alpha(compiled_resource& res, float alpha)
	{
		for (auto& cmd : res.draw_commands)
			cmd.config.color.a *= alpha;
	}

	static void add_rect(compiled_resource& result, s16 x, s16 y, s16 w, s16 h, const color4f& color, float alpha)
	{
		rounded_rect rect;
		rect.set_pos(x, y);
		rect.set_size(w, h);
		rect.back_color = color;
		compiled_resource r = rect.get_compiled();
		apply_alpha(r, alpha);
		result.add(r);
	}

	static void add_badge(compiled_resource& result, image_info* badge, s16 x, s16 y, float alpha)
	{
		if (!badge)
			return;

		image_view view;
		view.set_pos(x, y);
		view.set_size(icon_size, icon_size);
		view.set_raw_image(badge);
		compiled_resource r = view.get_compiled();
		apply_alpha(r, alpha);
		result.add(r);
	}

	static void add_label(compiled_resource& result, label& lbl, s16 x, s16 y, float alpha)
	{
		lbl.set_pos(x, y);
		lbl.fore_color = {1.f, 1.f, 1.f, 1.f};
		lbl.back_color = {0.f, 0.f, 0.f, 0.f};
		compiled_resource r = lbl.get_compiled();
		apply_alpha(r, alpha);
		result.add(r);
	}

	static void draw_challenges(compiled_resource& result, s16 base_y)
	{
		static constexpr s16 icon_right_x = static_cast<s16>(overlay::virtual_width) - edge_padding - icon_size;
		s16 cx = icon_right_x;
		std::vector<std::size_t> to_remove;

		for (std::size_t i = 0; i < s_challenges.size(); ++i)
		{
			auto& entry = s_challenges[i];
			const float alpha = fade_alpha(entry.hide_timer, entry.active);

			if (alpha <= 0.f)
			{
				to_remove.push_back(i);
				continue;
			}

			add_badge(result, entry.badge_data.get(), cx, base_y, alpha);
			cx -= icon_size + icon_gap;
		}

		for (auto it = to_remove.rbegin(); it != to_remove.rend(); ++it)
			s_challenges.erase(s_challenges.begin() + static_cast<std::ptrdiff_t>(*it));
	}

	static void draw_progress(compiled_resource& result, s16 progress_y)
	{
		if (!s_progress.has_value())
			return;

		auto& entry = s_progress.value();
		const float alpha = fade_alpha(entry.hide_timer, entry.active);

		if (alpha <= 0.f)
		{
			s_progress.reset();
			return;
		}

		label lbl;
		lbl.set_font(12, "Arial");
		lbl.set_text(!entry.text.empty() ? entry.text : " ");
		lbl.auto_resize();

		const s16 lw = static_cast<s16>(lbl.w);
		const s16 lh = static_cast<s16>(lbl.h);
		const s16 box_w = 4 + static_cast<s16>(icon_size) + 6 + lw + 4;
		const s16 box_h = progress_box_height;
		const s16 bx = static_cast<s16>(overlay::virtual_width) - edge_padding - box_w;

		add_rect(result, bx, progress_y, box_w, box_h, {0.f, 0.f, 0.f, 0.6f}, alpha);
		add_badge(result, entry.badge_data.get(), bx + 4, progress_y + 4, alpha);

		if (!entry.text.empty())
		{
			const s16 text_y = progress_y + (box_h - lh) / 2 - 2;
			add_label(result, lbl, bx + 4 + static_cast<s16>(icon_size) + 6, text_y, alpha);
		}
	}

	static void draw_trackers(compiled_resource& result, s16 tracker_y)
	{
		s16 ty = tracker_y;
		std::vector<std::size_t> to_remove;

		for (std::size_t i = 0; i < s_trackers.size(); ++i)
		{
			auto& entry = s_trackers[i];
			const float alpha = fade_alpha(entry.hide_timer, entry.active);

			if (alpha <= 0.f)
			{
				to_remove.push_back(i);
				continue;
			}

			label lbl;
			lbl.set_font(12, "Arial");
			lbl.set_text(entry.text);
			lbl.auto_resize();

			const s16 lw = static_cast<s16>(lbl.w);
			const s16 lh = static_cast<s16>(lbl.h);

			if (lw <= 0 || lh <= 0)
				continue;

			const s16 box_w = lw + 8;
			const s16 box_h = lh + 8;
			const s16 tx = static_cast<s16>(overlay::virtual_width) - edge_padding - box_w;

			add_rect(result, tx - 1, ty - 1, box_w + 2, box_h + 2, {0.55f, 0.55f, 0.55f, 0.9f}, alpha);
			add_rect(result, tx, ty, box_w, box_h, {0.f, 0.f, 0.f, 0.65f}, alpha);
			add_rect(result, tx, ty, box_w, box_h, entry.fill_color, alpha);
			add_label(result, lbl, tx + 4, ty + (box_h - lh) / 2 - 2, alpha);

			ty += box_h + icon_gap;
		}

		for (auto it = to_remove.rbegin(); it != to_remove.rend(); ++it)
			s_trackers.erase(s_trackers.begin() + static_cast<std::ptrdiff_t>(*it));
	}

	struct ra_indicators_overlay : public overlay
	{
		compiled_resource get_compiled() override
		{
			compiled_resource result;
			std::lock_guard lock(s_indicator_mutex);

			const s16 base_y = get_message_top_right_height();

			draw_challenges(result, base_y);

			const s16 progress_y = base_y + (s_challenges.empty() ? 0 : icon_size + icon_gap);
			const bool has_progress = s_progress.has_value();
			draw_progress(result, progress_y);

			draw_trackers(result, progress_y + (has_progress ? static_cast<s16>(progress_box_height + icon_gap) : 0));
			return result;
		}
	};

	static void ensure_overlay()
	{
		auto* manager = g_fxo->try_get<display_manager>();
		if (!manager)
			return;

		if (manager->get<ra_indicators_overlay>())
			return;

		auto ov = std::make_shared<ra_indicators_overlay>();
		ov->visible = true;
		manager->add(ov);
	}

	void ra_challenge_show(const rc_client_achievement_t* achievement)
	{
		ensure_overlay();

		std::lock_guard lock(s_indicator_mutex);

		for (auto& e : s_challenges)
		{
			if (e.achievement == achievement)
			{
				e.active = true;
				return;
			}
		}

		challenge_entry entry;
		entry.achievement = achievement;
		entry.badge_data = load_badge(achievement);
		entry.active = true;
		s_challenges.push_back(std::move(entry));
	}

	void ra_challenge_hide(const rc_client_achievement_t* achievement)
	{
		std::lock_guard lock(s_indicator_mutex);

		for (auto& e : s_challenges)
		{
			if (e.achievement == achievement)
			{
				start_fade_out(e);
				return;
			}
		}
	}

	void ra_progress_show(const rc_client_achievement_t* achievement)
	{
		ensure_overlay();

		std::lock_guard lock(s_indicator_mutex);

		if (!s_progress.has_value())
			s_progress.emplace();

		auto& entry = s_progress.value();
		entry.achievement = achievement;
		entry.badge_data = load_badge(achievement);
		entry.text = achievement->measured_progress ? achievement->measured_progress : "";
		entry.active = true;
	}

	void ra_progress_update(const rc_client_achievement_t* achievement)
	{
		std::lock_guard lock(s_indicator_mutex);

		if (!s_progress.has_value())
			return;

		auto& entry = s_progress.value();
		entry.achievement = achievement;
		entry.text = achievement->measured_progress ? achievement->measured_progress : "";
		entry.active = true;
	}

	void ra_progress_hide()
	{
		std::lock_guard lock(s_indicator_mutex);

		if (!s_progress.has_value())
			return;

		start_fade_out(*s_progress);
	}

	void ra_tracker_show(u32 id, const char* display)
	{
		ensure_overlay();
		std::lock_guard lock(s_indicator_mutex);

		for (auto& e : s_trackers)
		{
			if (e.tracker_id == id)
			{
				e.text = display ? display : "";
				e.active = true;
				return;
			}
		}

		leaderboard_tracker_entry entry;
		entry.tracker_id = id;
		entry.text = display ? display : "";
		entry.fill_color = s_tracker_colors[s_trackers.size() % std::size(s_tracker_colors)];
		entry.active = true;
		s_trackers.push_back(std::move(entry));
	}

	void ra_tracker_update(u32 id, const char* display)
	{
		std::lock_guard lock(s_indicator_mutex);

		for (auto& e : s_trackers)
		{
			if (e.tracker_id == id)
			{
				e.text = display ? display : "";
				e.active = true;
				return;
			}
		}
	}

	void ra_tracker_hide(u32 id)
	{
		std::lock_guard lock(s_indicator_mutex);

		for (auto& e : s_trackers)
		{
			if (e.tracker_id == id)
			{
				start_fade_out(e);
				return;
			}
		}
	}

	void ra_indicators_clear()
	{
		std::lock_guard lock(s_indicator_mutex);
		s_challenges.clear();
		s_progress.reset();
		s_trackers.clear();
	}
} // namespace rsx::overlays

#endif

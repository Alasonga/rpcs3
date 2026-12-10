#include "stdafx.h"
#include "overlay_message.h"
#include "overlay_trophy_notification.h"
#include "Emu/Cell/timers.hpp"

namespace rsx
{
	namespace overlays
	{
		static constexpr u16 icon_gap = 8;
		static constexpr f32 slide_duration_sec = 1.5f;
		static constexpr u16 title_font_size = 14;

		static constexpr s16 trophy_queue_x = 68;
		static constexpr s16 trophy_queue_y = 55;
		static constexpr s16 default_queue_x = 10;
		static constexpr s16 default_queue_y = 8;

		// The RSX thread writes this and the other overlays read it.
		static atomic_t<s16> s_top_right_height{default_queue_y};

		s16 get_message_top_right_height()
		{
			return s_top_right_height;
		}

		static u64 get_expiration_time(u64 duration)
		{
			if (duration == umax)
			{
				return duration;
			}

			return get_system_time() + duration;
		}

		template <typename T>
		message_item::message_item(const T& msg_id, u64 expiration, std::shared_ptr<atomic_t<u32>> refs, std::shared_ptr<overlay_element> icon, std::optional<color4f> trophy_bg)
		{
			if constexpr (std::is_same_v<T, localized_string_id>)
			{
				m_loc_id = msg_id;
			}
			else if constexpr (std::is_same_v<T, localized_string>)
			{
				m_loc_id = msg_id.id;
			}

			m_visible_duration = expiration;
			m_refs = std::move(refs);

			m_text.set_font(12);
			m_text.set_text(msg_id);
			m_text.set_padding(4, 8, 4, 8);
			m_text.auto_resize();
			m_text.back_color.a = 0.f;

			m_fade_in_animation.current = color4f(1.f, 1.f, 1.f, 0.f);
			m_fade_in_animation.end = color4f(1.0f);
			m_fade_in_animation.duration_sec = 1.f;
			m_fade_in_animation.active = true;

			m_fade_out_animation.current = color4f(1.f);
			m_fade_out_animation.end = color4f(1.f, 1.f, 1.f, 0.f);
			m_fade_out_animation.duration_sec = 1.f;
			m_fade_out_animation.active = false;

			m_trophy_style = trophy_bg.has_value();
			back_color = trophy_bg.value_or(color4f(0.25f, 0.25f, 0.25f, 0.85f));

			if (icon && m_trophy_style)
			{
				m_icon = icon;
				set_size(m_margin + m_icon->w + icon_gap + m_text.w + m_margin, m_margin + std::max(m_text.h, m_icon->h) + m_margin);
				m_slide_animation.duration_sec = slide_duration_sec;
				m_slide_animation.type = animation_type::ease_in_out_cubic;
			}
			else if (icon)
			{
				m_icon = icon;
				m_icon->set_pos(m_text.x + m_text.w + icon_gap, m_text.y);

				set_size(m_margin + m_text.w + m_icon->w + m_margin, m_margin + std::max(m_text.h, m_icon->h) + m_margin);
			}
			else
			{
				set_size(m_text.w + m_margin + m_margin, m_text.h + m_margin + m_margin);
			}
		}
		template message_item::message_item(const std::string& msg_id, u64, std::shared_ptr<atomic_t<u32>>, std::shared_ptr<overlay_element>, std::optional<color4f>);
		template message_item::message_item(const localized_string_id& msg_id, u64, std::shared_ptr<atomic_t<u32>>, std::shared_ptr<overlay_element>, std::optional<color4f>);
		template message_item::message_item(const localized_string& msg_id, u64, std::shared_ptr<atomic_t<u32>>, std::shared_ptr<overlay_element>, std::optional<color4f>);

		void message_item::reset_expiration()
		{
			m_expiration_time = get_expiration_time(m_visible_duration);
		}

		u64 message_item::get_expiration() const
		{
			// If reference counting is enabled and reached 0 consider it expired
			return m_refs && *m_refs == 0 ? 0 : m_expiration_time;
		}

		void message_item::ensure_expired()
		{
			// If reference counting is enabled and reached 0 consider it expired
			if (m_refs)
			{
				*m_refs = 0;
			}
		}

		bool message_item::id_matches(localized_string_id id) const
		{
			return m_loc_id == id;
		}

		bool message_item::text_matches(std::u32string_view text) const
		{
			return m_text.text == text;
		}

		void message_item::set_label_text(std::string_view text)
		{
			m_text.set_text(text);
			m_is_compiled = false;
		}

		void message_item::set_title_text(std::string_view text)
		{
			m_title.set_font(title_font_size, "Arial");
			m_title.set_text(text);
			m_title.set_padding(4, 8, 4, 2);
			m_title.auto_resize();
			m_title.back_color.a = 0.f;

			const u16 icon_w = m_icon ? static_cast<u16>(m_icon->w) + icon_gap : 0u;
			const u16 icon_h = m_icon ? static_cast<u16>(m_icon->h) : 0u;
			const u16 text_col_w = std::max(m_title.w, m_text.w);
			const u16 text_col_h = m_title.h + m_text.h;

			set_size(
				static_cast<u16>(m_margin + icon_w + text_col_w + m_margin),
				static_cast<u16>(m_margin + std::max(icon_h, text_col_h) + m_margin));

			m_is_compiled = false;
		}

		void message_item::set_pos(s16 _x, s16 _y)
		{
			rounded_rect::set_pos(_x, _y);

			const bool icon_left = m_icon && m_trophy_style;
			const s16 text_x = icon_left ? _x + m_margin + static_cast<s16>(m_icon->w) + icon_gap : _x + m_margin;

			if (icon_left)
				m_icon->set_pos(_x + m_margin, _y + m_margin);

			if (!m_title.text.empty())
			{
				m_title.set_pos(text_x, _y + m_margin);
				m_text.set_pos(text_x, _y + m_margin + static_cast<s16>(m_title.h));
			}
			else
			{
				m_text.set_pos(text_x, _y + m_margin);
			}

			if (m_icon && !m_trophy_style)
			{
				m_icon->set_pos(m_icon->x, m_text.y);
			}
		}

		compiled_resource& message_item::get_compiled()
		{
			if (!m_processed)
			{
				compiled_resources = {};
				return compiled_resources;
			}

			// Disable caching
			m_is_compiled = false;

			const f32 slide_x = m_slide_animation.active ? m_slide_animation.current.x : 0.f;

			rounded_rect::get_compiled();

			compiled_resource result;
			result.add(compiled_resources, slide_x, 0.f);
			if (!m_title.text.empty())
				result.add(m_title.get_compiled(), slide_x, 0.f);
			result.add(m_text.get_compiled(), slide_x, 0.f);
			if (m_icon)
				result.add(m_icon->get_compiled(), slide_x, 0.f);

			auto& current_animation = m_fade_in_animation.active
				? m_fade_in_animation
				: m_fade_out_animation;
			current_animation.apply(result);

			compiled_resources = std::move(result);
			return compiled_resources;
		}

		void message_item::update(usz index, u64 timestamp_us, s16 x_offset, s16 y_offset)
		{
			if (m_cur_pos != index || x != x_offset || y != y_offset)
			{
				m_cur_pos = index;
				set_pos(x_offset, y_offset);
			}

			if (!m_processed)
			{
				m_expiration_time = get_expiration_time(m_visible_duration);
				if (m_icon && m_trophy_style)
				{
					m_slide_animation.current = {-f32(x + w), 0.f, 0.f};
					m_slide_animation.end = {0.f, 0.f, 0.f};
					m_slide_animation.active = true;
				}
			}

			if (m_slide_animation.active)
			{
				m_slide_animation.update(timestamp_us);
			}
			else if (m_icon && m_trophy_style && !m_slide_out_started && timestamp_us + static_cast<u64>(m_slide_animation.duration_sec * 1'000'000) > get_expiration())
			{
				m_slide_out_started = true;
				m_slide_animation.end = {-f32(x + w), 0.f, 0.f};
				m_slide_animation.active = true;
				m_slide_animation.update(timestamp_us);
			}

			if (m_fade_in_animation.active)
			{
				// We are fading in.
				m_fade_in_animation.update(timestamp_us);
			}
			else if (timestamp_us + u64(m_fade_out_animation.duration_sec * 1'000'000) > get_expiration())
			{
				// We are fading out.

				// Only activate the animation if the message hasn't expired yet (prevents glitches afterwards).
				if (timestamp_us <= get_expiration())
				{
					m_fade_out_animation.active = true;
				}

				m_fade_out_animation.update(timestamp_us);
			}
			else if (m_fade_out_animation.active)
			{
				// We are fading out, but the expiration was extended.

				// Reset the fade in animation to the state of the fade out animation to prevent opacity pop.
				const f32 fade_out_progress = static_cast<f32>(m_fade_out_animation.get_remaining_duration_us(timestamp_us)) / static_cast<f32>(m_fade_out_animation.get_total_duration_us());
				const u64 fade_in_us_done = u64(fade_out_progress * m_fade_in_animation.get_total_duration_us());

				m_fade_in_animation.reset(timestamp_us - fade_in_us_done);
				m_fade_in_animation.active = true;
				m_fade_in_animation.update(timestamp_us);

				// Reset the fade out animation.
				m_fade_out_animation.reset();
			}

			m_processed = true;
		}

		void message::update_queue(std::deque<message_item>& vis_set, std::deque<message_item>& ready_set, message_pin_location origin)
		{
			const u64 cur_time = get_system_time();

			for (auto it = vis_set.begin(); it != vis_set.end();)
			{
				if (it->get_expiration() < cur_time)
				{
					// Enusre reference counter is updated on timeout
					it->ensure_expired();
					it = vis_set.erase(it);
				}
				else
				{
					it++;
				}
			}

			while (vis_set.size() < max_visible_items && !ready_set.empty())
			{
				vis_set.emplace_back(std::move(ready_set.front()));
				ready_set.pop_front();
			}

			if (vis_set.empty())
			{
				if (origin == message_pin_location::top_right)
					s_top_right_height.store(default_queue_y);
				return;
			}

			// Render reversed list. Oldest entries are furthest from the border
			constexpr u16 spacing = 4;
			const bool trophy_queue = origin == message_pin_location::top_left &&
				std::any_of(vis_set.begin(), vis_set.end(), [](const message_item& item) { return item.is_trophy_style(); });
			s16 x_offset = trophy_queue ? trophy_queue_x : default_queue_x;
			s16 y_offset = trophy_queue ? trophy_queue_y : default_queue_y;
			usz index = 0;

			for (auto it = vis_set.rbegin(); it != vis_set.rend(); ++it, ++index)
			{
				switch (origin)
				{
				case message_pin_location::bottom_right:
					y_offset += (spacing + it->h);
					it->update(index, cur_time, virtual_width - x_offset - it->w, virtual_height - y_offset);
					break;
				case message_pin_location::bottom_left:
					y_offset += (spacing + it->h);
					it->update(index, cur_time, x_offset, virtual_height - y_offset);
					break;
				case message_pin_location::top_right:
					it->update(index, cur_time, virtual_width - x_offset - it->w, y_offset);
					y_offset += (spacing + it->h);
					break;
				case message_pin_location::top_left:
				{
					const s16 actual_x = (trophy_queue && native_trophy_notification_active())
						? static_cast<s16>(virtual_width - x_offset - it->w)
						: x_offset;
					it->update(index, cur_time, actual_x, y_offset);
					y_offset += (spacing + it->h);
					break;
				}
				}
			}

			if (origin == message_pin_location::top_right)
				s_top_right_height.store(y_offset);
		}

		void message::update(u64 /*timestamp_us*/)
		{
			if (!visible)
			{
				return;
			}

			std::lock_guard lock(m_mutex_queue);

			update_queue(m_visible_items_bottom_right, m_ready_queue_bottom_right, message_pin_location::bottom_right);
			update_queue(m_visible_items_bottom_left, m_ready_queue_bottom_left, message_pin_location::bottom_left);
			update_queue(m_visible_items_top_right, m_ready_queue_top_right, message_pin_location::top_right);
			update_queue(m_visible_items_top_left, m_ready_queue_top_left, message_pin_location::top_left);

			visible = !m_visible_items_bottom_right.empty() || !m_visible_items_bottom_left.empty() ||
			          !m_visible_items_top_right.empty() || !m_visible_items_top_left.empty();
		}

		compiled_resource message::get_compiled()
		{
			if (!visible)
			{
				return {};
			}

			std::lock_guard lock(m_mutex_queue);

			compiled_resource cr{};

			for (auto& item : m_visible_items_bottom_right)
			{
				cr.add(item.get_compiled());
			}

			for (auto& item : m_visible_items_bottom_left)
			{
				cr.add(item.get_compiled());
			}

			for (auto& item : m_visible_items_top_right)
			{
				cr.add(item.get_compiled());
			}

			for (auto& item : m_visible_items_top_left)
			{
				cr.add(item.get_compiled());
			}

			return cr;
		}

		bool message::check_lists(message_pin_location location, std::function<bool(std::deque<message_item>& list)> check_list)
		{
			if (!check_list) return false;

			switch (location)
			{
			case message_pin_location::bottom_right:
				return check_list(m_ready_queue_bottom_right) || check_list(m_visible_items_bottom_right);
			case message_pin_location::bottom_left:
				return check_list(m_ready_queue_bottom_left) || check_list(m_visible_items_bottom_left);
			case message_pin_location::top_right:
				return check_list(m_ready_queue_top_right) || check_list(m_visible_items_top_right);
			case message_pin_location::top_left:
				return check_list(m_ready_queue_top_left) || check_list(m_visible_items_top_left);
			}

			return false;
		}

		bool message::message_exists(message_pin_location location, localized_string_id id, bool allow_refresh, bool /*compare_id*/)
		{
			const auto check_list = [&](std::deque<message_item>& list)
			{
				return std::any_of(list.begin(), list.end(), [&](message_item& item)
				{
					if (item.id_matches(id))
					{
						if (allow_refresh)
						{
							item.reset_expiration();
						}
						return true;
					}
					return false;
				});
			};

			return check_lists(location, check_list);
		}

		bool message::message_exists(message_pin_location location, std::string_view msg, bool allow_refresh, bool compare_id)
		{
			return message_exists(location, utf8_to_u32string(msg), allow_refresh, compare_id);
		}

		bool message::message_exists(message_pin_location location, std::u32string_view msg, bool allow_refresh, bool /*compare_id*/)
		{
			const auto check_list = [&](std::deque<message_item>& list)
			{
				return std::any_of(list.begin(), list.end(), [&](message_item& item)
				{
					if (item.text_matches(msg))
					{
						if (allow_refresh)
						{
							item.reset_expiration();
						}
						return true;
					}
					return false;
				});
			};

			return check_lists(location, check_list);
		}

		bool message::message_exists(message_pin_location location, const localized_string& container, bool allow_refresh, bool compare_id)
		{
			if (compare_id)
			{
				const auto check_list = [&](std::deque<message_item>& list)
				{
					return std::any_of(list.begin(), list.end(), [&](message_item& item)
					{
						if (item.id_matches(container.id))
						{
							if (allow_refresh)
							{
								item.set_label_text(container.str);
								item.reset_expiration();
							}
							return true;
						}
						return false;
					});
				};

				return check_lists(location, check_list);
			}

			return message_exists(location, utf8_to_u32string(container.str), allow_refresh, compare_id);
		}

		void refresh_message_queue()
		{
			if (auto manager = g_fxo->try_get<rsx::overlays::display_manager>())
			{
				if (auto msg_overlay = manager->get<rsx::overlays::message>())
				{
					msg_overlay->refresh();
				}
			}
		}

		std::deque<message_item>& message::ready_queue(message_pin_location location)
		{
			switch (location)
			{
			case message_pin_location::bottom_right: return m_ready_queue_bottom_right;
			case message_pin_location::bottom_left:  return m_ready_queue_bottom_left;
			case message_pin_location::top_right:    return m_ready_queue_top_right;
			case message_pin_location::top_left:     break;
			}

			return m_ready_queue_top_left;
		}

		void message::queue_mastery_message(
			std::string_view title_text,
			std::string_view body_text,
			u64 expiration,
			std::shared_ptr<atomic_t<u32>> refs,
			message_pin_location location,
			std::shared_ptr<overlay_element> icon,
			color4f bg_color)
		{
			std::lock_guard lock(m_mutex_queue);

			auto& queue = ready_queue(location);
			queue.emplace_back(std::string(body_text), expiration, std::move(refs), std::move(icon), bg_color);
			queue.back().set_title_text(title_text);

			visible = true;
			refresh();
		}

		void queue_mastery_message(
			std::string_view title_text,
			std::string_view body_text,
			u64 expiration,
			std::shared_ptr<atomic_t<u32>> refs,
			message_pin_location location,
			std::shared_ptr<overlay_element> icon,
			color4f bg_color)
		{
			if (auto manager = g_fxo->try_get<rsx::overlays::display_manager>())
			{
				auto msg_overlay = manager->get<rsx::overlays::message>();
				if (!msg_overlay)
				{
					msg_overlay = std::make_shared<rsx::overlays::message>();
					msg_overlay = manager->add(msg_overlay);
				}
				msg_overlay->queue_mastery_message(title_text, body_text, expiration, std::move(refs), location, std::move(icon), bg_color);
			}
		}

	} // namespace overlays
} // namespace rsx

#pragma once
#ifdef RPCS3_RA_ENABLED

#include "util/types.hpp"

struct rc_client_achievement_t;

namespace rsx::overlays
{
	void ra_challenge_show(const rc_client_achievement_t* achievement);
	void ra_challenge_hide(const rc_client_achievement_t* achievement);
	void ra_progress_show(const rc_client_achievement_t* achievement);
	void ra_progress_update(const rc_client_achievement_t* achievement);
	void ra_progress_hide();
	void ra_tracker_show(u32 id, const char* display);
	void ra_tracker_update(u32 id, const char* display);
	void ra_tracker_hide(u32 id);
	void ra_indicators_clear();
} // namespace rsx::overlays

#endif

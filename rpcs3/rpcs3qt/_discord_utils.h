#pragma once

#include <string>

namespace discord
{
	// Convenience function for initialization
	void initialize(const std::string& application_id = "424004941485572097");

	// Convenience function for shutdown
	void shutdown();

	// Convenience function for status updates. The default is set to idle.
	// A non-zero start_timestamp takes priority over reset_timer.
	void update_presence(const std::string& state = "", const std::string& details = "Idle", bool reset_timer = true, int64_t start_timestamp = 0, const std::string& large_image_key = {}, const std::string& large_image_text = {});
}

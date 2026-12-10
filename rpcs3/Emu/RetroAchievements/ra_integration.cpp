#include "stdafx.h"
#include "ra_internal.h"

#ifdef RPCS3_RA_ENABLED

namespace rpcs3::ra
{
#ifdef RC_CLIENT_SUPPORTS_RAINTEGRATION
	static void raintegration_event_handler(const rc_client_raintegration_event_t* event, rc_client_t* /*client*/)
	{
		switch (event->type)
		{
		case RC_CLIENT_RAINTEGRATION_EVENT_PAUSE:
			Emu.Pause();
			break;
		case RC_CLIENT_RAINTEGRATION_EVENT_HARDCORE_CHANGED:
		{
			const bool enabled = rc_client_get_hardcore_enabled(s_client) != 0;
			ra_log.notice("Hardcore mode changed: %s", enabled ? "enabled" : "disabled");
			g_cfg_ra.hardcore.set(enabled);
			g_cfg_ra.save();
			rsx::overlays::queue_message(std::string(enabled ? "Hardcore Mode enabled" : "Hardcore Mode disabled"), hardcore_changed_popup_us);
			break;
		}
		case RC_CLIENT_RAINTEGRATION_EVENT_MENU_CHANGED:
			// A login resets the DLL banks, so the game id has to be checked again.
			if (s_game_loaded)
				s_banks_game_id = UINT32_MAX;
			break;
		default:
			ra_log.warning("Unhandled RAIntegration event: %u", event->type);
			break;
		}
	}

	static void raintegration_write_memory(u32 address, u8* buffer, u32 num_bytes, rc_client_t* /*client*/)
	{
		vm::try_access(address, buffer, num_bytes, true);
	}

	static void raintegration_get_game_name(char* buffer, u32 buffer_size, rc_client_t* /*client*/)
	{
		const std::string& path = Emu.GetLastBoot();
		std::string filename = path.substr(path.find_last_of("/\\") + 1);
		const auto dot = filename.find_last_of('.');
		if (dot != std::string::npos)
			filename = filename.substr(0, dot);
		std::snprintf(buffer, buffer_size, "%s", filename.c_str());
	}

	static bool has_saved_login()
	{
		return !g_cfg_ra.username.get().empty() && !g_cfg_ra.token.get().empty();
	}

	static void login_with_saved_token()
	{
		if (has_saved_login())
			login_with_token(g_cfg_ra.username.get(), g_cfg_ra.token.get());
	}

	// The DLL does its own login, because begin_login_with_token fails with it loaded.
	static void login_through_dll()
	{
		using RA_AttemptLogin_t = void (*)(int);

		HMODULE hDLL = GetModuleHandleW(L"RA_Integration-x64.dll");
		if (!hDLL)
			return;

		auto fn_attempt_login = reinterpret_cast<RA_AttemptLogin_t>(GetProcAddress(hDLL, "_RA_AttemptLogin"));
		if (!fn_attempt_login)
		{
			ra_log.warning("_RA_AttemptLogin not found in DLL, falling back to token login");
			login_with_saved_token();
			return;
		}

		if (has_saved_login())
			fn_attempt_login(0);
	}

	static void raintegration_load_callback(int result, const char* error_message, rc_client_t* client, void* /*userdata*/)
	{
		switch (result)
		{
		case RC_OK:
			ra_log.notice("RAIntegration DLL loaded successfully");
			s_integration_loaded = true;
			rc_client_raintegration_set_write_memory_function(client, raintegration_write_memory);
			rc_client_raintegration_set_event_handler(client, raintegration_event_handler);
			rc_client_raintegration_set_get_game_name_function(client, raintegration_get_game_name);
			rc_client_raintegration_set_console_id(client, RC_CONSOLE_PLAYSTATION_3);
			login_through_dll();
			break;
		case RC_MISSING_VALUE:
			ra_log.notice("RAIntegration DLL not found - toolkit unavailable");
			login_with_saved_token();
			break;
		default:
			ra_log.error("RAIntegration DLL load failed: %s", error_message);
			rc_client_set_host(client, "");
			login_with_saved_token();
			break;
		}
	}

	void set_main_window(void* hwnd)
	{
		std::lock_guard lock(s_mutex);
		if (!s_client)
			return;
		s_main_hwnd = static_cast<HWND>(hwnd);
		rc_client_raintegration_update_main_window_handle(s_client, s_main_hwnd);
	}

	void load_integration(void* hwnd)
	{
		std::lock_guard lock(s_mutex);
		if (!s_client)
			return;
		s_main_hwnd = static_cast<HWND>(hwnd);

		wchar_t dll_dir[MAX_PATH];
		GetModuleFileNameW(nullptr, dll_dir, MAX_PATH);
		PathRemoveFileSpecW(dll_dir);

		rc_client_begin_load_raintegration(s_client,
			dll_dir,
			s_main_hwnd,
			"RPCS3",
			rpcs3::get_version().to_string().c_str(),
			raintegration_load_callback,
			nullptr);
	}

	std::vector<RAIntegrationMenuItem> get_menu_items()
	{
		std::lock_guard lock(s_mutex);
		if (!s_client)
			return {};
		const rc_client_raintegration_menu_t* menu = rc_client_raintegration_get_menu(s_client);
		if (!menu)
			return {};
		std::vector<RAIntegrationMenuItem> result;
		result.reserve(menu->num_items);
		for (u32 i = 0; i < menu->num_items; i++)
			result.push_back({menu->items[i].id, menu->items[i].label ? menu->items[i].label : "", menu->items[i].checked != 0, menu->items[i].enabled != 0});
		return result;
	}

	void activate_menu_item(u32 id)
	{
		rc_client_t* client;
		{
			std::lock_guard lock(s_mutex);
			if (!s_client)
				return;
			client = s_client;
		}
		if (s_dll_dialog_active.exchange(true))
			return;
		rc_client_raintegration_activate_menu_item(client, id);
		s_dll_dialog_active = false;
	}

	bool query_client_hardcore_state()
	{
		std::lock_guard lock(s_mutex);
		if (!s_client)
			return false;
		return rc_client_get_hardcore_enabled(s_client) != 0;
	}
#endif

	void cancel_hardcore_enable()
	{
		std::lock_guard lock(s_mutex);
		if (!s_client)
			return;
		rc_client_set_hardcore_enabled(s_client, 0);
		g_cfg_ra.hardcore.set(false);
		g_cfg_ra.save();
	}

	bool has_modifications()
	{
#ifdef RC_CLIENT_SUPPORTS_RAINTEGRATION
		std::lock_guard lock(s_mutex);
		if (!s_client)
			return false;
		return rc_client_raintegration_has_modifications(s_client) != 0;
#else
		return false;
#endif
	}
} // namespace rpcs3::ra

#endif

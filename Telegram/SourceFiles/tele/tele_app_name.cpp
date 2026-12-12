#include "tele/tele_app_name.h"

#include "lang/lang_keys.h"

namespace Tele {
namespace {

[[nodiscard]] bool NamesApp(ushort key) {
	static const auto keys = base::flat_set<ushort>{
		tr::lng_open_from_tray.base,
		tr::lng_quit_from_tray.base,
		tr::lng_tray_icon_text.base,
		tr::lng_error_start_minimized_passcoded.base,
		tr::lng_proxy_unsupported.base,
		tr::lng_bad_photo.base,
		tr::lng_bad_video.base,
		tr::lng_update_telegram.base,
		tr::lng_sure_save_language.base,
		tr::lng_settings_auto_start.base,
		tr::lng_settings_auto_start_disabled_uwp.base,
		tr::lng_settings_add_sendto.base,
		tr::lng_settings_use_winhello_about.base,
		tr::lng_settings_use_touchid_about.base,
		tr::lng_settings_use_applewatch_about.base,
		tr::lng_settings_use_systempwd_about.base,
		tr::lng_download_path_default_radio.base,
		tr::lng_local_storage_device_telegram.base,
		tr::lng_local_storage_device_usage.base,
		tr::lng_passcode_about.base,
		tr::lng_passcode_about2.base,
		tr::lng_passcode_about3.base,
		tr::lng_passcode_winhello_unlock.base,
		tr::lng_passcode_unlock_about.base,
		tr::lng_proxy_web_fallback.base,
		tr::lng_proxy_sponsor_about.base,
		tr::lng_message_unsupported.base,
		tr::lng_unsupported_message_text.base,
		tr::lng_unsupported_block_text.base,
		tr::lng_bot_share_location_unavailable.base,
		tr::lng_new_version_wrap.base,
		tr::lng_theme_editor_need_unlock.base,
		tr::lng_group_call_mac_access.base,
		tr::lng_group_call_mac_input.base,
		tr::lng_group_call_mac_accessibility.base,
		tr::lng_group_call_mac_screencast_access.base,
		tr::lng_group_call_mac_recording.base,
		tr::lng_no_mic_permission.base,
		tr::lng_passport_app_out_of_date.base,
		tr::lng_export_progress.base,
		tr::lng_outdated_soon.base,
		tr::lng_outdated_now.base,
		tr::lng_screen_reader_bar_text.base,
		tr::lng_screen_reader_confirm_text.base,
		tr::lng_stories_unsupported.base,
		tr::lng_mac_menu_show.base,
		tr::lng_terms_delete_warning.base,
	};
	return keys.contains(key);
}

[[nodiscard]] bool NamesServiceToo(ushort key) {
	return (key == tr::lng_terms_delete_warning.base);
}

} // namespace

QString AppName(ushort key, QString value) {
	if (!NamesApp(key)) {
		return value;
	}
	value.replace(u"Telegram Desktop"_q, u"tele"_q);
	if (!NamesServiceToo(key)) {
		value.replace(u"Telegram"_q, u"tele"_q);
	}
	return value;
}

} // namespace Tele

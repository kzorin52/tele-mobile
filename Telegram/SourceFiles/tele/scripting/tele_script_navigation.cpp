#include "tele/scripting/tele_script_navigation.h"

#include "core/application.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "main/main_app_config.h"
#include "main/main_session.h"
#include "settings/sections/settings_active_sessions.h"
#include "settings/sections/settings_advanced.h"
#include "settings/sections/settings_blocked_peers.h"
#include "settings/sections/settings_calls.h"
#include "settings/sections/settings_chat.h"
#include "settings/sections/settings_folders.h"
#include "settings/sections/settings_information.h"
#include "settings/sections/settings_main.h"
#include "settings/sections/settings_notifications.h"
#include "settings/sections/settings_premium.h"
#include "settings/sections/settings_privacy_security.h"
#include "settings/sections/settings_shortcuts.h"
#include "settings/settings_tele.h"
#include "tele/scripting/tele_script_manager.h"
#include "tele/scripting/tele_script_native.h"
#include "tele/tele_local_password.h"
#include "wallet/wallet_panel.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

namespace Tele::Scripting {
namespace {

using Opener = Fn<void(not_null<Window::SessionController*>)>;

struct Target {
	QString name;
	Opener open;
	bool money = false;
};

[[nodiscard]] Opener ShowSection(::Settings::Type type) {
	return [=](not_null<Window::SessionController*> window) {
		window->showSettings(type);
	};
}

[[nodiscard]] std::vector<Target> Targets() {
	using Factory = ::Settings::Type (*)();
	const auto sections = std::vector<std::pair<QString, Factory>>{
		{ u"main"_q, ::Settings::MainId },
		{ u"chat"_q, ::Settings::ChatId },
		{ u"notifications"_q, ::Settings::NotificationsId },
		{ u"privacy"_q, ::Settings::PrivacySecurityId },
		{ u"advanced"_q, ::Settings::AdvancedId },
		{ u"folders"_q, ::Settings::FoldersId },
		{ u"calls"_q, ::Settings::CallsId },
		{ u"information"_q, ::Settings::InformationId },
		{ u"premium"_q, ::Settings::PremiumId },
		{ u"sessions"_q, ::Settings::SessionsId },
		{ u"blocked"_q, ::Settings::BlockedPeersId },
		{ u"shortcuts"_q, ::Settings::ShortcutsId },
	};
	auto result = std::vector<Target>();
	for (const auto &[name, factory] : sections) {
		result.push_back({ name, ShowSection(factory()) });
	}
	for (const auto &[path, type] : ::Settings::TeleSettingsPaths()) {
		result.push_back({ path, ShowSection(type) });
	}
	result.push_back({
		u"money"_q,
		[](not_null<Window::SessionController*> window) {
			window->window().hideSettingsAndLayer();
			Wallet::ShowWallet(&window->session());
		},
		true,
	});
	result.push_back({
		u"scripts"_q,
		[](not_null<Window::SessionController*> window) {
			ShowScriptsManager(window);
		},
	});
	return result;
}

[[nodiscard]] bool MoneyLocked() {
	return LocalPasswordNeeded(LocalPasswordAction::SendingGrams);
}

[[nodiscard]] QStringList TargetNames() {
	auto result = QStringList();
	for (const auto &target : Targets()) {
		result.push_back(target.name);
	}
	return result;
}

} // namespace

JSValue OpenSettings(
		JSContext *ctx,
		not_null<Main::Session*> session,
		Window::SessionController *window,
		const std::string &name) {
	const auto targets = Targets();
	const auto wanted = FromStd(name);
	const auto i = ranges::find(targets, wanted, &Target::name);
	if (i == end(targets)) {
		return JS_ThrowTypeError(
			ctx,
			"tg.ui.openSettings: '%s' isn't a settings section, expected "
			"one of %s",
			name.c_str(),
			TargetNames().join(u", "_q).toUtf8().constData());
	} else if (Core::App().passcodeLocked()) {
		return ThrowTeleError(ctx, "forbidden", u"tele is locked"_q);
	} else if (i->money && !session->appConfig().walletAvailable()) {
		return ThrowTeleError(
			ctx,
			"unsupported",
			u"tg.ui.openSettings: Money is off"_q);
	} else if (i->money && MoneyLocked()) {
		return ThrowTeleError(ctx, "forbidden", u"Money is locked"_q);
	} else if (!window) {
		return ThrowTeleError(
			ctx,
			"unsupported",
			u"this account has no window"_q);
	}
	const auto weak = base::make_weak(window);
	const auto open = i->open;
	const auto money = i->money;
	crl::on_main(weak, [=] {
		const auto strong = weak.get();
		if (strong
			&& !Core::App().passcodeLocked()
			&& !(money
				&& (MoneyLocked()
					|| !strong->session().appConfig().walletAvailable()))) {
			open(strong);
		}
	});
	return JS_UNDEFINED;
}

void OpenTopic(
		not_null<Window::SessionController*> window,
		not_null<PeerData*> peer,
		MsgId topicId,
		MsgId messageId) {
	const auto forum = peer->forum();
	if (!forum) {
		return;
	} else if (const auto topic = forum->topicFor(topicId)) {
		window->showTopic(
			topic,
			messageId,
			Window::SectionShow(Window::SectionShow::Way::ClearStack));
		return;
	}
	const auto weak = base::make_weak(window);
	forum->requestTopic(topicId, [=] {
		const auto strong = weak.get();
		const auto forum = strong ? peer->forum() : nullptr;
		if (const auto topic = forum ? forum->topicFor(topicId) : nullptr) {
			strong->showTopic(
				topic,
				messageId,
				Window::SectionShow(Window::SectionShow::Way::ClearStack));
		}
	});
}

std::string NavigationTypings() {
	auto names = std::string();
	for (const auto &name : TargetNames()) {
		names += "\n    | '" + name.toStdString() + "'";
	}
	return "\ndeclare module 'tele' {\n  export type SettingsSection ="
		+ names
		+ "\n}\n";
}

} // namespace Tele::Scripting

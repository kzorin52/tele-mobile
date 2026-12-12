#include "tele/tele_new_settings.h"

#include "settings/settings_tele.h"
#include "tele/tele_options.h"
#include "tele/tele_settings_io.h"
#include "window/window_session_controller.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

namespace Tele {
namespace {

struct State {
	std::vector<QString> fresh;
	rpl::variable<bool> seen = false;
	bool started = false;
};

[[nodiscard]] State &Current() {
	static auto result = State();
	return result;
}

constexpr auto kTele10Settings = std::array{
	"tele-hide-stories",
	"tele-invisible-stories",
	"tele-ghost",
	"tele-ghost-in-menu",
	"tele-ghost-read",
	"tele-ghost-read-on-reply",
	"tele-ghost-typing",
	"tele-ghost-online",
	"tele-ghost-schedule",
	"tele-ghost-stories",
	"tele-button-payloads",
	"tele-auto-update",
	"tele-show-changelog",
	"tele-group-quick-replies",
	"tele-bubble-badges",
	"tele-lowercase",
	"tele-hide-sponsored",
	"tele-hide-proxy-sponsor",
	"tele-no-link-warning",
	"tele-clean-opened-links",
	"tele-clean-sent-links",
	"tele-hide-all-chats",
	"tele-jump-to-first",
	"tele-static-userpics-list",
	"tele-chat-list-no-reorder-animation",
	"tele-static-userpics-chats",
	"tele-hide-mentions-button",
	"tele-hide-reactions-button",
	"tele-emoji-panel-click",
	"tele-attach-menu-click",
	"tele-show-gift-ids",
	"tele-show-regular-gift-ids",
	"tele-seetg-button",
	"show-peer-id-below-about",
	"tele-peer-ids-without-spaces",
	"tele-bot-api-peer-ids",
	"tele-show-dc",
	"tele-merge-id-dc",
	"tele-message-id-menu",
	"tele-hide-ignored",
	"tele-message-seconds",
	"tele-edit-history",
	"tele-keep-deleted",
	"tele-deleted-icon",
	"tele-reveal-spoilers",
	"tele-keep-secret-media",
	"tele-screenshot-secret-media",
	"tele-view-as-tl",
	"tele-parallel-uploads",
	"tele-calcmula",
	"tele-calcmula-preview",
	"tele-copy-emoji-id",
	"tele-shot",
	"tele-server-usernames",
	"tele-sent-to-bottom",
	"tele-queue-behind-media",
	"tele-inline-without-via",
	"tele-no-rich-paste-prompt",
	"tele-punctual-scheduled",
	"tele-hd-photos",
	"tele-no-phone-in-header",
	"tele-nft-purchase-price",
	"tele-local-drafts",
	"tele-call-button",
	"tele-group-call-button",
	"tele-deleted-reply",
	"tele-link-previews",
	"tele-server-url",
	"tele-title",
	"tele-window-title",
	"tele-message-menu",
	"tele-link-rewrites",
	"tele-app-links",
	"tele-ghost-chats",
	"tele-ignored-users",
	"tele-username-aliases",
	"tele-local-names",
	"tele-chat-backgrounds",
	"tele-app-icon",
	"tele-tray-icon",
	"tele/interface",
	"tele/chats",
	"tele/privacy",
	"tele/profiles",
	"tele/bots",
	"tele/debug",
};

[[nodiscard]] bool UpdatedFromOlderTele() {
	return (ChangelogShown() > 0) || !ChangelogAccounts().isEmpty();
}

[[nodiscard]] std::vector<QString> CurrentIds() {
	auto result = SettingIds();
	for (const auto &id : ::Settings::TeleCategoryIds()) {
		result.push_back(id);
	}
	return result;
}

[[nodiscard]] base::flat_set<QString> ParseIds(const QJsonValue &value) {
	auto result = base::flat_set<QString>();
	for (const auto &id : value.toArray()) {
		if (id.isString()) {
			result.emplace(id.toString());
		}
	}
	return result;
}

[[nodiscard]] QJsonArray SerializeIds(const std::vector<QString> &ids) {
	auto result = QJsonArray();
	for (const auto &id : ids) {
		result.push_back(id);
	}
	return result;
}

void Write(const std::vector<QString> &fresh, bool seen) {
	auto object = QJsonObject();
	object.insert(u"known"_q, SerializeIds(CurrentIds()));
	object.insert(u"new"_q, SerializeIds(fresh));
	object.insert(u"seen"_q, seen);
	SetKnownSettings(QString::fromUtf8(
		QJsonDocument(object).toJson(QJsonDocument::Compact)));
}

} // namespace

void StartNewSettings() {
	auto &state = Current();
	if (state.started) {
		return;
	}
	state.started = true;
	const auto document = QJsonDocument::fromJson(KnownSettings().toUtf8());
	const auto object = document.object();
	if (!document.isObject() || !object.value(u"known"_q).isArray()) {
		if (UpdatedFromOlderTele()) {
			for (const auto &id : CurrentIds()) {
				const auto known = ranges::contains(
					kTele10Settings,
					id,
					[](const char *value) { return QString::fromLatin1(value); });
				if (!known) {
					state.fresh.push_back(id);
				}
			}
		}
		Write(state.fresh, false);
		return;
	}
	const auto known = ParseIds(object.value(u"known"_q));
	const auto previous = object.value(u"seen"_q).toBool()
		? base::flat_set<QString>()
		: ParseIds(object.value(u"new"_q));
	for (const auto &id : CurrentIds()) {
		if (!known.contains(id) || previous.contains(id)) {
			state.fresh.push_back(id);
		}
	}
	Write(state.fresh, false);
}

const std::vector<QString> &NewSettings() {
	StartNewSettings();
	return Current().fresh;
}

QString NewSettingsLink() {
	return u"tg://settings/tele/new"_q;
}

rpl::producer<bool> NewSettingsSeenValue() {
	return Current().seen.value();
}

void MarkNewSettingsSeen() {
	auto &state = Current();
	if (state.seen.current() || NewSettings().empty()) {
		return;
	}
	state.seen = true;
	Write(state.fresh, true);
}

void ShowWhatsNew(not_null<Window::SessionController*> controller) {
	controller->showSettings(::Settings::TeleNewSectionId());
}

} // namespace Tele

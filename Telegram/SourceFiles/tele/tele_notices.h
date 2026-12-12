#pragma once

#include "ui/text/text_entity.h"
#include "ui/toast/toast.h"

#include <source_location>

class UserData;

namespace Main {
class Session;
} // namespace Main

namespace Tele {

enum class NoticeKind : uchar {
	Limit,
	Server,
	Tele,
	Update,
	Crash,
	Online,
	Mention,
	Copy,
	Script,
	Money,
};

enum class NoticeTone : uchar {
	None,
	Info,
	Success,
	Warning,
	Critical,
};

struct NoticeButton {
	QString text;
	QString url;

	friend inline bool operator==(
		const NoticeButton &,
		const NoticeButton &) = default;
};

struct Notice {
	uint64 id = 0;
	NoticeKind kind = NoticeKind::Tele;
	NoticeTone tone = NoticeTone::None;
	TimeId date = 0;
	QString key;
	int rev = 0;
	QString title;
	TextWithEntities text;
	TextWithEntities value;
	std::vector<NoticeButton> buttons;
	QString photo;
	QSize photoSize;
	uint64 peer = 0;
	uint64 from = 0;
	int64 msg = 0;
	int64 topic = 0;
	uint64 source = 0;
	int64 sourceMsg = 0;
	std::optional<bool> reply;
	bool unread = true;
};

void SetupNotices(not_null<Main::Session*> session);

void Notify(not_null<Main::Session*> session, Notice notice);
[[nodiscard]] const Notice *FindNotice(
	not_null<Main::Session*> session,
	const QString &key);
[[nodiscard]] const std::vector<Notice> &Notices(
	not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<> NoticesChanges(
	not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<int> NoticesUnreadValue(
	not_null<Main::Session*> session);
void MarkNoticesRead(not_null<Main::Session*> session);
void MarkNoticeRead(not_null<Main::Session*> session, uint64 id);
void SetNoticeText(
	not_null<Main::Session*> session,
	uint64 id,
	TextWithEntities text);
void RemoveNotice(not_null<Main::Session*> session, uint64 id);
void ClearNotices(not_null<Main::Session*> session);
[[nodiscard]] QImage NoticePhoto(
	not_null<Main::Session*> session,
	const QString &photo);
void SaveNoticePhoto(
	not_null<Main::Session*> session,
	const QString &photo,
	const QByteArray &bytes);
[[nodiscard]] int ServerNoticeRev(
	not_null<Main::Session*> session,
	const QString &id);
void SetServerNoticeRev(
	not_null<Main::Session*> session,
	const QString &id,
	int rev);
[[nodiscard]] bool ServerNoticeToasted(
	not_null<Main::Session*> session,
	const QString &id);
void SetServerNoticeToasted(
	not_null<Main::Session*> session,
	const QString &id);

void NoteCrashReportSent(const QByteArray &result, bool freeze);
void NoteCameOnline(not_null<UserData*> user);

void LogTeleToast(
	Main::Session *session,
	const QString &title,
	const TextWithEntities &text,
	std::source_location where);
void LogCopiedToast(
	Main::Session *session,
	const QString &title,
	const TextWithEntities &text,
	TextWithEntities copied,
	std::source_location where);

[[nodiscard]] inline Main::Session *TeleToastSession(
		Main::Session &session) {
	return &session;
}

[[nodiscard]] inline Main::Session *TeleToastSession(
		not_null<Main::Session*> session) {
	return session;
}

template <typename Target>
[[nodiscard]] Main::Session *TeleToastSessionOf(const Target &target) {
	if constexpr (requires { TeleToastSession(target->session()); }) {
		return TeleToastSession(target->session());
	} else {
		return nullptr;
	}
}

template <typename Target>
decltype(auto) ShowTeleToast(
		const Target &target,
		Ui::Toast::Config &&config,
		std::source_location where = std::source_location::current()) {
	LogTeleToast(
		TeleToastSessionOf(target),
		config.title,
		config.text,
		where);
	if constexpr (requires { target->showToast(std::move(config)); }) {
		return target->showToast(std::move(config));
	} else {
		return Ui::Toast::Show(target, std::move(config));
	}
}

template <typename Target>
decltype(auto) ShowTeleToast(
		const Target &target,
		TextWithEntities &&text,
		crl::time duration = 0,
		std::source_location where = std::source_location::current()) {
	LogTeleToast(TeleToastSessionOf(target), QString(), text, where);
	if constexpr (requires { target->showToast(std::move(text), duration); }) {
		return target->showToast(std::move(text), duration);
	} else {
		return Ui::Toast::Show(target, Ui::Toast::Config{
			.text = std::move(text),
			.duration = duration ? duration : Ui::Toast::kDefaultDuration,
		});
	}
}

template <typename Target>
decltype(auto) ShowTeleToast(
		const Target &target,
		const QString &text,
		crl::time duration = 0,
		std::source_location where = std::source_location::current()) {
	LogTeleToast(
		TeleToastSessionOf(target),
		QString(),
		TextWithEntities{ text },
		where);
	if constexpr (requires { target->showToast(text, duration); }) {
		return target->showToast(text, duration);
	} else {
		return Ui::Toast::Show(target, text);
	}
}

template <typename Target>
decltype(auto) ShowCopiedToast(
		const Target &target,
		Ui::Toast::Config &&config,
		TextWithEntities copied,
		std::source_location where = std::source_location::current()) {
	LogCopiedToast(
		TeleToastSessionOf(target),
		config.title,
		config.text,
		std::move(copied),
		where);
	if constexpr (requires { target->showToast(std::move(config)); }) {
		return target->showToast(std::move(config));
	} else {
		return Ui::Toast::Show(target, std::move(config));
	}
}

template <typename Target>
decltype(auto) ShowCopiedToast(
		const Target &target,
		const QString &text,
		TextWithEntities copied,
		std::source_location where = std::source_location::current()) {
	return ShowCopiedToast(
		target,
		Ui::Toast::Config{ .text = { text } },
		std::move(copied),
		where);
}

} // namespace Tele

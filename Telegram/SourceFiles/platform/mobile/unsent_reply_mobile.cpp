/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/unsent_reply_mobile.h"

#include "base/random.h"
#include "core/application.h"
#include "tele/tele_lowercase.h"

namespace Platform {
namespace {

constexpr auto kWarnDelay = 20 * crl::time(1000);

[[nodiscard]] bool Locked() {
	return Core::IsAppLaunched() && Core::App().passcodeLocked();
}

} // namespace

void KeepTypedText(MobileNotifications::Response &response) {
	using Type = MobileNotifications::Response::Type;
	if (response.type == Type::Reply) {
		response.tag = QString::number(base::RandomValue<uint64>());
		WarnReplyNotSent(response, Locked() ? 0 : kWarnDelay);
	} else if (response.type == Type::Open && !response.text.isEmpty()) {
		WarnReplyNotSent(response, kWarnDelay, true);
	}
}

void WarnReplyNotSent(
		const MobileNotifications::Response &response,
		crl::time delay,
		bool quiet) {
	MobileNotifications::Show({
		.id = response.id,
		.title = u"tele"_q,
		.text = Locked()
			? Tele::Lower(u"Your reply was not sent, because tele is "
				"locked with a passcode. Open the chat to send it."_q)
			: Tele::Lower(u"Your reply has not been sent yet. "
				"Open the chat to check it."_q),
		.tag = response.tag,
		.draft = response.text,
		.delay = delay,
		.quiet = quiet,
	});
}

} // namespace Platform

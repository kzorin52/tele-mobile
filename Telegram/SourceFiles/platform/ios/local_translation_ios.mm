/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_local_translation.h"

#ifndef TDESKTOP_DISABLE_SWIFT6
#include "translate_provider_ios_swift_bridge.h"
#endif // !TDESKTOP_DISABLE_SWIFT6

#include <TargetConditionals.h>

namespace Platform::LocalTranslation {

#ifndef TDESKTOP_DISABLE_SWIFT6

bool IsAvailable() {
	return !TARGET_OS_SIMULATOR;
}

void Translate(
		const QString &text,
		const QString &toLanguageCode,
		Fn<void(std::optional<QString>)> done) {
	using Done = Fn<void(std::optional<QString>)>;
	TranslateProviderIosSwiftTranslate(
		text.toUtf8().constData(),
		toLanguageCode.toUtf8().constData(),
		new Done(std::move(done)),
		[](void *context, const char *translatedTextUtf8) {
			const auto done = std::unique_ptr<Done>(
				static_cast<Done*>(context));
			const auto result = translatedTextUtf8
				? std::make_optional(QString::fromUtf8(translatedTextUtf8))
				: std::nullopt;
			crl::on_main([=, done = std::move(*done)] {
				done(result);
			});
		});
}

#else // !TDESKTOP_DISABLE_SWIFT6

bool IsAvailable() {
	return false;
}

void Translate(
		const QString &text,
		const QString &toLanguageCode,
		Fn<void(std::optional<QString>)> done) {
	done(std::nullopt);
}

#endif // !TDESKTOP_DISABLE_SWIFT6

} // namespace Platform::LocalTranslation

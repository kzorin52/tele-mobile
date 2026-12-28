/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Platform::LocalTranslation {

[[nodiscard]] bool IsAvailable();
void Translate(
	const QString &text,
	const QString &toLanguageCode,
	Fn<void(std::optional<QString>)> done);

} // namespace Platform::LocalTranslation

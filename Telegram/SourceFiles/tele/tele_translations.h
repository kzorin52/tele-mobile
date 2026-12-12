#pragma once

namespace Tele {

[[nodiscard]] QString Translate(const QString &text);
[[nodiscard]] QString Plural(
	const QString &one,
	const QString &other,
	int64 count);
[[nodiscard]] QStringList UiLanguages();

} // namespace Tele

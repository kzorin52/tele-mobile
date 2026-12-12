#pragma once

namespace Tele {

[[nodiscard]] bool QuickViewSupports(const QString &fileName);
[[nodiscard]] std::optional<QByteArray> QuickViewMarkdown(
	const QString &fileName,
	const QByteArray &bytes);

} // namespace Tele

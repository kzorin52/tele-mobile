#pragma once

namespace Tele::Scripting {

[[nodiscard]] std::optional<QString> ScriptWindowTitle();
[[nodiscard]] rpl::producer<> ScriptWindowTitleChanges();
void SetScriptWindowTitle(const void *owner, std::optional<QString> title);

[[nodiscard]] std::optional<int> ScriptBadge();
[[nodiscard]] rpl::producer<> ScriptBadgeChanges();
void SetScriptBadge(const void *owner, std::optional<int> badge);

[[nodiscard]] QString ScriptColorText(const QColor &color);
[[nodiscard]] std::optional<QColor> ParseScriptColor(const QString &text);

[[nodiscard]] std::optional<QColor> PaletteColor(const QString &name);
[[nodiscard]] QString SetScriptColors(
	const void *owner,
	const std::vector<std::pair<QString, QColor>> &colors);
void RemoveScriptColors(const void *owner);

void RemoveScriptAppOverrides(const void *owner);

} // namespace Tele::Scripting

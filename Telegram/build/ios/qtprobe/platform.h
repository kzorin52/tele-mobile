#pragma once

#include <QtCore/QString>

[[nodiscard]] size_t MainStackSize();
[[nodiscard]] QString NativeState();
[[nodiscard]] QString PasteboardState();
[[nodiscard]] bool SaveScreen(const QString &path);

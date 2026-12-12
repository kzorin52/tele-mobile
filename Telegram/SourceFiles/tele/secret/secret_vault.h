#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include <array>

namespace Main {
class Session;
} // namespace Main

namespace Tele::Secret::Vault {

struct Store {
	std::array<uchar, 32> key = { { 0 } };
	QByteArray aad;
	QString path;
	bool valid = false;
};

[[nodiscard]] Store Prepare(not_null<Main::Session*> session);
[[nodiscard]] bool Write(const Store &store, const QByteArray &plain);
[[nodiscard]] bool Read(const Store &store, QByteArray &plain);
void Remove(const Store &store);

[[nodiscard]] QString FileName(int chatId, int64 randomId);
[[nodiscard]] bool WriteFile(
	const Store &store,
	const QString &name,
	const QByteArray &plain);
[[nodiscard]] bool ReadFile(
	const Store &store,
	const QString &name,
	QByteArray &plain);
void RemoveFile(const Store &store, const QString &name);

} // namespace Tele::Secret::Vault

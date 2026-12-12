#pragma once

#include "base/timer.h"

#include <map>

namespace Main {
class Session;
} // namespace Main

namespace MTP {
class AuthKey;
using AuthKeyPtr = std::shared_ptr<AuthKey>;
} // namespace MTP

namespace Tele::Scripting {

class ScriptStorage final {
public:
	explicit ScriptStorage(Fn<void()> changed);

	[[nodiscard]] const QByteArray *find(const QString &key) const;
	[[nodiscard]] bool set(const QString &key, QByteArray value);
	bool remove(const QString &key);
	void clear();
	[[nodiscard]] QStringList keys() const;
	[[nodiscard]] qint64 size() const;
	[[nodiscard]] const std::map<QString, QByteArray> &values() const;
	void load(std::map<QString, QByteArray> values);

private:
	[[nodiscard]] static qint64 SizeOf(
		const QString &key,
		const QByteArray &value);

	const Fn<void()> _changed;
	std::map<QString, QByteArray> _values;
	qint64 _size = 0;

};

class StorageStore final {
public:
	explicit StorageStore(Main::Session *session);
	~StorageStore();

	[[nodiscard]] not_null<ScriptStorage*> storage(const QString &id);

private:
	[[nodiscard]] QString directory() const;
	[[nodiscard]] MTP::AuthKeyPtr key() const;
	[[nodiscard]] quint64 owner() const;
	[[nodiscard]] QString fileName() const;
	void read();
	void write();

	Main::Session *const _session = nullptr;
	std::map<QString, ScriptStorage> _scripts;
	base::Timer _saveTimer;
	bool _dirty = false;

};

inline constexpr auto kStorageQuota = qint64(16 * 1024 * 1024);

[[nodiscard]] MTP::AuthKeyPtr AppLocalKey();

} // namespace Tele::Scripting

#pragma once

#include "base/basic_types.h"

#include <QtCore/QByteArray>

namespace Tele::Secret {

inline constexpr auto kKeySize = 256;

[[nodiscard]] QByteArray RandomBytes(int size);
[[nodiscard]] int64 RandomId();

[[nodiscard]] int64 KeyFingerprint(const QByteArray &key);
[[nodiscard]] QByteArray PadKey(const QByteArray &key);
[[nodiscard]] QByteArray KeyVisualHash(const QByteArray &key);
[[nodiscard]] int64 PacketFingerprint(const QByteArray &packet);

[[nodiscard]] QByteArray EncryptPacket(
	const QByteArray &key,
	bool creator,
	const QByteArray &object);
[[nodiscard]] bool DecryptPacket(
	const QByteArray &key,
	bool creator,
	const QByteArray &packet,
	QByteArray &object);

inline constexpr auto kFileKeySize = 32;

[[nodiscard]] int32 FileFingerprint(
	const QByteArray &key,
	const QByteArray &iv);
[[nodiscard]] QByteArray EncryptFile(
	const QByteArray &plain,
	const QByteArray &key,
	const QByteArray &iv);
[[nodiscard]] bool DecryptFile(
	const QByteArray &encrypted,
	const QByteArray &key,
	const QByteArray &iv,
	int64 size,
	QByteArray &plain);
[[nodiscard]] QByteArray Md5Hex(const QByteArray &data);

} // namespace Tele::Secret

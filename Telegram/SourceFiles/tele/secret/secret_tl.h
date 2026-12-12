#pragma once

#include "base/basic_types.h"

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include <cstring>

namespace Tele::Secret {

inline constexpr auto kLayer = 101;
inline constexpr auto kMinLayer = 73;

inline constexpr uint32 kVector = 0x1cb5c415U;
inline constexpr uint32 kDecryptedMessageLayer = 0x1be31789U;
inline constexpr uint32 kDecryptedMessage = 0x91cc4674U;
inline constexpr uint32 kDecryptedMessage46 = 0x36b091deU;
inline constexpr uint32 kDecryptedMessage23 = 0x204d3878U;
inline constexpr uint32 kDecryptedMessage8 = 0x1f814f1fU;
inline constexpr uint32 kDecryptedMessageService = 0x73164160U;
inline constexpr uint32 kDecryptedMessageService8 = 0xaa48327dU;
inline constexpr uint32 kActionSetMessageTTL = 0xa1733aecU;
inline constexpr uint32 kActionReadMessages = 0x0c4f40beU;
inline constexpr uint32 kActionDeleteMessages = 0x65614304U;
inline constexpr uint32 kActionScreenshotMessages = 0x8ac1f475U;
inline constexpr uint32 kActionFlushHistory = 0x6719e45cU;
inline constexpr uint32 kActionResend = 0x511110b0U;
inline constexpr uint32 kActionNotifyLayer = 0xf3048883U;
inline constexpr uint32 kActionTyping = 0xccb27641U;
inline constexpr uint32 kActionRequestKey = 0xf3c9611bU;
inline constexpr uint32 kActionAcceptKey = 0x6fe1735bU;
inline constexpr uint32 kActionAbortKey = 0xdd05ec6bU;
inline constexpr uint32 kActionCommitKey = 0xec2e0b9bU;
inline constexpr uint32 kActionNoop = 0xa82fdd63U;

class Writer final {
public:
	void writeInt(int32 value) {
		write(&value, sizeof(value));
	}
	void writeUInt(uint32 value) {
		write(&value, sizeof(value));
	}
	void writeLong(int64 value) {
		write(&value, sizeof(value));
	}
	void writeDouble(float64 value) {
		write(&value, sizeof(value));
	}
	void writeBytes(const QByteArray &value) {
		const auto size = int(value.size());
		auto header = 1;
		if (size < 254) {
			_data.append(char(size));
		} else {
			_data.append(char(254));
			_data.append(char(size & 0xFF));
			_data.append(char((size >> 8) & 0xFF));
			_data.append(char((size >> 16) & 0xFF));
			header = 4;
		}
		_data.append(value);
		for (auto written = header + size; written % 4; ++written) {
			_data.append(char(0));
		}
	}
	void writeString(const QString &value) {
		writeBytes(value.toUtf8());
	}
	void writeRaw(const QByteArray &value) {
		_data.append(value);
	}
	[[nodiscard]] const QByteArray &data() const {
		return _data;
	}

private:
	void write(const void *data, int size) {
		_data.append(static_cast<const char*>(data), size);
	}

	QByteArray _data;

};

class Reader final {
public:
	explicit Reader(const QByteArray &data)
	: _data(data) {
	}

	[[nodiscard]] bool failed() const {
		return _failed;
	}
	[[nodiscard]] int left() const {
		return int(_data.size()) - _position;
	}
	[[nodiscard]] int32 readInt() {
		auto result = int32();
		read(&result, sizeof(result));
		return result;
	}
	[[nodiscard]] uint32 readUInt() {
		auto result = uint32();
		read(&result, sizeof(result));
		return result;
	}
	[[nodiscard]] int64 readLong() {
		auto result = int64();
		read(&result, sizeof(result));
		return result;
	}
	[[nodiscard]] float64 readDouble() {
		auto result = float64();
		read(&result, sizeof(result));
		return result;
	}
	[[nodiscard]] QByteArray readBytes() {
		if (left() < 1) {
			_failed = true;
			return QByteArray();
		}
		auto length = int(uchar(_data[_position++]));
		auto header = 1;
		if (length == 254) {
			if (left() < 3) {
				_failed = true;
				return QByteArray();
			}
			length = int(uchar(_data[_position]))
				| (int(uchar(_data[_position + 1])) << 8)
				| (int(uchar(_data[_position + 2])) << 16);
			_position += 3;
			header = 4;
		} else if (length == 255) {
			_failed = true;
			return QByteArray();
		}
		if (left() < length) {
			_failed = true;
			return QByteArray();
		}
		const auto result = _data.mid(_position, length);
		_position += length;
		const auto padding = (4 - ((header + length) % 4)) % 4;
		if (left() < padding) {
			_failed = true;
			return result;
		}
		_position += padding;
		return result;
	}
	[[nodiscard]] QString readString() {
		return QString::fromUtf8(readBytes());
	}

private:
	void read(void *to, int size) {
		if (_failed || left() < size) {
			_failed = true;
			return;
		}
		std::memcpy(to, _data.constData() + _position, size);
		_position += size;
	}

	const QByteArray &_data;
	int _position = 0;
	bool _failed = false;

};

} // namespace Tele::Secret

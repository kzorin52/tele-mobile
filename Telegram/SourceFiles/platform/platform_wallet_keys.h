/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "wallet/wallet_key_protection.h"

namespace Platform::WalletKeys {

struct Sealed {
	QByteArray payload;
	Wallet::ProtectionError error = Wallet::ProtectionError::Unavailable;
};

struct Opened {
	Wallet::SecureBytes secret;
	Wallet::ProtectionError error = Wallet::ProtectionError::Unavailable;
};

[[nodiscard]] bool DeviceLockEnabled();
[[nodiscard]] QString DeviceLockName();

void Seal(Wallet::SecureBytes secret, Fn<void(Sealed)> done);
void Open(
	const QByteArray &payload,
	const QString &reason,
	Fn<void(Opened)> done);
void Forget(const QByteArray &payload);

void CopySecret(const QString &text, crl::time lifetime);

} // namespace Platform::WalletKeys

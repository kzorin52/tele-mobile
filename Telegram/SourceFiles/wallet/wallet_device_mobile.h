/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

namespace Main {
class SessionShow;
} // namespace Main

namespace Ui {
class GenericBox;
class VerticalLayout;
} // namespace Ui

namespace Wallet {

void RegisterDeviceLockProtection();

[[nodiscard]] QString RememberKeyText();
[[nodiscard]] QString OpenKeyWarningText();
[[nodiscard]] QString KeyUnavailableText(const QString &provider);

void ProtectSecretBox(
	not_null<Ui::GenericBox*> box,
	std::shared_ptr<Main::SessionShow> show);

void AddScanQrRow(
	not_null<Ui::VerticalLayout*> container,
	std::shared_ptr<Main::SessionShow> show,
	rpl::producer<bool> hidden,
	Fn<void(QString)> scanned,
	Fn<void()> close);

} // namespace Wallet

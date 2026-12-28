/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "wallet/wallet_device_mobile.h"

#include "base/random.h"
#include "core/application.h"
#include "core/core_screenshot_protection.h"
#include "core/file_utilities.h"
#include "core/local_url_handlers.h"
#include "main/session/session_show.h"
#include "main/main_session.h"
#include "platform/mobile/lifecycle_mobile.h"
#include "platform/platform_qr_code.h"
#include "platform/platform_wallet_keys.h"
#include "settings/settings_common.h"
#include "tele/tele_lowercase.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "wallet/wallet_key_protection.h"
#include "wallet/wallet_vault.h"

#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Wallet {
namespace {

constexpr auto kCaptureToastDuration = 8 * crl::time(1000);

namespace Keys = Platform::WalletKeys;

class DeviceLockProtection final : public ProtectionProvider {
public:
	[[nodiscard]] VaultKind kind() const override;
	[[nodiscard]] rpl::producer<bool> available() const override;
	[[nodiscard]] rpl::producer<QString> title() const override;
	[[nodiscard]] rpl::producer<QString> description() const override;
	[[nodiscard]] rpl::producer<QString> label() const override;

	void enroll(
		not_null<Storage::Account*> local,
		Fn<void(ProtectionEnrollResult)> done) override;
	void unwrap(
		not_null<Storage::Account*> local,
		VaultWrap wrap,
		Fn<void(ProtectionUnwrapResult)> done) override;
	void remove(
		not_null<Storage::Account*> local,
		VaultWrap wrap,
		Fn<void(ProtectionError)> done) override;

};

VaultKind DeviceLockProtection::kind() const {
	return VaultKind::DeviceLock;
}

rpl::producer<bool> DeviceLockProtection::available() const {
	return rpl::single(Keys::DeviceLockEnabled());
}

rpl::producer<QString> DeviceLockProtection::title() const {
	const auto name = Keys::DeviceLockName();
	return rpl::single(name.isEmpty()
		? Tele::Lower(u"Ask for phone passcode"_q)
		: Tele::Lower(u"Ask for %1"_q).arg(name));
}

rpl::producer<QString> DeviceLockProtection::description() const {
	const auto name = Keys::DeviceLockName();
	return rpl::single(name.isEmpty()
		? Tele::Lower(u"Confirm all spending with your phone's passcode."_q)
		: Tele::Lower(u"Confirm all spending with %1 or your phone's "
			"passcode."_q).arg(name));
}

rpl::producer<QString> DeviceLockProtection::label() const {
	const auto name = Keys::DeviceLockName();
	return rpl::single(name.isEmpty()
		? Tele::Lower(u"your phone's passcode"_q)
		: name);
}

void DeviceLockProtection::enroll(
		not_null<Storage::Account*> local,
		Fn<void(ProtectionEnrollResult)> done) {
	auto secret = SecureBytes(kVaultKeySize);
	base::RandomFill(secret.span());
	const auto wrapKey = std::make_shared<SecureBytes>(secret.copy());
	Keys::Seal(std::move(secret), [=](Keys::Sealed sealed) {
		if (sealed.error != ProtectionError::None) {
			done({ .error = sealed.error });
			return;
		}
		auto salt = QByteArray(kVaultSaltSize, Qt::Uninitialized);
		base::RandomFill(salt.data(), salt.size());
		done({
			.wrap = VaultPreparedWrap{
				.wrap = VaultWrap{
					.kind = VaultKind::DeviceLock,
					.salt = std::move(salt),
					.openSecret = std::move(sealed.payload),
				},
				.wrapKey = std::move(*wrapKey),
			},
			.error = ProtectionError::None,
		});
	});
}

void DeviceLockProtection::unwrap(
		not_null<Storage::Account*> local,
		VaultWrap wrap,
		Fn<void(ProtectionUnwrapResult)> done) {
	const auto payload = wrap.openSecret;
	const auto reason = Tele::Lower(u"Unlock your wallet key"_q);
	Keys::Open(payload, reason, [
		wrap = std::move(wrap),
		done = std::move(done)
	](Keys::Opened opened) {
		if (opened.error != ProtectionError::None) {
			done({ .error = opened.error });
			return;
		}
		auto key = UnwrapVaultKey(wrap, opened.secret);
		const auto error = key
			? ProtectionError::None
			: ProtectionError::Corrupt;
		done({ .key = std::move(key), .error = error });
	});
}

void DeviceLockProtection::remove(
		not_null<Storage::Account*> local,
		VaultWrap wrap,
		Fn<void(ProtectionError)> done) {
	Keys::Forget(wrap.openSecret);
	crl::on_main([done = std::move(done)] {
		done(ProtectionError::None);
	});
}

void ScanQrCode(
		std::shared_ptr<Main::SessionShow> show,
		Fn<void(QString)> done) {
	const auto finish = crl::guard(&show->session(), [=](QString text) {
		if (!show->valid()) {
			return;
		} else if (text.isEmpty()) {
			show->showToast(
				Tele::Lower(u"There is no QR code in this picture."_q));
		} else {
			done(text);
		}
	});
	FileDialog::GetOpenPath(
		show->toastParent().get(),
		QString(),
		FileDialog::ImagesFilter(),
		[=](FileDialog::OpenResult &&result) {
			if (result.paths.isEmpty()) {
				return;
			}
			crl::async([=, path = result.paths.front()] {
				crl::on_main([=, text = Platform::ReadQrCode(path)] {
					finish(text.trimmed());
				});
			});
		});
}

void HideWhileRecorded(not_null<Ui::VerticalLayout*> content) {
	const auto cover = Ui::CreateChild<Ui::RpWidget>(content.get());
	cover->paintRequest() | rpl::on_next([=](QRect clip) {
		auto p = QPainter(cover);
		p.fillRect(clip, st::boxBg);
		p.setPen(st::windowSubTextFg);
		p.setFont(st::normalFont);
		p.drawText(
			cover->visibleRegion().boundingRect().marginsRemoved(
				st::boxRowPadding + st::boxPadding),
			int(Qt::AlignCenter) | Qt::TextWordWrap,
			Tele::Lower(u"Your screen is being recorded or mirrored. "
				"Stop it to continue here."_q));
	}, cover->lifetime());
	content->sizeValue() | rpl::on_next([=](QSize size) {
		cover->setGeometry(QRect(QPoint(), size));
		cover->raise();
	}, cover->lifetime());
	Platform::ScreenRecordedValue() | rpl::on_next([=](bool recorded) {
		cover->setVisible(recorded);
		content->setDisabled(recorded);
	}, cover->lifetime());
}

} // namespace

void RegisterDeviceLockProtection() {
	RegisterProtectionProvider(std::make_unique<DeviceLockProtection>());
}

QString RememberKeyText() {
	return Tele::Lower(u"Don't ask for up to 15 minutes"_q);
}

QString OpenKeyWarningText() {
	return Tele::Lower(u"Anyone who gets hold of your unlocked phone will be "
		"able to steal your wallet's funds.\n\nYou can change this later "
		"from Passcode Lock in the wallet menu."_q);
}

QString KeyUnavailableText(const QString &provider) {
	return Tele::Lower(u"Your wallet key on this phone is protected by %1, "
		"which can't be used right now. Close tele in the app switcher and "
		"open it again, or restore the wallet from Telegram's encrypted "
		"backup or with your recovery phrase."_q).arg(provider);
}

void ProtectSecretBox(
		not_null<Ui::GenericBox*> box,
		std::shared_ptr<Main::SessionShow> show) {
	if (!show->valid()) {
		return;
	}
	Core::App().screenshotProtection().addContentReason(
		show->toastParent()->window(),
		rpl::single(true),
		box->lifetime());
	Platform::WatchScreenshots([=] {
		crl::on_main(box, [=] {
			show->showToast(
				Tele::Lower(u"Anyone who sees this screenshot can take your "
					"money. Delete it from your photos."_q),
				kCaptureToastDuration);
		});
	}, box->lifetime());
	HideWhileRecorded(box->verticalLayout());
}

void AddScanQrRow(
		not_null<Ui::VerticalLayout*> container,
		std::shared_ptr<Main::SessionShow> show,
		rpl::producer<bool> hidden,
		Fn<void(QString)> scanned,
		Fn<void()> close) {
	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)));
	const auto button = Settings::AddButtonWithIcon(
		wrap->entity(),
		rpl::single(Tele::Lower(u"Scan QR code"_q)),
		st::settingsButton,
		{ &st::menuIconQrCode });
	const auto handle = crl::guard(button, [=](QString text) {
		const auto local = Core::TryConvertUrlToLocal(text);
		if (local.startsWith(u"tg://sendgrams?startapp=tonconnect"_q)) {
			close();
			Core::App().openLocalUrl(local, {});
		} else {
			scanned(text);
		}
	});
	button->setClickedCallback([=] {
		ScanQrCode(show, handle);
	});
	wrap->toggleOn(
		std::move(hidden) | rpl::map(!rpl::mappers::_1),
		anim::type::instant);
}

} // namespace Wallet

#pragma once

#include "ui/text/text_entity.h"

namespace Main {
class Session;
class SessionShow;
} // namespace Main

namespace Ui {
class GenericBox;
class SettingsSlider;
class VerticalLayout;
template <typename Widget>
class SlideWrap;
} // namespace Ui

namespace Wallet {
struct PhraseIdentity;
} // namespace Wallet

namespace Tele {

[[nodiscard]] bool IsWalletKeySecret(const std::vector<QString> &words);
[[nodiscard]] std::vector<QString> WalletKeyWords(const QString &text);
[[nodiscard]] std::optional<Wallet::PhraseIdentity> WalletKeyIdentity(
	const std::vector<QString> &words);

void NoteWalletSecret(
	not_null<Main::Session*> session,
	const QString &address,
	const QByteArray &anchor,
	const std::vector<QString> &words);
[[nodiscard]] bool IsKeyWallet(not_null<Main::Session*> session);
[[nodiscard]] bool IsUnrotatedKeyWallet(not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<bool> IsKeyWalletValue(
	not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<bool> WalletReplaceKeyShown(
	not_null<Main::Session*> session);
[[nodiscard]] QString WalletReplaceKeyLabel();
[[nodiscard]] bool TakeWalletReplaceKeyOffer(
	not_null<Main::Session*> session);
void FillWalletReplaceKeyOffer(
	not_null<Ui::GenericBox*> box,
	Fn<void()> replace);

[[nodiscard]] Qt::InputMethodHints WalletSecretInputHints();

struct WalletKeyImport {
	Fn<bool()> active;
	Fn<bool(int section)> select;
	Fn<void(
		Fn<void(std::vector<QString>)> ready,
		Fn<void(QString)> fail)> prepare;
	Fn<bool(const QString &text, bool check)> paste;
	Fn<bool()> focus;
};
[[nodiscard]] WalletKeyImport AddWalletKeyImport(
	not_null<Ui::GenericBox*> box,
	not_null<Main::Session*> session,
	not_null<Ui::SlideWrap<Ui::VerticalLayout>*> words,
	not_null<Ui::SettingsSlider*> toggle,
	std::vector<QString> sections,
	Fn<void()> submit,
	Fn<void()> changed);
[[nodiscard]] QString WalletRecoverErrorText(const QString &error);

[[nodiscard]] rpl::producer<QString> WalletKeyTitle(
	const std::vector<QString> &words);
[[nodiscard]] rpl::producer<TextWithEntities> WalletKeyText(
	const std::vector<QString> &words);
bool AddWalletKeyPhrase(
	not_null<Ui::GenericBox*> box,
	std::shared_ptr<Main::SessionShow> show,
	const std::vector<QString> &words,
	Fn<void(const std::vector<QString> &)> grid);
void AddWalletCopyWords(
	not_null<Ui::GenericBox*> box,
	const std::vector<QString> &words);
[[nodiscard]] std::vector<QString> WalletQuizWords(
	std::vector<QString> words);

[[nodiscard]] rpl::producer<QString> WalletRevealLabel(
	not_null<Main::Session*> session,
	rpl::producer<QString> label);
[[nodiscard]] TextWithEntities WalletKeyRotationText(
	not_null<Main::Session*> session,
	TextWithEntities text);
[[nodiscard]] rpl::producer<QString> WalletRotationTitle(
	not_null<Main::Session*> session,
	rpl::producer<QString> title);
[[nodiscard]] rpl::producer<QString> WalletBackupAbout(
	not_null<Main::Session*> session,
	rpl::producer<QString> text);
[[nodiscard]] QString WalletKeyBackupText();

} // namespace Tele

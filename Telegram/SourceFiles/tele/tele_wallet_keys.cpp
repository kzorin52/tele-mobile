#include "tele/tele_wallet_keys.h"

#include "base/call_delayed.h"
#include "base/platform/base_platform_info.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "platform/platform_wallet_keys.h"
#include "storage/storage_account.h"
#include "tele/scripting/tele_script_widgets.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_wallet_address.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/discrete_sliders.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "wallet/wallet_address.h"
#include "wallet/wallet_content.h"
#include "wallet/wallet_session.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_wallet.h"
#include "styles/style_widgets.h"

#include "wallet_engine.hpp"

#include <QtCore/QMimeData>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

namespace Tele {
namespace {

const auto kMarkerKey = u"tele/private-key-wallets"_q;
constexpr auto kKeySize = 32;
constexpr auto kHalfWords = 12;
constexpr auto kQuizWords = 3;
constexpr auto kClipboardClearDelay = crl::time(60000);

struct MarkerEntry {
	QByteArray anchor;
	bool offered = false;
};

struct Marker {
	base::flat_map<QString, MarkerEntry> wallets;
	rpl::event_stream<> changes;
};

base::flat_map<not_null<Main::Session*>, std::unique_ptr<Marker>> Markers;

[[nodiscard]] Marker &MarkerFor(not_null<Main::Session*> session) {
	auto i = Markers.find(session);
	if (i == end(Markers)) {
		auto marker = std::make_unique<Marker>();
		using State = Storage::WalletEngineValue::State;
		const auto value = session->local().readWalletEngineValue(
			kMarkerKey);
		if (value.state == State::Read) {
			const auto lines = QString::fromUtf8(value.bytes).split(
				QChar('\n'),
				Qt::SkipEmptyParts);
			for (const auto &line : lines) {
				const auto parts = line.split(QChar(' '));
				if (parts.size() == 3) {
					marker->wallets.emplace(parts[0], MarkerEntry{
						.anchor = QByteArray::fromHex(parts[1].toLatin1()),
						.offered = (parts[2] == u"1"_q),
					});
				}
			}
		}
		i = Markers.emplace(session, std::move(marker)).first;
		session->lifetime().add([=] {
			Markers.remove(session);
		});
	}
	return *i->second;
}

void WriteMarker(not_null<Main::Session*> session, Marker &marker) {
	auto list = QStringList();
	for (const auto &[address, entry] : marker.wallets) {
		list.push_back(address
			+ QChar(' ')
			+ QString::fromLatin1(entry.anchor.toHex())
			+ QChar(' ')
			+ (entry.offered ? u"1"_q : u"0"_q));
	}
	if (!session->local().writeWalletEngineValue(
			kMarkerKey,
			list.join(QChar('\n')).toUtf8())) {
		LOG(("Wallet Error: tele private key marker write failed."));
	}
	marker.changes.fire({});
}

[[nodiscard]] const MarkerEntry *CurrentEntry(
		not_null<Main::Session*> session) {
	const auto address = session->wallet().address();
	if (!address) {
		return nullptr;
	}
	const auto &wallets = MarkerFor(session).wallets;
	const auto i = wallets.find(Wallet::CanonicalAddress(*address));
	return (i != end(wallets)) ? &i->second : nullptr;
}

[[nodiscard]] std::string JoinWords(const std::vector<QString> &words) {
	return QStringList(words.begin(), words.end()).join(
		QChar(' ')).toStdString();
}

[[nodiscard]] std::vector<QString> Tokens(const std::vector<QString> &words) {
	return WalletKeyWords(QStringList(words.begin(), words.end()).join(
		QChar(' ')));
}

[[nodiscard]] QByteArray KeyBytes(const std::vector<uint8_t> &key) {
	return QByteArray(
		reinterpret_cast<const char*>(key.data()),
		int(key.size()));
}

[[nodiscard]] QString KeyAddress(const std::vector<QString> &words) {
	if (!IsWalletKeySecret(words)) {
		return QString();
	}
	try {
		return QString::fromStdString(wallet_engine::private_key_address(
			JoinWords(words),
			wallet_engine::Network::kMainnet));
	} catch (...) {
		return QString();
	}
}

struct KeyInput {
	std::vector<QString> words;
	QString address;
	QString recover;
};

[[nodiscard]] KeyInput ParseKeyInput(const QString &text) {
	auto result = KeyInput{ .words = WalletKeyWords(text) };
	if (IsWalletKeySecret(result.words)) {
		result.address = KeyAddress(result.words);
		return result;
	}
	const auto tokens = text.simplified().split(
		QChar(' '),
		Qt::SkipEmptyParts);
	if (tokens.size() != kHalfWords + 1) {
		return {};
	}
	auto address = QString();
	auto words = std::vector<QString>();
	for (const auto &token : tokens) {
		if (Wallet::IsWordlistWord(token)) {
			words.push_back(token.toLower());
		} else if (address.isEmpty() && Wallet::ParseAddress(token)) {
			address = token;
		} else {
			return {};
		}
	}
	if (address.isEmpty() || words.size() != kHalfWords) {
		return {};
	}
	return { .words = std::move(words), .address = address, .recover = address };
}

[[nodiscard]] style::font MonoFont(int size) {
	return style::font(
		size,
		style::FontFlag::Monospace,
		st::normalFont->family());
}

[[nodiscard]] const style::InputField &KeyFieldStyle() {
	static const auto result = [] {
		auto copy = st::walletCommentField;
		copy.style.font = MonoFont(st::normalFont->size());
		return copy;
	}();
	return result;
}

[[nodiscard]] const style::FlatLabel &KeyLabelStyle() {
	static const auto result = [] {
		auto copy = st::walletPhraseTextLabel;
		copy.style.font = MonoFont(st::normalFont->size());
		return copy;
	}();
	return result;
}

[[nodiscard]] const style::FlatLabel &OldKeyLabelStyle() {
	static const auto result = [] {
		auto copy = st::walletPhraseIntroTextLabel;
		copy.style.font = MonoFont(st::normalFont->size() - 2);
		return copy;
	}();
	return result;
}

[[nodiscard]] not_null<Ui::LinkButton*> AddLink(
		not_null<Ui::VerticalLayout*> container,
		const QString &text) {
	return container->add(
		object_ptr<Ui::LinkButton>(container, Lower(text)),
		st::walletPhraseTextMargin,
		style::al_top);
}

void AddGreyLine(
		not_null<Ui::VerticalLayout*> container,
		rpl::producer<QString> text) {
	container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			std::move(text),
			st::walletPhraseIntroTextLabel),
		st::walletPhraseTextMargin,
		style::al_top);
}

not_null<Ui::FlatLabel*> AddAddress(
		not_null<Ui::VerticalLayout*> container,
		std::shared_ptr<Ui::Show> show,
		rpl::producer<QString> address) {
	const auto current = std::make_shared<QString>();
	const auto result = container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			std::move(address) | rpl::map([=](const QString &value) {
				*current = value;
				return WalletAddressText(value);
			}),
			st::walletDetailsAddressLabel),
		st::boxRowPadding,
		style::al_top);
	SetupWalletAddressColors(result);
	const auto copy = Ui::CreateChild<Ui::AbstractButton>(result);
	result->sizeValue() | rpl::on_next([=](QSize size) {
		copy->resize(size);
	}, copy->lifetime());
	copy->setClickedCallback([=] {
		if (!current->isEmpty()) {
			Wallet::CopyTextCallback(
				show,
				*current,
				tr::lng_gift_unique_address_copied(tr::now))();
		}
	});
	return result;
}

void CopySecret(const QString &text) {
	if constexpr (Platform::IsMobile()) {
		Platform::WalletKeys::CopySecret(text, kClipboardClearDelay);
		return;
	}
	const auto windows = [](const char *name) {
		return u"application/x-qt-windows-mime;value=\"%1\""_q.arg(
			QString::fromLatin1(name));
	};
	auto data = std::make_unique<QMimeData>();
	data->setText(text);
	data->setData(
		windows("ExcludeClipboardContentFromMonitorProcessing"),
		QByteArray(1, '\0'));
	data->setData(
		windows("CanIncludeInClipboardHistory"),
		QByteArray(4, '\0'));
	data->setData(
		windows("CanUploadToCloudClipboard"),
		QByteArray(4, '\0'));
	data->setData(u"x-kde-passwordManagerHint"_q, "secret");
	QGuiApplication::clipboard()->setMimeData(data.release());
	base::call_delayed(kClipboardClearDelay, qApp, [=] {
		const auto clipboard = QGuiApplication::clipboard();
		if (clipboard->text() == text) {
			clipboard->clear();
		}
	});
}

void AddCopy(
		not_null<Ui::VerticalLayout*> container,
		std::shared_ptr<Main::SessionShow> show,
		const QString &key) {
	AddLink(container, u"Copy Key"_q)->setClickedCallback([=] {
		CopySecret(key);
		show->showToast(tr::lng_text_copied(tr::now));
	});
}

} // namespace

bool IsWalletKeySecret(const std::vector<QString> &words) {
	if (words.empty()) {
		return false;
	}
	auto list = std::vector<std::string>();
	list.reserve(words.size());
	for (const auto &word : words) {
		list.push_back(word.trimmed().toStdString());
	}
	try {
		return wallet_engine::detect_private_key(list);
	} catch (...) {
		return false;
	}
}

std::vector<QString> WalletKeyWords(const QString &text) {
	const auto list = text.simplified().split(
		QChar(' '),
		Qt::SkipEmptyParts);
	auto result = std::vector<QString>();
	result.reserve(list.size());
	for (const auto &word : list) {
		result.push_back(result.empty() ? word : word.toLower());
	}
	return result;
}

std::optional<Wallet::PhraseIdentity> WalletKeyIdentity(
		const std::vector<QString> &words) {
	const auto tokens = Tokens(words);
	if (tokens.empty()) {
		return std::nullopt;
	}
	try {
		const auto anchor = KeyBytes(wallet_engine::private_key_public_key(
			JoinWords(tokens)));
		if (anchor.size() != kKeySize) {
			return std::nullopt;
		}
		auto result = Wallet::PhraseIdentity{
			.anchor = anchor,
			.signing = anchor,
		};
		if (tokens.size() > 1) {
			const auto half = std::vector<QString>(
				tokens.begin() + 1,
				tokens.end());
			result.signing = KeyBytes(
				wallet_engine::rotation_mnemonic_public_key(
					JoinWords(half)));
			if (result.signing.size() != kKeySize) {
				return std::nullopt;
			}
		}
		return result;
	} catch (...) {
		return std::nullopt;
	}
}

void NoteWalletSecret(
		not_null<Main::Session*> session,
		const QString &address,
		const QByteArray &anchor,
		const std::vector<QString> &words) {
	const auto canonical = Wallet::CanonicalAddress(address);
	if (canonical.isEmpty()) {
		return;
	}
	auto &marker = MarkerFor(session);
	if (!IsWalletKeySecret(words)) {
		if (marker.wallets.remove(canonical)) {
			WriteMarker(session, marker);
		}
		return;
	} else if (anchor.size() != kKeySize) {
		return;
	}
	auto &entry = marker.wallets[canonical];
	if (entry.anchor == anchor) {
		return;
	}
	entry.anchor = anchor;
	WriteMarker(session, marker);
}

bool IsKeyWallet(not_null<Main::Session*> session) {
	return CurrentEntry(session) != nullptr;
}

bool IsUnrotatedKeyWallet(not_null<Main::Session*> session) {
	const auto entry = CurrentEntry(session);
	return entry && (entry->anchor == session->wallet().publicKey());
}

rpl::producer<bool> IsKeyWalletValue(not_null<Main::Session*> session) {
	return rpl::single(
		rpl::empty
	) | rpl::then(rpl::merge(
		MarkerFor(session).changes.events(),
		session->wallet().transferWalletIdentityChanges(),
		session->wallet().presenceValue() | rpl::to_empty
	)) | rpl::map([=] {
		return IsKeyWallet(session);
	}) | rpl::distinct_until_changed();
}

[[nodiscard]] rpl::producer<bool> IsUnrotatedKeyWalletValue(
		not_null<Main::Session*> session) {
	return rpl::single(
		rpl::empty
	) | rpl::then(rpl::merge(
		MarkerFor(session).changes.events(),
		session->wallet().transferWalletIdentityChanges(),
		session->wallet().presenceValue() | rpl::to_empty,
		session->wallet().capabilitiesValue() | rpl::to_empty
	)) | rpl::map([=] {
		return IsUnrotatedKeyWallet(session);
	}) | rpl::distinct_until_changed();
}

rpl::producer<bool> WalletReplaceKeyShown(
		not_null<Main::Session*> session) {
	return rpl::combine(
		WalletPrivateKeysValue(),
		IsUnrotatedKeyWalletValue(session)
	) | rpl::map(rpl::mappers::_1 && rpl::mappers::_2);
}

QString WalletReplaceKeyLabel() {
	return Lower(u"Replace the Key with 12 Words"_q);
}

bool TakeWalletReplaceKeyOffer(not_null<Main::Session*> session) {
	if (!WalletPrivateKeys() || !IsUnrotatedKeyWallet(session)) {
		return false;
	}
	const auto address = session->wallet().address();
	auto &marker = MarkerFor(session);
	const auto i = marker.wallets.find(Wallet::CanonicalAddress(*address));
	if (i == end(marker.wallets) || i->second.offered) {
		return false;
	}
	i->second.offered = true;
	WriteMarker(session, marker);
	return true;
}

void FillWalletReplaceKeyOffer(
		not_null<Ui::GenericBox*> box,
		Fn<void()> replace) {
	box->setTitle(rpl::single(Lower(u"Replace the key with 12 words?"_q)));
	box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		Lower(u"Keys from generators may have been seen by others. "
			"After this the long key stops working, and your address "
			"and 12 new words restore the wallet."_q),
		st::boxLabel));
	box->addButton(rpl::single(Lower(u"Replace"_q)), [=] {
		replace();
	});
	box->addButton(rpl::single(Lower(u"Later"_q)), [=] {
		box->closeBox();
	});
}

Qt::InputMethodHints WalletSecretInputHints() {
	return Qt::ImhLatinOnly
		| Qt::ImhNoAutoUppercase
		| Qt::ImhNoPredictiveText
		| Qt::ImhSensitiveData
		| (Platform::IsMobile() ? Qt::ImhHiddenText : Qt::ImhNone);
}

WalletKeyImport AddWalletKeyImport(
		not_null<Ui::GenericBox*> box,
		not_null<Main::Session*> session,
		not_null<Ui::SlideWrap<Ui::VerticalLayout>*> words,
		not_null<Ui::SettingsSlider*> toggle,
		std::vector<QString> sections,
		Fn<void()> submit,
		Fn<void()> changed) {
	Scripting::FenceFromScripts(box);
	struct State {
		rpl::variable<bool> active = false;
		rpl::variable<QString> address;
		rpl::variable<QString> status;
		int wordSection = 0;
	};
	const auto state = box->lifetime().make_state<State>();
	const auto keySection = int(sections.size());

	const auto keyWrap = box->verticalLayout()->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			box->verticalLayout(),
			object_ptr<Ui::VerticalLayout>(box->verticalLayout())),
		style::margins(),
		style::al_justify);
	const auto inner = keyWrap->entity();
	const auto field = inner->add(
		object_ptr<Ui::InputField>(
			inner,
			KeyFieldStyle(),
			Ui::InputField::Mode::MultiLine,
			rpl::single(Lower(u"Private key, or address and 12 words"_q))),
		st::walletImportFieldMargin);
	field->setSubmitSettings(Ui::InputField::SubmitSettings::Enter);
	if constexpr (Platform::IsMobile()) {
		field->setInputMethodHints(WalletSecretInputHints());
	}
	AddGreyLine(inner, rpl::single(Lower(u"Only this key can restore "
		"this wallet; Telegram backup doesn't keep it."_q)));
	const auto preview = inner->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			inner,
			object_ptr<Ui::VerticalLayout>(inner)),
		style::margins(),
		style::al_justify);
	AddGreyLine(preview->entity(), rpl::single(Lower(u"Wallet address"_q)));
	AddAddress(preview->entity(), box->uiShow(), state->address.value());
	preview->toggleOn(state->address.value() | rpl::map([](
			const QString &value) {
		return !value.isEmpty();
	}), anim::type::instant);
	const auto status = inner->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			inner,
			object_ptr<Ui::VerticalLayout>(inner)),
		style::margins(),
		style::al_justify);
	AddGreyLine(status->entity(), state->status.value());
	status->toggleOn(state->status.value() | rpl::map([](
			const QString &value) {
		return !value.isEmpty();
	}), anim::type::instant);
	keyWrap->hide(anim::type::instant);

	const auto focusField = [=] {
		crl::on_main(field, [=] {
			field->setFocus();
			field->setCursorPosition(field->getLastText().size());
		});
	};
	const auto switchTo = [=](bool key) {
		if (state->active.current() == key) {
			return;
		}
		state->active = key;
		words->toggle(!key, anim::type::instant);
		keyWrap->toggle(key, anim::type::instant);
		if (changed) {
			changed();
		}
		if (key) {
			focusField();
		}
	};
	WalletPrivateKeysValue(
	) | rpl::on_next([=](bool on) {
		auto list = sections;
		if (on) {
			list.push_back(Lower(u"Private Key"_q));
		}
		toggle->setSections(list);
		if (!on && state->active.current()) {
			switchTo(false);
			toggle->setActiveSectionFast(state->wordSection);
		}
	}, keyWrap->lifetime());

	field->changes() | rpl::on_next([=] {
		state->address = ParseKeyInput(field->getLastText()).address;
		if (changed) {
			changed();
		}
	}, field->lifetime());
	field->submits() | rpl::on_next([=] {
		if (submit) {
			submit();
		}
	}, field->lifetime());
	field->lifetime().add([weak = base::make_weak(session)] {
		if (const auto strong = weak.get()) {
			strong->wallet().cancelRotatedSecretRecovery();
		}
	});

	const auto prepare = [=](
			Fn<void(std::vector<QString>)> ready,
			Fn<void(QString)> fail) {
		auto input = ParseKeyInput(field->getLastText());
		if (input.address.isEmpty()) {
			fail(Lower(u"This isn't a private key or an address "
				"with 12 words."_q));
			return;
		} else if (input.recover.isEmpty()) {
			ready(std::move(input.words));
			return;
		}
		state->status = Lower(u"Searching the wallet's history…"_q);
		session->wallet().recoverRotatedSecret(
			input.recover,
			std::move(input.words),
			crl::guard(field, [=](const QString &phrase) {
				state->status = QString();
				auto list = WalletKeyWords(phrase);
				if (IsWalletKeySecret(list)) {
					ready(std::move(list));
				} else {
					fail(WalletRecoverErrorText(QString()));
				}
			}),
			crl::guard(field, [=](const QString &error) {
				state->status = QString();
				fail(WalletRecoverErrorText(error));
			}));
	};

	return {
		.active = [=] {
			return state->active.current() && WalletPrivateKeys();
		},
		.select = [=](int section) {
			if (section == keySection && WalletPrivateKeys()) {
				switchTo(true);
				return true;
			}
			state->wordSection = section;
			switchTo(false);
			return false;
		},
		.prepare = prepare,
		.paste = [=](const QString &text, bool check) {
			if (!WalletPrivateKeys()
				|| ParseKeyInput(text).address.isEmpty()) {
				return false;
			} else if (!check) {
				field->setText(text.trimmed());
				field->forceProcessContentsChanges();
				switchTo(true);
				toggle->setActiveSection(keySection);
				focusField();
			}
			return true;
		},
		.focus = [=] {
			if (!state->active.current()) {
				return false;
			}
			field->setFocusFast();
			return true;
		},
	};
}

QString WalletRecoverErrorText(const QString &error) {
	return Lower((error == u"RECOVER_INVALID_WORDS"_q)
		? u"These aren't 12 valid words."_q
		: (error == u"RECOVER_BUSY"_q)
		? u"The wallet's history is still being searched."_q
		: (error == u"RECOVER_NOT_FOUND"_q)
		? u"Couldn't find a key change to these words in this wallet's "
			"history. Try again later."_q
		: (error == u"RECOVER_MISMATCH"_q)
		? u"These aren't the newest 12 words of this wallet."_q
		: u"Couldn't search the wallet's history."_q);
}

rpl::producer<QString> WalletKeyTitle(const std::vector<QString> &words) {
	return (Tokens(words).size() > 1)
		? tr::lng_wallet_phrase_title()
		: rpl::single(Lower(u"Your Private Key"_q));
}

rpl::producer<TextWithEntities> WalletKeyText(
		const std::vector<QString> &words) {
	return rpl::single(TextWithEntities{ Lower((Tokens(words).size() > 1)
		? u"Your wallet address and these 12 words restore the wallet."_q
		: u"Only this key restores the wallet. Keep it secret."_q) });
}

bool AddWalletKeyPhrase(
		not_null<Ui::GenericBox*> box,
		std::shared_ptr<Main::SessionShow> show,
		const std::vector<QString> &words,
		Fn<void(const std::vector<QString> &)> grid) {
	Scripting::FenceFromScripts(box);
	if (!IsWalletKeySecret(words)) {
		return false;
	}
	const auto tokens = Tokens(words);
	const auto key = tokens.front();
	const auto container = box->verticalLayout();
	if (tokens.size() == 1) {
		const auto label = box->addRow(
			object_ptr<Ui::FlatLabel>(box, key, KeyLabelStyle()),
			st::walletPhraseTextMargin,
			style::al_top);
		label->setTryMakeSimilarLines(true);
		AddCopy(container, show, key);
		return true;
	}
	if (grid) {
		grid(std::vector<QString>(tokens.begin() + 1, tokens.end()));
	}
	AddGreyLine(container, rpl::single(Lower(u"Wallet address"_q)));
	AddAddress(container, show, rpl::single(KeyAddress({ key })));
	AddGreyLine(
		container,
		rpl::single(Lower(u"Original key, not needed to restore"_q)));
	const auto label = box->addRow(
		object_ptr<Ui::FlatLabel>(box, key, OldKeyLabelStyle()),
		st::walletPhraseTextMargin,
		style::al_top);
	label->setTryMakeSimilarLines(true);
	AddCopy(container, show, key);
	return true;
}

void AddWalletCopyWords(
		not_null<Ui::GenericBox*> box,
		const std::vector<QString> &words) {
	Scripting::FenceFromScripts(box);
	const auto container = box->verticalLayout();
	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)),
		style::margins(),
		style::al_justify);
	const auto text = QStringList(words.begin(), words.end()).join(
		QChar(' '));
	const auto show = box->uiShow();
	AddLink(wrap->entity(), u"Copy Words"_q)->setClickedCallback([=] {
		CopySecret(text);
		show->showToast(tr::lng_text_copied(tr::now));
	});
	wrap->toggleOn(WalletCopyWordsValue(), anim::type::instant);
}

std::vector<QString> WalletQuizWords(std::vector<QString> words) {
	if (words.size() > kQuizWords && IsWalletKeySecret(words)) {
		words.erase(words.begin());
	}
	return words;
}

rpl::producer<QString> WalletRevealLabel(
		not_null<Main::Session*> session,
		rpl::producer<QString> label) {
	return rpl::combine(
		IsUnrotatedKeyWalletValue(session),
		std::move(label)
	) | rpl::map([](bool key, const QString &label) {
		return key ? Lower(u"Show Private Key"_q) : label;
	});
}

TextWithEntities WalletKeyRotationText(
		not_null<Main::Session*> session,
		TextWithEntities text) {
	return IsUnrotatedKeyWallet(session)
		? TextWithEntities{ Lower(u"The long key stops working. Your "
			"address and the 12 new words restore the wallet."_q) }
		: std::move(text);
}

rpl::producer<QString> WalletRotationTitle(
		not_null<Main::Session*> session,
		rpl::producer<QString> title) {
	return rpl::combine(
		IsUnrotatedKeyWalletValue(session),
		std::move(title)
	) | rpl::map([](bool key, const QString &title) {
		return key ? WalletReplaceKeyLabel() : title;
	});
}

rpl::producer<QString> WalletBackupAbout(
		not_null<Main::Session*> session,
		rpl::producer<QString> text) {
	return rpl::combine(
		IsKeyWalletValue(session),
		std::move(text)
	) | rpl::map([](bool key, const QString &text) {
		return key ? WalletKeyBackupText() : text;
	});
}

QString WalletKeyBackupText() {
	return Lower(u"Telegram backup keeps only secret words; "
		"save your key yourself."_q);
}

} // namespace Tele

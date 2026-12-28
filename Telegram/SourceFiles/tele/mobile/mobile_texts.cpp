#include "tele/mobile/mobile_texts.h"

#include "base/flat_map.h"
#include "base/platform/base_platform_info.h"
#include "platform/platform_wallet_keys.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "tele/mobile/mobile_mode.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_translations.h"

namespace Tele::Mobile {
namespace {

[[nodiscard]] QString Instead(const QString &phone, const QString &upstream) {
	const auto &lang = Lang::GetInstance();
	const auto id = lang.id();
	const auto english = Lang::DefaultLanguageId();
	return (id.isEmpty()
		|| id == english
		|| lang.baseId() == english
		|| Translate(phone) != phone)
		? Lower(phone)
		: upstream;
}

[[nodiscard]] rpl::producer<QString> InsteadValue(
		const QString &phone,
		rpl::producer<QString> upstream) {
	return std::move(upstream) | rpl::map([=](const QString &text) {
		return Instead(phone, text);
	});
}

[[nodiscard]] rpl::producer<QString> NamedLock(
		const QString &named,
		const QString &unnamed,
		rpl::producer<QString> upstream) {
#ifdef DESKTOP_APP_MOBILE
	const auto name = ::Platform::WalletKeys::DeviceLockName();
#else // DESKTOP_APP_MOBILE
	const auto name = QString();
#endif // DESKTOP_APP_MOBILE
	return InsteadValue(
		name.isEmpty() ? unnamed : named,
		std::move(upstream)
	) | rpl::map([=](const QString &text) {
		return name.isEmpty() ? text : QString(text).replace(u"%1"_q, name);
	});
}

} // namespace

QString PhoneText(const QString &text) {
	if (!Enabled()) {
		return text;
	}
	static const auto kTexts = base::flat_map<QString, QString>{
		{
			u"Calls any API method as this account, Ctrl+Alt+M opens it "
				"from any window."_q,
			u"Calls any API method as this account."_q,
		},
		{
			u"Save one with Ctrl+S or a right-click on the send button."_q,
			u"Save one by holding the send button."_q,
		},
		{
			u"No saved drafts yet, save one with Ctrl+S or a right-click on "
				"the send button."_q,
			u"No saved drafts yet, save one by holding the send button."_q,
		},
		{
			u"Click a row to switch it. Still reveals you: %1."_q,
			u"Tap a row to switch it. Still reveals you: %1."_q,
		},
		{
			u"Click again to send"_q,
			u"Tap again to send"_q,
		},
		{
			u"Click a cell to set any gift, drag gifts to reorder them, "
				"right-click for more."_q,
			u"Tap a cell to set any gift, drag gifts to reorder them, hold "
				"for more."_q,
		},
		{
			u"Click a reaction to change it, drag to reorder."_q,
			u"Tap a reaction to change it, drag to reorder."_q,
		},
		{
			u"Only pasted links change, the first matching rule wins and "
				"Ctrl+Z undoes it."_q,
			u"Only pasted links change, the first matching rule wins."_q,
		},
		{
			u"A second click on the same GIF sends it."_q,
			u"A second tap on the same GIF sends it."_q,
		},
		{
			u"A second click on the same sticker sends it."_q,
			u"A second tap on the same sticker sends it."_q,
		},
		{
			u"Alt+click or holding a userpic opens the chat read-only, "
				"leaving messages unread."_q,
			u"Holding a userpic opens the chat read-only, leaving messages "
				"unread."_q,
		},
		{
			u"Taskbar and tray"_q,
			u"App icon"_q,
		},
		{
			u"Archived chats don't add to the taskbar and tray count."_q,
			u"Archived chats don't add to the count on the app icon."_q,
		},
		{
			u"Chats look read only in tele, right-click a message to read "
				"for real."_q,
			u"Chats look read only in tele, hold a message to read for real."_q,
		},
		{
			u"Click it to copy."_q,
			u"Tap it to copy."_q,
		},
		{
			u"Click to copy."_q,
			u"Tap to copy."_q,
		},
		{
			u"The gift type ID, click to copy."_q,
			u"The gift type ID, tap to copy."_q,
		},
		{
			u"Keeps the copied value; click it to copy it again."_q,
			u"Keeps the copied value; tap it to copy it again."_q,
		},
		{
			u"Edit side menu items with right-click"_q,
			u"Edit side menu items by holding them"_q,
		},
		{
			u"For files saved on this computer."_q,
			u"For files saved on this phone."_q,
		},
		{
			u"Hides the app from screen capture, plus phone numbers, "
				"notification details and the account and chat in the window "
				"title."_q,
			u"Hides phone numbers and notification details."_q,
		},
		{
			u"No pause while the mouse is over the list, except while a "
				"chat is pressed."_q,
			u"No pause, except while a chat is pressed."_q,
		},
		{
			u"No timer starts, right-click one to mark it as viewed."_q,
			u"No timer starts, hold one to mark it as viewed."_q,
		},
		{
			u"Page Up, Page Down, Home and End scroll boxes and sections, "
				"and a click just outside a box doesn't close it."_q,
			u"A tap just outside a box doesn't close it."_q,
		},
		{
			u"Right arrow or Tab inserts the result."_q,
			u"Shows the result as you type."_q,
		},
		{
			u"Right-click a bot button in a message."_q,
			u"Hold a bot button in a message."_q,
		},
		{
			u"Right-click a custom emoji in a message to copy its ID."_q,
			u"Hold a custom emoji in a message to copy its ID."_q,
		},
		{
			u"Right-click a set in the panel footer."_q,
			u"Hold a set in the panel footer."_q,
		},
		{
			u"Right-click a userpic in a group to ignore someone."_q,
			u"Hold a userpic in a group to ignore someone."_q,
		},
		{
			u"Right-click an account in the main menu to leave it out of "
				"the count."_q,
			u"Hold an account in the main menu to leave it out of the count."_q,
		},
		{
			u"Right-click an edited message to see old versions."_q,
			u"Hold an edited message to see old versions."_q,
		},
		{
			u"Right-click one to send it now or cancel it."_q,
			u"Hold one to send it now or cancel it."_q,
		},
		{
			u"Right-click or Tab in the mention list adds the person and "
				"opens the list for the next one."_q,
			u"Holding someone in the mention list adds them and opens the "
				"list for the next one."_q,
		},
		{
			u"Turn off touchpad gestures"_q,
			u"Turn off swipe gestures"_q,
		},
		{
			u"Ctrl+Shift+Enter, or right-click the cancel button."_q,
			u"Hold the cancel button."_q,
		},
		{
			u"A program missing on this computer won't open anything."_q,
			u"A program missing on this phone won't open anything."_q,
		},
		{
			u"Without this computer's audio devices, camera, download "
				"folder, proxy and window positions."_q,
			u"Without this phone's audio devices, camera and proxy."_q,
		},
		{
			u"Your audio devices, camera, download folder, proxy and window "
				"positions stay."_q,
			u"Your audio devices, camera and proxy stay."_q,
		},
		{
			u"Click a variable to insert it, right-click it for other "
				"forms. A / makes a subfolder of the download folder. Without "
				"an extension the file's own one is added. [ … ] hides its "
				"part when a variable inside is empty, doubled brackets are "
				"literal. Size is in bytes."_q,
			u"Tap a variable to insert it, hold it for other forms. A / "
				"makes a subfolder of the download folder. Without an "
				"extension the file's own one is added. [ … ] hides its part "
				"when a variable inside is empty, doubled brackets are "
				"literal. Size is in bytes."_q,
		},
		{
			u"Click a variable to insert it, right-click it for other "
				"forms. The extension is added automatically. [ … ] hides its "
				"part when a variable inside is empty, doubled brackets are "
				"literal."_q,
			u"Tap a variable to insert it, hold it for other forms. The "
				"extension is added automatically. [ … ] hides its part when a "
				"variable inside is empty, doubled brackets are literal."_q,
		},
		{
			u"Turning them off restarts the app."_q,
			u"Turning them off needs a restart."_q,
		},
		{
			u"Open the logs folder"_q,
			u"Share the logs"_q,
		},
	};
	const auto i = kTexts.find(text);
	return (i != end(kTexts)) ? i->second : text;
}

QString TouchText(QString text) {
	if (!Enabled()) {
		return text;
	}
	static const auto kPhrases = std::vector<std::pair<QString, QString>>{
		{ u"Desktop notifications"_q, u"Notifications"_q },
		{ u"on this computer"_q, u"on this phone"_q },
		{ u"your laptop"_q, u"your phone"_q },
		{ u"hold the mouse button pressed"_q, u"hold the button"_q },
	};
	for (const auto &[from, to] : kPhrases) {
		text.replace(from, to);
	}
	if (!text.contains(u"lick"_q)) {
		return text;
	}
	struct Rule {
		QRegularExpression from;
		QString to;
	};
	const auto rule = [](const char *from, const char *to) {
		return Rule{
			QRegularExpression(QString::fromLatin1(from)),
			QString::fromLatin1(to),
		};
	};
	static const auto kRules = std::vector<Rule>{
		rule("(?:[Mm]iddle-click or swipe)\\b", "swipe"),
		rule("\\b[Ss]wipe and [Mm]iddle-click\\b", "Swipe"),
		rule("\\bLeft[- ]click\\b", "Tap"),
		rule("\\bleft[- ]click\\b", "tap"),
		rule("\\bRight[- ]click(?: on)?\\b", "Hold"),
		rule("\\bright[- ]click(?: on)?\\b", "hold"),
		rule("(?<![{\\w])Click(?=ing\\b|\\b)", "Tap"),
		rule("(?<![{\\w+]|no |} )click(?=ing\\b|\\b)", "tap"),
		rule("\\b([Tt])aping\\b", "\\1apping"),
	};
	for (const auto &rule : kRules) {
		text.replace(rule.from, rule.to);
	}
	return text;
}

QString ShowInFolderText() {
	return Instead(u"Share or save…"_q, tr::lng_theme_share(tr::now));
}

rpl::producer<QString> ShowNotifications() {
	return InsteadValue(
		u"Show notifications"_q,
		tr::lng_settings_desktop_notify());
}

QString SelectTextText() {
	return Lower(u"Select text"_q);
}

rpl::producer<QString> BiometricsUnlock() {
	return NamedLock(
		u"Unlock with %1"_q,
		u"Unlock with biometrics"_q,
		tr::lng_settings_use_systempwd());
}

rpl::producer<QString> BiometricsUnlockAbout() {
	return NamedLock(
		u"You need to enter your passcode once before "
			"unlocking tele with %1."_q,
		u"You need to enter your passcode once before "
			"unlocking tele with biometrics."_q,
		tr::lng_settings_use_systempwd_about());
}

rpl::producer<QString> BiometricsAfterPasscode() {
	return NamedLock(
		u"You need to enter your passcode\nbefore you can use %1."_q,
		u"You need to enter your passcode\n"
			"before you can use biometrics."_q,
		tr::lng_passcode_systempwd());
}

rpl::producer<QString> UseLocalTranslation() {
	return InsteadValue(
		u"Translate on this phone"_q,
		(::Platform::IsIOS()
			? tr::lng_translate_settings_use_platform_mac()
			: rpl::single(Lower(u"Translate on this phone"_q))
				| rpl::type_erased));
}

rpl::producer<QString> UseLocalTranslationAbout() {
	return rpl::single(Lower(u"Messages are translated on your phone, which "
		"may ask to download a language first. What it can't translate goes "
		"to Telegram's server."_q));
}

} // namespace Tele::Mobile

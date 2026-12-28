#include "tele/mobile/mobile_texts.h"

#include "tele/mobile/mobile_mode.h"
#include "tele/tele_lowercase.h"

namespace Tele::Mobile {

QString TouchText(QString text) {
	if (!Enabled() || !text.contains(u"lick"_q) || text.contains('{')) {
		return text;
	}
	static const auto kReplacements = std::vector<std::pair<QString, QString>>{
		{ u"middle-click or swipe"_q, u"swipe"_q },
		{ u"Swipe and Middle-click"_q, u"Swipe"_q },
		{ u"Left-click on"_q, u"Tap"_q },
		{ u"Right-click"_q, u"Hold"_q },
		{ u"Right click on"_q, u"Hold"_q },
		{ u"Right click"_q, u"Hold"_q },
		{ u"right click"_q, u"hold"_q },
		{ u"Clicking"_q, u"Tapping"_q },
		{ u"Click on"_q, u"Tap"_q },
		{ u"click on"_q, u"tap"_q },
		{ u"Click"_q, u"Tap"_q },
		{ u"click to"_q, u"tap to"_q },
		{ u"double click"_q, u"double tap"_q },
	};
	for (const auto &[from, to] : kReplacements) {
		text.replace(from, to);
	}
	return text;
}

QString ShowInFolderText() {
	return Lower(u"Share or save..."_q);
}

QString SelectTextText() {
	return Lower(u"Select text"_q);
}

rpl::producer<QString> FaceIdUnlock() {
	return rpl::single(Lower(u"Unlock with Face ID"_q));
}

rpl::producer<QString> FaceIdUnlockAbout() {
	return rpl::single(Lower(u"You need to enter your passcode once before "
		"unlocking tele with Face ID."_q));
}

rpl::producer<QString> FaceIdAfterPasscode() {
	return rpl::single(Lower(u"You need to enter your passcode\n"
		"before you can use Face ID."_q));
}

} // namespace Tele::Mobile

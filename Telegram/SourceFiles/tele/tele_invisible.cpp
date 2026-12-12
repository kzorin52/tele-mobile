#include "tele/tele_invisible.h"

#include "base/options.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "base/event_filter.h"
#include "data/data_chat.h"
#include "data/data_groups.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "info/profile/info_profile_text.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "tele/tele_ignored.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_peer_id.h"
#include "ui/effects/animation_value.h"
#include "ui/emoji_config.h"
#include "iv/markdown/iv_markdown_prepare.h"
#include "ui/empty_userpic.h"
#include "ui/rp_widget.h"
#include "ui/text/text.h"
#include "ui/text/text_entity.h"
#include "ui/text/text_custom_emoji.h"
#include "ui/text/text_options.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/painter.h"
#include "ui/widgets/tooltip.h"
#include "styles/style_basic.h"
#include "styles/style_boxes.h"
#include "styles/style_dialogs.h"

#include <QtGui/QCursor>
#include <QtWidgets/QApplication>

namespace Tele {
namespace {

constexpr auto kMutedOpacity = 0.55;
constexpr auto kMaxPhraseLength = 64;
constexpr auto kKeepPenColorIndex = 62;
constexpr auto kHiddenBgOpacity = 0.12;
constexpr auto kHiddenFgOpacity = 0.6;
constexpr auto kTooltipDelay = 500;

struct NamedChar {
	char32_t code = 0;
	const char *name = nullptr;
};

constexpr NamedChar kNames[] = {
	{ 0x0009, "Character tabulation" },
	{ 0x000A, "Line feed" },
	{ 0x000B, "Line tabulation" },
	{ 0x000C, "Form feed" },
	{ 0x000D, "Carriage return" },
	{ 0x0020, "Space" },
	{ 0x0085, "Next line" },
	{ 0x00A0, "No-break space" },
	{ 0x00AD, "Soft hyphen" },
	{ 0x034F, "Combining grapheme joiner" },
	{ 0x061C, "Arabic letter mark" },
	{ 0x115F, "Hangul choseong filler" },
	{ 0x1160, "Hangul jungseong filler" },
	{ 0x1680, "Ogham space mark" },
	{ 0x17B4, "Khmer vowel inherent aq" },
	{ 0x17B5, "Khmer vowel inherent aa" },
	{ 0x180B, "Mongolian free variation selector one" },
	{ 0x180C, "Mongolian free variation selector two" },
	{ 0x180D, "Mongolian free variation selector three" },
	{ 0x180E, "Mongolian vowel separator" },
	{ 0x180F, "Mongolian free variation selector four" },
	{ 0x2000, "En quad" },
	{ 0x2001, "Em quad" },
	{ 0x2002, "En space" },
	{ 0x2003, "Em space" },
	{ 0x2004, "Three-per-em space" },
	{ 0x2005, "Four-per-em space" },
	{ 0x2006, "Six-per-em space" },
	{ 0x2007, "Figure space" },
	{ 0x2008, "Punctuation space" },
	{ 0x2009, "Thin space" },
	{ 0x200A, "Hair space" },
	{ 0x200B, "Zero width space" },
	{ 0x200C, "Zero width non-joiner" },
	{ 0x200D, "Zero width joiner" },
	{ 0x200E, "Left-to-right mark" },
	{ 0x200F, "Right-to-left mark" },
	{ 0x2028, "Line separator" },
	{ 0x2029, "Paragraph separator" },
	{ 0x202A, "Left-to-right embedding" },
	{ 0x202B, "Right-to-left embedding" },
	{ 0x202C, "Pop directional formatting" },
	{ 0x202D, "Left-to-right override" },
	{ 0x202E, "Right-to-left override" },
	{ 0x202F, "Narrow no-break space" },
	{ 0x205F, "Medium mathematical space" },
	{ 0x2060, "Word joiner" },
	{ 0x2061, "Function application" },
	{ 0x2062, "Invisible times" },
	{ 0x2063, "Invisible separator" },
	{ 0x2064, "Invisible plus" },
	{ 0x2065, "Invisible operator" },
	{ 0x2066, "Left-to-right isolate" },
	{ 0x2067, "Right-to-left isolate" },
	{ 0x2068, "First strong isolate" },
	{ 0x2069, "Pop directional isolate" },
	{ 0x206A, "Inhibit symmetric swapping" },
	{ 0x206B, "Activate symmetric swapping" },
	{ 0x206C, "Inhibit arabic form shaping" },
	{ 0x206D, "Activate arabic form shaping" },
	{ 0x206E, "National digit shapes" },
	{ 0x206F, "Nominal digit shapes" },
	{ 0x2800, "Braille pattern blank" },
	{ 0x3000, "Ideographic space" },
	{ 0x3164, "Hangul filler" },
	{ 0xFEFF, "Zero width no-break space" },
	{ 0xFFA0, "Halfwidth hangul filler" },
	{ 0xFFF9, "Interlinear annotation anchor" },
	{ 0xFFFA, "Interlinear annotation separator" },
	{ 0xFFFB, "Interlinear annotation terminator" },
	{ 0x13430, "Egyptian hieroglyph vertical joiner" },
	{ 0x13431, "Egyptian hieroglyph horizontal joiner" },
	{ 0x13432, "Egyptian hieroglyph insert at top start" },
	{ 0x13433, "Egyptian hieroglyph insert at bottom start" },
	{ 0x13434, "Egyptian hieroglyph insert at top end" },
	{ 0x13435, "Egyptian hieroglyph insert at bottom end" },
	{ 0x13436, "Egyptian hieroglyph overlay middle" },
	{ 0x13437, "Egyptian hieroglyph begin segment" },
	{ 0x13438, "Egyptian hieroglyph end segment" },
	{ 0x13439, "Egyptian hieroglyph insert at middle" },
	{ 0x1343A, "Egyptian hieroglyph insert at top" },
	{ 0x1343B, "Egyptian hieroglyph insert at bottom" },
	{ 0x1343C, "Egyptian hieroglyph begin enclosure" },
	{ 0x1343D, "Egyptian hieroglyph end enclosure" },
	{ 0x1343E, "Egyptian hieroglyph begin walled enclosure" },
	{ 0x1343F, "Egyptian hieroglyph end walled enclosure" },
	{ 0x16FE4, "Khitan small script filler" },
	{ 0x1BCA0, "Shorthand format letter overlap" },
	{ 0x1BCA1, "Shorthand format continuing overlap" },
	{ 0x1BCA2, "Shorthand format down step" },
	{ 0x1BCA3, "Shorthand format up step" },
	{ 0x1D159, "Musical symbol null notehead" },
	{ 0x1D173, "Musical symbol begin beam" },
	{ 0x1D174, "Musical symbol end beam" },
	{ 0x1D175, "Musical symbol begin tie" },
	{ 0x1D176, "Musical symbol end tie" },
	{ 0x1D177, "Musical symbol begin slur" },
	{ 0x1D178, "Musical symbol end slur" },
	{ 0x1D179, "Musical symbol begin phrase" },
	{ 0x1D17A, "Musical symbol end phrase" },
	{ 0xE0001, "Language tag" },
	{ 0xE0020, "Tag space" },
	{ 0xE007F, "Cancel tag" },
};

constexpr NamedChar kTagPunctuation[] = {
	{ U'!', "exclamation mark" },
	{ U'"', "quotation mark" },
	{ U'#', "number sign" },
	{ U'$', "dollar sign" },
	{ U'%', "percent sign" },
	{ U'&', "ampersand" },
	{ U'\'', "apostrophe" },
	{ U'(', "left parenthesis" },
	{ U')', "right parenthesis" },
	{ U'*', "asterisk" },
	{ U'+', "plus sign" },
	{ U',', "comma" },
	{ U'-', "hyphen-minus" },
	{ U'.', "full stop" },
	{ U'/', "solidus" },
	{ U':', "colon" },
	{ U';', "semicolon" },
	{ U'<', "less-than sign" },
	{ U'=', "equals sign" },
	{ U'>', "greater-than sign" },
	{ U'?', "question mark" },
	{ U'@', "commercial at" },
	{ U'[', "left square bracket" },
	{ U'\\', "reverse solidus" },
	{ U']', "right square bracket" },
	{ U'^', "circumflex accent" },
	{ U'_', "low line" },
	{ U'`', "grave accent" },
	{ U'{', "left curly bracket" },
	{ U'|', "vertical line" },
	{ U'}', "right curly bracket" },
	{ U'~', "tilde" },
};

constexpr const char *kDigits[] = {
	"zero",
	"one",
	"two",
	"three",
	"four",
	"five",
	"six",
	"seven",
	"eight",
	"nine",
};

struct Entry {
	not_null<Main::Session*> session;
	QString real;
	QString shown;
};

struct State {
	State();

	base::flat_map<not_null<PeerData*>, Entry> peers;
	base::flat_set<not_null<Main::Session*>> sessions;
	rpl::lifetime lifetime;
};

class NameObject final : public Ui::Text::CustomEmoji {
public:
	NameObject(QString data, QString text, style::font font);

	int width() override;
	QString entityData() override;
	std::optional<Ui::Text::CustomEmojiVerticalMetrics> vertical(
		const style::TextStyle &st) override;
	Ui::Text::CustomEmojiSemantics semantics() override;
	void paint(QPainter &p, const Context &context) override;
	void unload() override;
	bool ready() override;
	bool readyInDefaultState() override;

private:
	const QString _data;
	const QString _text;
	const style::font _font;
	const int _width = 0;

};

class HiddenCharObject final : public Ui::Text::CustomEmoji {
public:
	HiddenCharObject(QString data, char32_t code);

	int width() override;
	QString entityData() override;
	std::optional<Ui::Text::CustomEmojiVerticalMetrics> vertical(
		const style::TextStyle &st) override;
	QString replacementText() override;
	Ui::Text::CustomEmojiSemantics semantics() override;
	void paint(QPainter &p, const Context &context) override;
	void unload() override;
	bool ready() override;
	bool readyInDefaultState() override;

private:
	const QString _data;
	const QString _text;
	const QString _hex;
	const style::font _font;
	const int _margin = 0;
	const int _padding = 0;
	const int _width = 0;
	int _lineHeight = 0;

};

class HiddenCharClickHandler final : public ClickHandler {
public:
	explicit HiddenCharClickHandler(char32_t code);

	void onClick(ClickContext context) const override;
	QString tooltip() const override;

private:
	const char32_t _code = 0;

};

class TooltipShower final : public Ui::AbstractTooltipShower {
public:
	QString tooltipText() const override;
	QPoint tooltipPos() const override;
	bool tooltipWindowActive() const override;

};

struct HiddenState {
	HiddenState();

	rpl::lifetime lifetime;
};

[[nodiscard]] QString NamePrefix() {
	return u"tele-invisible-name:"_q;
}

[[nodiscard]] QString HiddenCharPrefix() {
	return u"tele-hidden-char:"_q;
}

[[nodiscard]] QString HiddenLinkPrefix() {
	return u"tele-hidden-char-link:"_q;
}

template <typename Callback>
bool EnumerateCodePoints(const QString &text, Callback &&callback) {
	const auto size = int(text.size());
	for (auto i = 0; i != size;) {
		const auto ch = text[i];
		if (ch.isHighSurrogate()) {
			if (i + 1 == size || !text[i + 1].isLowSurrogate()) {
				return false;
			}
			const auto code = char32_t(QChar::surrogateToUcs4(
				ch,
				text[i + 1]));
			if (!callback(i, 2, code)) {
				return false;
			}
			i += 2;
		} else if (ch.isLowSurrogate()) {
			return false;
		} else {
			if (!callback(i, 1, char32_t(ch.unicode()))) {
				return false;
			}
			++i;
		}
	}
	return true;
}

[[nodiscard]] QString HexCode(char32_t ch) {
	return QString::number(uint(ch), 16).toUpper().rightJustified(
		4,
		QChar('0'));
}

[[nodiscard]] QString TagName(char32_t ch) {
	const auto c = char32_t(ch - 0xE0000);
	if (c >= U'a' && c <= U'z') {
		return u"Tag latin small letter "_q + QChar(char16_t(c));
	} else if (c >= U'A' && c <= U'Z') {
		return u"Tag latin capital letter "_q
			+ QChar(char16_t(c - U'A' + U'a'));
	} else if (c >= U'0' && c <= U'9') {
		return u"Tag digit "_q + QString::fromLatin1(kDigits[c - U'0']);
	}
	for (const auto &entry : kTagPunctuation) {
		if (entry.code == c) {
			return u"Tag "_q + QString::fromLatin1(entry.name);
		}
	}
	return QString();
}

[[nodiscard]] QString CodeText(char32_t ch) {
	return u"U+"_q + HexCode(ch);
}

[[nodiscard]] std::optional<char32_t> ParseCode(QStringView hex) {
	auto ok = false;
	const auto code = hex.toString().toUInt(&ok, 16);
	if (!ok || !IsInvisibleChar(char32_t(code))) {
		return std::nullopt;
	}
	return char32_t(code);
}

[[nodiscard]] QString CodeString(char32_t code) {
	if (QChar::requiresSurrogates(code)) {
		const QChar pair[] = {
			QChar(QChar::highSurrogate(code)),
			QChar(QChar::lowSurrogate(code)),
		};
		return QString(pair, 2);
	}
	return QString(QChar(char16_t(code)));
}

[[nodiscard]] style::font HiddenCharFont() {
	return style::font(
		std::max((st::normalFont->size() * 7) / 10, 1),
		style::FontFlag::Monospace,
		st::normalFont->family());
}

[[nodiscard]] Ui::Text::CustomEmojiSemantics ObjectSemantics() {
	return {
		.isEmoji = false,
		.isRealCustomEmoji = false,
		.exportEntity = false,
		.unloadPersistentAnimation = false,
		.allowCustomEmojiClick = false,
	};
}

NameObject::NameObject(QString data, QString text, style::font font)
: _data(std::move(data))
, _text(std::move(text))
, _font(font)
, _width(_font->width(_text)) {
}

int NameObject::width() {
	return _width;
}

QString NameObject::entityData() {
	return _data;
}

std::optional<Ui::Text::CustomEmojiVerticalMetrics> NameObject::vertical(
		const style::TextStyle &st) {
	return Ui::Text::CustomEmojiVerticalMetrics{
		.ascent = _font->ascent,
		.descent = _font->descent,
	};
}

Ui::Text::CustomEmojiSemantics NameObject::semantics() {
	return ObjectSemantics();
}

void NameObject::paint(QPainter &p, const Context &context) {
	p.save();
	p.setPen(anim::with_alpha(context.textColor, kMutedOpacity));
	p.setFont(_font);
	p.drawText(
		context.position.x(),
		context.position.y() + _font->ascent,
		_text);
	p.restore();
}

void NameObject::unload() {
}

bool NameObject::ready() {
	return true;
}

bool NameObject::readyInDefaultState() {
	return true;
}

HiddenCharObject::HiddenCharObject(QString data, char32_t code)
: _data(std::move(data))
, _text(CodeString(code))
, _hex(HexCode(code))
, _font(HiddenCharFont())
, _margin(style::ConvertScale(1))
, _padding(style::ConvertScale(3))
, _width(2 * (_margin + _padding) + _font->width(_hex))
, _lineHeight(st::normalFont->height) {
}

int HiddenCharObject::width() {
	return _width;
}

QString HiddenCharObject::entityData() {
	return _data;
}

std::optional<Ui::Text::CustomEmojiVerticalMetrics> HiddenCharObject::vertical(
		const style::TextStyle &st) {
	_lineHeight = st.font->height;
	return Ui::Text::CustomEmojiVerticalMetrics{
		.ascent = st.font->ascent,
		.descent = st.font->descent,
	};
}

QString HiddenCharObject::replacementText() {
	return _text;
}

Ui::Text::CustomEmojiSemantics HiddenCharObject::semantics() {
	return ObjectSemantics();
}

void HiddenCharObject::paint(QPainter &p, const Context &context) {
	const auto height = _font->height + 2 * _margin;
	const auto rect = QRect(
		context.position.x() + _margin,
		context.position.y() + (_lineHeight - height) / 2,
		_width - 2 * _margin,
		height);
	const auto radius = st::roundRadiusSmall;
	p.save();
	{
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(anim::with_alpha(context.textColor, kHiddenBgOpacity));
		p.drawRoundedRect(rect, radius, radius);
	}
	p.setPen(anim::with_alpha(context.textColor, kHiddenFgOpacity));
	p.setFont(_font);
	p.drawText(rect, Qt::AlignCenter, _hex);
	p.restore();
}

void HiddenCharObject::unload() {
}

bool HiddenCharObject::ready() {
	return true;
}

bool HiddenCharObject::readyInDefaultState() {
	return true;
}

HiddenCharClickHandler::HiddenCharClickHandler(char32_t code)
: _code(code) {
}

void HiddenCharClickHandler::onClick(ClickContext context) const {
}

QString HiddenCharClickHandler::tooltip() const {
	const auto name = InvisibleCharName(_code);
	const auto code = CodeText(_code);
	return (name == code) ? code : (name + u" ("_q + code + ')');
}

[[nodiscard]] std::shared_ptr<HiddenCharClickHandler> ActiveHiddenChar() {
	return std::dynamic_pointer_cast<HiddenCharClickHandler>(
		ClickHandler::getActive());
}

QString TooltipShower::tooltipText() const {
	const auto link = ActiveHiddenChar();
	return link ? link->tooltip() : QString();
}

QPoint TooltipShower::tooltipPos() const {
	return QCursor::pos();
}

bool TooltipShower::tooltipWindowActive() const {
	return true;
}

void InstallTooltips() {
	static auto installed = false;
	if (std::exchange(installed, true)) {
		return;
	}
	static const auto shower = TooltipShower();
	base::install_event_filter(QCoreApplication::instance(), [](
			not_null<QEvent*> e) {
		if (e->type() == QEvent::MouseMove && ActiveHiddenChar()) {
			const auto widget = QApplication::widgetAt(QCursor::pos());
			if (!dynamic_cast<Ui::AbstractTooltipShower*>(widget)) {
				Ui::Tooltip::Show(kTooltipDelay, &shower);
			}
		}
		return base::EventFilterResult::Continue;
	});
}

[[nodiscard]] bool HasInvisibleText(not_null<HistoryItem*> item) {
	if (IsInvisibleText(item->originalText().text)) {
		return true;
	} else if (const auto group = item->history()->owner().groups().find(
			item)) {
		return ranges::any_of(group->items, [](not_null<HistoryItem*> item) {
			return IsInvisibleText(item->originalText().text);
		});
	}
	return false;
}

void RefreshMessages() {
	auto items = base::flat_set<not_null<HistoryItem*>>();
	EnumerateViews([&](not_null<HistoryView::Element*> view) {
		const auto item = view->data();
		if (HasInvisibleText(item)) {
			items.emplace(item);
		}
	});
	for (const auto item : items) {
		item->history()->owner().requestItemTextRefresh(item);
	}
}

HiddenState::HiddenState() {
	ShowHiddenCharsValue(
	) | rpl::skip(1) | rpl::on_next([] {
		RefreshMessages();
	}, lifetime);
}

void EnsureHiddenState() {
	static HiddenState state;
}

[[nodiscard]] bool IsLinkEntity(EntityType type) {
	switch (type) {
	case EntityType::Url:
	case EntityType::CustomUrl:
	case EntityType::Email:
	case EntityType::Hashtag:
	case EntityType::Cashtag:
	case EntityType::Mention:
	case EntityType::MentionName:
	case EntityType::BotCommand:
	case EntityType::MediaTimestamp:
	case EntityType::Phone:
	case EntityType::BankCard:
		return true;
	default:
		return false;
	}
}

State &Get();

void Refresh(not_null<PeerData*> peer) {
	auto &state = Get();
	const auto i = state.peers.find(peer);
	if (i == end(state.peers)) {
		return;
	}
	const auto real = i->second.real;
	if (const auto user = peer->asUser()) {
		user->setName(
			user->firstName,
			user->lastName,
			user->nameOrPhone,
			user->editableUsername());
	} else if (const auto chat = peer->asChat()) {
		chat->setName(real);
	} else if (const auto channel = peer->asChannel()) {
		channel->setName(real, channel->editableUsername());
	}
}

void RefreshAll() {
	auto list = std::vector<not_null<PeerData*>>();
	list.reserve(Get().peers.size());
	for (const auto &[peer, entry] : Get().peers) {
		list.push_back(peer);
	}
	for (const auto peer : list) {
		Refresh(peer);
	}
}

State::State() {
	rpl::merge(
		InvisibleNamesValue() | rpl::skip(1) | rpl::to_empty,
		InvisibleNamesFallbackValue() | rpl::skip(1) | rpl::to_empty,
		InvisibleNamesPhraseValue() | rpl::skip(1) | rpl::to_empty,
		base::options::details::Lookup(kOptionBotApiPeerIds).changes(),
		base::options::details::Lookup(
			kOptionPeerIdsWithoutSpaces).changes()
	) | rpl::on_next([] {
		RefreshAll();
	}, lifetime);
}

State &Get() {
	static State state;
	return state;
}

void Track(not_null<Main::Session*> session) {
	if (!Get().sessions.emplace(session).second) {
		return;
	}
	using Flag = Data::PeerUpdate::Flag;
	session->changes().peerUpdates(
		Flag::Username | Flag::Usernames
	) | rpl::filter([](const Data::PeerUpdate &update) {
		return InvisibleNames() && Get().peers.contains(update.peer);
	}) | rpl::on_next([](const Data::PeerUpdate &update) {
		Refresh(update.peer);
	}, session->lifetime());
	session->lifetime().add([=] {
		auto &state = Get();
		state.sessions.remove(session);
		for (auto i = begin(state.peers); i != end(state.peers);) {
			if (i->second.session == session) {
				i = state.peers.erase(i);
			} else {
				++i;
			}
		}
	});
}

[[nodiscard]] bool IsBlankName(const QString &name) {
	return name.isEmpty() || IsInvisibleText(name);
}

[[nodiscard]] QString Fallback(
		not_null<PeerData*> peer,
		const QString &phrase) {
	if (InvisibleNamesFallback() == u"id"_q) {
		return Lower(u"ID %1"_q).arg(FormatPeerId(peer));
	}
	return phrase.isEmpty() ? DefaultInvisibleNamesPhrase() : phrase;
}

[[nodiscard]] QString Replacement(
		not_null<PeerData*> peer,
		const QString &username) {
	const auto &usernames = peer->usernames();
	const auto value = !usernames.empty()
		? usernames.front()
		: !username.isEmpty()
		? username
		: peer->username();
	if (!value.isEmpty()) {
		return '@' + value;
	}
	return Fallback(peer, InvisibleNamesPhrase());
}

[[nodiscard]] bool IsShownReplacement(const QString &name) {
	if (name.isEmpty() || !InvisibleNames()) {
		return false;
	}
	for (const auto &[peer, entry] : Get().peers) {
		if (entry.shown == name) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] Ui::Text::MarkedContext NameContext(
		const style::TextStyle &st) {
	return {
		.customEmojiFactory = [st = &st](
				QStringView data,
				const Ui::Text::MarkedContext &context) {
			return MakeNameObject(data, *st);
		},
	};
}

[[nodiscard]] bool IsCombining(char32_t ch) {
	const auto category = QChar::category(ch);
	return (category == QChar::Mark_NonSpacing)
		|| (category == QChar::Mark_SpacingCombining)
		|| (category == QChar::Mark_Enclosing);
}

[[nodiscard]] TextWithEntities MarkName(const QString &name) {
	auto result = TextWithEntities{ name };
	const auto prefix = NamePrefix();
	auto chunkStart = -1;
	auto chunkEnd = 0;
	const auto flush = [&] {
		if (chunkStart < 0) {
			return;
		}
		const auto length = chunkEnd - chunkStart;
		result.entities.push_back({
			EntityType::CustomEmoji,
			chunkStart,
			length,
			prefix + name.mid(chunkStart, length),
		});
	};
	EnumerateCodePoints(name, [&](int offset, int length, char32_t code) {
		if (chunkStart < 0 || !IsCombining(code)) {
			flush();
			chunkStart = offset;
		}
		chunkEnd = offset + length;
		return true;
	});
	flush();
	return result;
}

[[nodiscard]] bool IsPlainWhitespace(char32_t ch) {
	return (ch == U' ') || (ch == U'\n') || (ch == U'\t') || (ch == U'\r');
}

[[nodiscard]] bool HasMarkedInside(const QString &text) {
	auto found = false;
	EnumerateCodePoints(text, [&](int, int, char32_t code) {
		found = IsInvisibleChar(code) && !IsPlainWhitespace(code);
		return !found;
	});
	return found;
}

[[nodiscard]] std::vector<bool> EmojiMask(const QString &text) {
	auto result = std::vector<bool>(text.size(), false);
	const auto begin = text.constData();
	const auto end = begin + text.size();
	for (auto i = 0; i < int(text.size());) {
		auto length = 0;
		if (Ui::Emoji::Find(begin + i, end, &length) && length > 0) {
			std::fill(result.begin() + i, result.begin() + i + length, true);
			i += length;
		} else {
			++i;
		}
	}
	return result;
}

} // namespace

bool IsInvisibleChar(char32_t ch) {
	if (QChar::isSpace(ch)) {
		return true;
	}
	switch (ch) {
	case 0x00AD:
	case 0x034F:
	case 0x061C:
	case 0x115F:
	case 0x1160:
	case 0x17B4:
	case 0x17B5:
	case 0x2800:
	case 0x3164:
	case 0xFEFF:
	case 0xFFA0:
	case 0x16FE4:
	case 0x1D159:
		return true;
	}
	return (ch >= 0x180B && ch <= 0x180F)
		|| (ch >= 0x200B && ch <= 0x200F)
		|| (ch >= 0x2028 && ch <= 0x202E)
		|| (ch >= 0x2060 && ch <= 0x206F)
		|| (ch >= 0xFFF9 && ch <= 0xFFFB)
		|| (ch >= 0x13430 && ch <= 0x1343F)
		|| (ch >= 0x1BCA0 && ch <= 0x1BCA3)
		|| (ch >= 0xFE00 && ch <= 0xFE0F)
		|| (ch >= 0x1D173 && ch <= 0x1D17A)
		|| (ch >= 0xE0000 && ch <= 0xE007F)
		|| (ch >= 0xE0100 && ch <= 0xE01EF);
}

bool IsInvisibleText(const QString &text) {
	return !text.isEmpty()
		&& EnumerateCodePoints(text, [](int, int, char32_t code) {
			return IsInvisibleChar(code);
		});
}

QString InvisibleCharName(char32_t ch) {
	const auto name = [&] {
		if (ch >= 0xFE00 && ch <= 0xFE0F) {
			return u"Variation selector-%1"_q.arg(int(ch - 0xFE00 + 1));
		} else if (ch >= 0xE0100 && ch <= 0xE01EF) {
			return u"Variation selector-%1"_q.arg(int(ch - 0xE0100 + 17));
		}
		for (const auto &entry : kNames) {
			if (entry.code == ch) {
				return QString::fromLatin1(entry.name);
			}
		}
		return (ch >= 0xE0000 && ch <= 0xE007F)
			? TagName(ch)
			: QString();
	}();
	return name.isEmpty() ? CodeText(ch) : LowerOnly(name);
}

QString ApplyInvisibleName(
		not_null<PeerData*> peer,
		const QString &name,
		const QString &username) {
	auto &state = Get();
	const auto i = state.peers.find(peer);
	const auto real = (i != end(state.peers)
		&& !i->second.shown.isEmpty()
		&& name == i->second.shown)
		? i->second.real
		: name;
	if (peer->isSelf() || !IsBlankName(real)) {
		if (i != end(state.peers)) {
			state.peers.erase(i);
		}
		return real;
	}
	const auto session = &peer->session();
	Track(session);
	auto shown = InvisibleNames() ? Replacement(peer, username) : QString();
	const auto result = shown.isEmpty() ? real : shown;
	if (i != end(state.peers)) {
		i->second.real = real;
		i->second.shown = std::move(shown);
	} else {
		state.peers.emplace(peer, Entry{
			.session = session,
			.real = real,
			.shown = std::move(shown),
		});
	}
	return result;
}

bool InvisibleShortName(not_null<const UserData*> user) {
	return InvisibleNames()
		&& !user->isSelf()
		&& IsBlankName(user->firstName.isEmpty()
			? user->lastName
			: user->firstName);
}

QString NormalizeInvisibleNamesPhrase(const QString &value) {
	return TextUtilities::SingleLine(value).trimmed().left(kMaxPhraseLength);
}

QString DefaultInvisibleNamesPhrase() {
	return Lower(u"Unknown name"_q);
}

TextWithEntities InvisibleNameMarked(const QString &name) {
	return IsShownReplacement(name)
		? MarkName(name)
		: TextWithEntities{ name };
}

std::unique_ptr<Ui::Text::CustomEmoji> MakeNameObject(
		QStringView data,
		const style::TextStyle &st) {
	const auto prefix = NamePrefix();
	if (!data.startsWith(prefix) || data.size() == prefix.size()) {
		return nullptr;
	}
	return std::make_unique<NameObject>(
		data.toString(),
		data.mid(prefix.size()).toString(),
		st.font->italic());
}

void SetNameText(
		Ui::Text::String &text,
		const style::TextStyle &st,
		const QString &name,
		const TextParseOptions &options) {
	if (!IsShownReplacement(name)) {
		text.setText(st, name, options);
		return;
	}
	text.setMarkedText(st, InvisibleNameMarked(name), options, NameContext(st));
}

void SetProfileNameText(
		Ui::Text::String &text,
		const style::TextStyle &st,
		const QString &name,
		const TextParseOptions &options) {
	if (!IsShownReplacement(name)) {
		auto hidden = WithHiddenChars({ name }, true);
		if (!hidden.entities.empty()) {
			text.setMarkedText(st, hidden, options, HiddenCharsContext());
			return;
		}
	}
	SetNameText(text, st, name, options);
}

namespace {

[[nodiscard]] TextWithEntities MarkHidden(
		TextWithEntities text,
		bool wholeOnly,
		bool withLinks) {
	if (!ShowHiddenChars() || text.text.isEmpty()) {
		return text;
	}
	const auto whole = IsInvisibleText(text.text);
	if (!whole && (wholeOnly || !HasMarkedInside(text.text))) {
		return text;
	}
	const auto &original = text.entities;
	const auto custom = ranges::any_of(original, [](const EntityInText &e) {
		return (e.type() == EntityType::CustomEmoji);
	});
	if (whole && custom) {
		return text;
	}
	const auto overlaps = [&](int offset, int length, auto &&pred) {
		return ranges::any_of(original, [&](const EntityInText &e) {
			return pred(e.type())
				&& (e.offset() < offset + length)
				&& (offset < e.offset() + e.length());
		});
	};
	const auto linked = [&](int offset, int length) {
		return overlaps(offset, length, IsLinkEntity);
	};
	const auto protectedRange = [&](int offset, int length) {
		return overlaps(offset, length, [](EntityType type) {
			return IsLinkEntity(type)
				|| (type == EntityType::CustomEmoji)
				|| (type == EntityType::Pre)
				|| (type == EntityType::Code);
		});
	};
	const auto emoji = whole ? std::vector<bool>() : EmojiMask(text.text);
	auto entities = EntitiesInText();
	auto placeholder = whole ? QString() : text.text;
	placeholder.reserve(text.text.size());
	EnumerateCodePoints(text.text, [&](int offset, int length, char32_t code) {
		if (!whole) {
			if (!IsInvisibleChar(code)
				|| IsPlainWhitespace(code)
				|| emoji[offset]
				|| protectedRange(offset, length)) {
				return true;
			}
			for (auto i = 0; i != length; ++i) {
				placeholder[offset + i] = QChar(QChar::ObjectReplacementCharacter);
			}
		}
		const auto hex = HexCode(code);
		entities.push_back({
			EntityType::Colorized,
			offset,
			length,
			QString(QChar(char16_t(kKeepPenColorIndex))),
		});
		if (withLinks && !linked(offset, length)) {
			entities.push_back({
				EntityType::CustomUrl,
				offset,
				length,
				HiddenLinkPrefix() + hex,
			});
		}
		entities.push_back({
			EntityType::CustomEmoji,
			offset,
			length,
			HiddenCharPrefix() + hex,
		});
		if (whole) {
			placeholder.append(
				QString(length, QChar(QChar::ObjectReplacementCharacter)));
		}
		return true;
	});
	if (entities.empty()) {
		return text;
	}
	auto merged = original;
	merged.append(entities);
	std::stable_sort(
		merged.begin(),
		merged.end(),
		[](const EntityInText &a, const EntityInText &b) {
			return (a.offset() < b.offset())
				|| (a.offset() == b.offset() && a.length() > b.length());
		});
	return { std::move(placeholder), std::move(merged) };
}

} // namespace

TextWithEntities WithHiddenChars(TextWithEntities text, bool wholeOnly) {
	EnsureHiddenState();
	return MarkHidden(std::move(text), wholeOnly, true);
}

void MarkHiddenChars(std::vector<Iv::Markdown::PreparedBlock> &blocks) {
	EnsureHiddenState();
	if (!ShowHiddenChars()) {
		return;
	}
	for (auto &block : blocks) {
		using Kind = Iv::Markdown::PreparedBlockKind;
		if (block.kind == Kind::CodeBlock || block.kind == Kind::DisplayMath) {
			continue;
		}
		block.text = MarkHidden(std::move(block.text), false, false);
		for (auto &row : block.tableRows) {
			for (auto &cell : row.cells) {
				cell.text = MarkHidden(std::move(cell.text), false, false);
			}
		}
		MarkHiddenChars(block.children);
	}
}

rpl::producer<TextWithEntities> WithHiddenCharsValue(
		rpl::producer<TextWithEntities> text) {
	return rpl::combine(
		std::move(text),
		ShowHiddenCharsValue()
	) | rpl::map([](TextWithEntities text, bool) {
		return WithHiddenChars(std::move(text));
	});
}

Ui::Text::MarkedContext HiddenCharsContext() {
	return {
		.customEmojiFactory = [](
				QStringView data,
				const Ui::Text::MarkedContext &context) {
			return MakeHiddenCharObject(data);
		},
	};
}

std::unique_ptr<Ui::Text::CustomEmoji> MakeHiddenCharObject(
		QStringView data) {
	const auto prefix = HiddenCharPrefix();
	if (!data.startsWith(prefix)) {
		return nullptr;
	}
	const auto code = ParseCode(data.mid(prefix.size()));
	return code
		? std::make_unique<HiddenCharObject>(data.toString(), *code)
		: nullptr;
}

std::shared_ptr<ClickHandler> HiddenCharLink(const EntityLinkData &data) {
	const auto prefix = HiddenLinkPrefix();
	if (data.type != EntityType::CustomUrl
		|| !data.data.startsWith(prefix)) {
		return nullptr;
	}
	const auto code = ParseCode(QStringView(data.data).mid(prefix.size()));
	if (!code) {
		return nullptr;
	}
	InstallTooltips();
	return std::make_shared<HiddenCharClickHandler>(*code);
}

object_ptr<Ui::RpWidget> CreateInvisibleNamesPreview(
		not_null<QWidget*> parent,
		not_null<Main::Session*> session,
		rpl::producer<QString> phrase) {
	struct Row {
		Ui::EmptyUserpic userpic;
		QString username;
		QString status;
		Ui::Text::String name;
	};
	struct PreviewState {
		std::vector<Row> rows;
		QString phrase;
	};
	const auto &st = st::defaultDialogRow;
	auto result = object_ptr<Ui::RpWidget>(parent.get());
	const auto raw = result.data();
	const auto state = raw->lifetime().make_state<PreviewState>();
	const auto blank = QString(QChar(0x3164));
	state->rows.reserve(2);
	state->rows.push_back({
		.userpic = Ui::EmptyUserpic(Ui::EmptyUserpic::UserpicColor(1), blank),
		.username = u"username"_q,
		.status = Lower(u"Blank name, has a username"_q),
	});
	state->rows.push_back({
		.userpic = Ui::EmptyUserpic(Ui::EmptyUserpic::UserpicColor(4), blank),
		.status = Lower(u"Blank name, no username"_q),
	});
	const auto refresh = [=] {
		const auto &style = st::semiboldTextStyle;
		for (auto &row : state->rows) {
			if (!InvisibleNames()) {
				row.name.setText(style, blank, Ui::NameTextOptions());
				continue;
			}
			const auto shown = row.username.isEmpty()
				? Fallback(session->user(), state->phrase)
				: ('@' + row.username);
			row.name.setMarkedText(
				style,
				MarkName(shown),
				Ui::NameTextOptions(),
				NameContext(style));
		}
		raw->update();
	};
	rpl::merge(
		InvisibleNamesValue() | rpl::to_empty,
		InvisibleNamesFallbackValue() | rpl::to_empty,
		std::move(phrase) | rpl::map([=](const QString &value) {
			state->phrase = NormalizeInvisibleNamesPhrase(value);
			return rpl::empty;
		}),
		base::options::details::Lookup(kOptionBotApiPeerIds).changes(),
		base::options::details::Lookup(
			kOptionPeerIdsWithoutSpaces).changes()
	) | rpl::on_next(refresh, raw->lifetime());
	raw->resize(raw->width(), int(state->rows.size()) * st.height);
	raw->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(raw);
		const auto width = raw->width();
		const auto available = std::max(
			width - st.nameLeft - st.padding.right(),
			0);
		auto top = 0;
		for (const auto &row : state->rows) {
			row.userpic.paintCircle(
				p,
				st.padding.left(),
				top + st.padding.top(),
				width,
				st.photoSize);
			p.setPen(st::dialogsNameFg);
			row.name.draw(p, {
				.position = QPoint(st.nameLeft, top + st.nameTop),
				.outerWidth = width,
				.availableWidth = available,
				.elisionLines = 1,
			});
			p.setFont(st::dialogsTextFont);
			p.setPen(st::dialogsTextFg);
			Ui::DrawTextLeft(
				p,
				st.textLeft,
				top + st.textTop,
				width,
				st::dialogsTextFont->elided(row.status, available));
			top += st.height;
		}
	}, raw->lifetime());
	return result;
}

object_ptr<Ui::RpWidget> CreateHiddenCharsPreview(
		not_null<QWidget*> parent,
		const style::margins &padding) {
	const auto bio = QString()
		+ QChar(0x3164)
		+ QChar(0xFE0E)
		+ QChar(0x200B)
		+ QChar(0xFE0E);
	auto line = Info::Profile::CreateTextWithLabel(
		parent,
		tr::lng_info_bio_label(tr::marked),
		rpl::single(TextWithEntities{ bio }),
		st::infoLabel,
		st::infoLabeled,
		padding);
	return std::move(line.wrap);
}

} // namespace Tele

#include "tele/tele_notices_section.h"

#include "base/platform/base_platform_info.h"
#include "base/timer.h"
#include "base/unixtime.h"
#include "core/click_handler_types.h"
#include "core/ui_integration.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "main/main_session.h"
#include "settings/settings_common_session.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_mascot.h"
#include "tele/tele_notices.h"
#include "tele/tele_notices_mentions.h"
#include "ui/boxes/confirm_box.h"
#include "ui/controls/sub_tabs.h"
#include "ui/painter.h"
#include "ui/text/text_utilities.h"
#include "ui/userpic_view.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/vertical_layout.h"
#include "wallet/wallet_panel.h"
#include "window/window_session_controller.h"
#include "styles/style_basic.h"
#include "styles/style_dialogs.h"
#include "styles/style_dialogs_layout.h"
#include "styles/style_info.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

#include <QtGui/QGuiApplication>

namespace Tele {
namespace {

constexpr auto kRefreshTimeAgo = 30 * crl::time(1000);
constexpr auto kPhotoMaxHeight = 240;
constexpr auto kIconSize = 36;
constexpr auto kBadgeSize = 18;
constexpr auto kBadgeStroke = 2;
constexpr auto kBadgeShift = 1;
constexpr auto kTextLines = 6;
constexpr auto kButtonSkip = 6;

enum class Filter : uchar {
	All,
	Mentions,
	Limits,
	Server,
	Tele,
	Copied,
	Scripts,
};

[[nodiscard]] QString FilterId(Filter filter) {
	switch (filter) {
	case Filter::All: return u"all"_q;
	case Filter::Mentions: return u"mentions"_q;
	case Filter::Limits: return u"limits"_q;
	case Filter::Server: return u"server"_q;
	case Filter::Tele: return u"tele"_q;
	case Filter::Copied: return u"copied"_q;
	case Filter::Scripts: return u"scripts"_q;
	}
	Unexpected("Filter in Tele::FilterId.");
}

[[nodiscard]] Filter FilterFromId(const QString &id) {
	for (const auto filter : {
			Filter::All,
			Filter::Mentions,
			Filter::Limits,
			Filter::Server,
			Filter::Tele,
			Filter::Copied,
			Filter::Scripts }) {
		if (FilterId(filter) == id) {
			return filter;
		}
	}
	return Filter::All;
}

[[nodiscard]] bool Matches(Filter filter, NoticeKind kind) {
	switch (filter) {
	case Filter::All: return true;
	case Filter::Mentions: return (kind == NoticeKind::Mention);
	case Filter::Limits: return (kind == NoticeKind::Limit);
	case Filter::Server: return (kind == NoticeKind::Server);
	case Filter::Tele: return (kind != NoticeKind::Limit)
		&& (kind != NoticeKind::Server)
		&& (kind != NoticeKind::Mention)
		&& (kind != NoticeKind::Copy)
		&& (kind != NoticeKind::Script);
	case Filter::Copied: return (kind == NoticeKind::Copy);
	case Filter::Scripts: return (kind == NoticeKind::Script);
	}
	Unexpected("Filter in Tele::Matches.");
}

[[nodiscard]] const style::icon &MentionIcon(bool reply) {
	return reply ? st::menuIconReply : st::dialogsUnreadMention.icon;
}

[[nodiscard]] const style::icon &MentionBadgeIcon(bool reply) {
	return reply
		? st::dialogsMiniReplyIcon.icon
		: st::dialogsUnreadMention.icon;
}

[[nodiscard]] const style::icon &KindIcon(NoticeKind kind, bool reply) {
	switch (kind) {
	case NoticeKind::Limit: return st::menuIconTimer;
	case NoticeKind::Server: return st::menuIconInfo;
	case NoticeKind::Tele: return st::menuIconNotifications;
	case NoticeKind::Update: return st::menuIconDownload;
	case NoticeKind::Crash: return st::menuIconReport;
	case NoticeKind::Online: return st::menuIconUserShow;
	case NoticeKind::Mention: return MentionIcon(reply);
	case NoticeKind::Copy: return st::menuIconCopy;
	case NoticeKind::Script: return st::menuIconExperimental;
	case NoticeKind::Money: return st::menuIconGrams;
	}
	Unexpected("Kind in Tele::KindIcon.");
}

[[nodiscard]] const style::color &KindColor(const Notice &notice) {
	switch (notice.tone) {
	case NoticeTone::Info: return st::settingsIconBg4;
	case NoticeTone::Success: return st::settingsIconBg2;
	case NoticeTone::Warning: return st::settingsIconBg3;
	case NoticeTone::Critical: return st::settingsIconBg1;
	case NoticeTone::None: break;
	}
	switch (notice.kind) {
	case NoticeKind::Limit: return st::settingsIconBg8;
	case NoticeKind::Server: return st::settingsIconBg4;
	case NoticeKind::Tele: return st::settingsIconBg5;
	case NoticeKind::Update: return st::settingsIconBg2;
	case NoticeKind::Crash: return st::settingsIconBg1;
	case NoticeKind::Online: return st::settingsIconBg6;
	case NoticeKind::Mention: return st::settingsIconBg4;
	case NoticeKind::Copy: return st::settingsIconBg3;
	case NoticeKind::Script: return st::settingsIconBg6;
	case NoticeKind::Money: return st::settingsIconBg2;
	}
	Unexpected("Kind in Tele::KindColor.");
}

[[nodiscard]] QString TimeAgo(TimeId date) {
	const auto now = base::unixtime::now();
	const auto seconds = std::max(now - date, 0);
	if (seconds < 60) {
		return Lower(u"Just now"_q);
	} else if (seconds < 3600) {
		return Lower(u"%1 m ago"_q).arg(seconds / 60);
	} else if (seconds < 86400) {
		return Lower(u"%1 h ago"_q).arg(seconds / 3600);
	}
	const auto parsed = base::unixtime::parse(date);
	return QLocale().toString(parsed.date(), QLocale::ShortFormat);
}

[[nodiscard]] TextWithEntities FullText(const Notice &notice) {
	auto result = TextWithEntities{ notice.title };
	if (!notice.text.text.isEmpty()) {
		if (!result.text.isEmpty()) {
			result.append('\n');
		}
		result.append(notice.text);
	}
	return result;
}

[[nodiscard]] QVariant LinkContext(
		not_null<Window::SessionController*> controller) {
	return QVariant::fromValue(ClickHandlerContext{
		.sessionWindow = base::make_weak(controller),
	});
}

class Clamped final {
public:
	Clamped(
		not_null<QWidget*> parent,
		const TextWithEntities &text,
		Ui::Text::MarkedContext context,
		Fn<void()> toggled);

	[[nodiscard]] not_null<Ui::FlatLabel*> label() const;
	[[nodiscard]] int resizeGetHeight(int newWidth);
	void moveToLeft(int left, int top, int outerWidth);

private:
	style::FlatLabel _st;
	object_ptr<Ui::FlatLabel> _label = { nullptr };
	object_ptr<Ui::LinkButton> _more = { nullptr };
	bool _expanded = false;

};

Clamped::Clamped(
	not_null<QWidget*> parent,
	const TextWithEntities &text,
	Ui::Text::MarkedContext context,
	Fn<void()> toggled)
: _st(st::defaultFlatLabel) {
	_label.create(parent, _st, st::popupMenuWithIcons);
	_label->setMarkedText(text, std::move(context));
	_more.create(parent, Lower(u"Show more"_q), st::defaultLinkButton);
	_more->hide();
	_more->setClickedCallback([=] {
		_expanded = !_expanded;
		toggled();
	});
}

not_null<Ui::FlatLabel*> Clamped::label() const {
	return _label.data();
}

int Clamped::resizeGetHeight(int newWidth) {
	const auto line = std::max(_st.style.lineHeight, _st.style.font->height);
	const auto limit = kTextLines * line;
	_st.maxHeight = 0;
	_label->resizeToWidth(newWidth);
	const auto overflow = (_label->height() > limit);
	if (overflow && !_expanded) {
		_st.maxHeight = limit;
		_label->resizeToWidth(newWidth);
	}
	_label->update();
	_more->setVisible(overflow);
	if (!overflow) {
		return _label->height();
	}
	_more->setText(Lower(_expanded ? u"Show less"_q : u"Show more"_q));
	return _label->height() + _more->height();
}

void Clamped::moveToLeft(int left, int top, int outerWidth) {
	_label->moveToLeft(left, top, outerWidth);
	_more->moveToLeft(left, top + _label->height(), outerWidth);
}

class Entry final : public Ui::RippleButton {
public:
	Entry(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		const Notice &notice,
		bool fresh);

	void refreshTime();

protected:
	void paintEvent(QPaintEvent *e) override;
	int resizeGetHeight(int newWidth) override;
	void contextMenuEvent(QContextMenuEvent *e) override;

private:
	[[nodiscard]] int left() const;
	[[nodiscard]] int right() const;
	void paintBadgedUserpic(QPainter &p, int x, int y, int size);
	void showMenu(Ui::PopupMenu *menu, QPoint globalPosition);
	void fillMenu(not_null<Ui::PopupMenu*> menu);
	void activate();

	const not_null<Window::SessionController*> _controller;
	const Notice _notice;
	const bool _fresh = false;
	bool _reply = false;
	Ui::Text::String _title = { 1 };
	QString _time;
	int _timeWidth = 0;
	int _timeTop = 0;
	int _titleWidth = 0;
	std::unique_ptr<Clamped> _value;
	std::unique_ptr<Clamped> _text;
	PeerData *_from = nullptr;
	Ui::PeerUserpicView _userpic;
	QImage _userpicCache;
	InMemoryKey _userpicKey;
	QImage _photo;
	QImage _photoCache;
	QRect _photoRect;
	std::vector<not_null<Ui::RoundButton*>> _buttons;
	base::unique_qptr<Ui::PopupMenu> _menu;

};

Entry::Entry(
	QWidget *parent,
	not_null<Window::SessionController*> controller,
	const Notice &notice,
	bool fresh)
: RippleButton(parent, st::defaultRippleAnimation)
, _controller(controller)
, _notice(notice)
, _fresh(fresh) {
	const auto session = &controller->session();
	_reply = (_notice.kind == NoticeKind::Mention)
		&& MentionNoticeReply(session, _notice);
	_title.setText(st::semiboldTextStyle, _notice.title);
	if (!_notice.value.text.isEmpty()) {
		_value = std::make_unique<Clamped>(
			this,
			_notice.value,
			Core::TextContext({ .session = session }),
			[=] { resizeToWidth(width()); });
		_value->label()->setAttribute(Qt::WA_TransparentForMouseEvents);
	}
	if (!_notice.text.text.isEmpty()) {
		_text = std::make_unique<Clamped>(
			this,
			_notice.text,
			Core::TextContext({ .session = session }),
			[=] { resizeToWidth(width()); });
		const auto label = _text->label();
		label->setClickHandlerFilter([=](
				const ClickHandlerPtr &handler,
				Qt::MouseButton button) {
			ActivateClickHandler(label, handler, ClickContext{
				.button = button,
				.other = LinkContext(_controller),
			});
			return false;
		});
		label->setContextMenuHook([=](Ui::FlatLabel::ContextMenuRequest r) {
			if (r.link) {
				label->fillContextMenu(r);
				r.menu->addSeparator();
			}
			fillMenu(r.menu);
		});
		if (_notice.kind == NoticeKind::Mention) {
			label->setAttribute(Qt::WA_TransparentForMouseEvents);
		}
	}
	if (!_notice.photo.isEmpty()) {
		_photo = NoticePhoto(session, _notice.photo);
	}
	for (const auto &button : _notice.buttons) {
		const auto raw = Ui::CreateChild<Ui::RoundButton>(
			this,
			rpl::single(button.text),
			st::defaultLightButton);
		raw->setTextTransform(Ui::RoundButtonTextTransform::NoTransform);
		const auto url = button.url;
		raw->setClickedCallback([=] {
			UrlClickHandler::Open(url, LinkContext(_controller));
		});
		_buttons.push_back(raw);
	}
	if (_notice.from) {
		_from = session->data().peerLoaded(PeerId(PeerIdHelper(_notice.from)));
		if (_from) {
			session->downloaderTaskFinished(
			) | rpl::on_next([=] {
				update();
			}, lifetime());
		}
	}
	if (_notice.peer
		|| _value
		|| (_notice.kind == NoticeKind::Update && !_buttons.empty())) {
		setCursor(style::cur_pointer);
	}
	setClickedCallback([=] {
		activate();
	});
	refreshTime();
}

void Entry::refreshTime() {
	const auto time = TimeAgo(_notice.date);
	if (_time != time) {
		_time = time;
		_timeWidth = st::normalFont->width(_time);
		if (width() > 0) {
			resizeToWidth(width());
		}
		update();
	}
}

int Entry::left() const {
	return st::boxRowPadding.left()
		+ style::ConvertScale(kIconSize)
		+ st::boxRowPadding.left();
}

int Entry::right() const {
	return st::boxRowPadding.right();
}

int Entry::resizeGetHeight(int newWidth) {
	const auto padding = st::boxRowPadding.left() / 2;
	const auto iconSize = style::ConvertScale(kIconSize);
	const auto available = std::max(newWidth - left() - right(), 1);
	const auto titled = !_notice.title.isEmpty();
	_titleWidth = std::max(
		available - _timeWidth - st::boxRowPadding.right() / 2,
		1);
	auto top = padding;
	_timeTop = padding;
	if (titled) {
		_timeTop += (st::semiboldFont->height - st::normalFont->height) / 2;
		top += _title.countHeight(_titleWidth);
	}
	const auto blocks = std::array{ _value.get(), _text.get() };
	auto heights = std::array<int, 2>();
	auto total = 0;
	for (auto i = 0; i != int(blocks.size()); ++i) {
		if (blocks[i]) {
			heights[i] = blocks[i]->resizeGetHeight(
				titled ? available : _titleWidth);
			total += heights[i];
		}
	}
	if (!titled && total) {
		top += std::max((iconSize - total) / 2, 0);
		_timeTop = top;
	}
	for (auto i = 0; i != int(blocks.size()); ++i) {
		if (blocks[i]) {
			blocks[i]->moveToLeft(left(), top, newWidth);
			top += heights[i];
		}
	}
	_photoRect = QRect();
	if (!_photo.isNull()) {
		top += padding;
		const auto maxHeight = style::ConvertScale(kPhotoMaxHeight);
		const auto size = _photo.size().scaled(
			available,
			maxHeight,
			Qt::KeepAspectRatio);
		_photoRect = QRect(left(), top, size.width(), size.height());
		top += size.height();
	}
	if (!_buttons.empty()) {
		top += padding / 2;
		const auto skip = style::ConvertScale(kButtonSkip);
		auto x = left() - st::defaultLightButton.padding.left();
		auto height = 0;
		for (const auto button : _buttons) {
			button->moveToLeft(x, top, newWidth);
			x += button->width() + skip;
			height = std::max(height, button->height());
		}
		top += height;
	}
	return std::max(
		top + padding,
		padding * 2 + style::ConvertScale(kIconSize));
}

void Entry::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	if (_fresh) {
		p.fillRect(rect(), st::windowBgOver);
	}
	paintRipple(p, 0, 0);
	const auto padding = st::boxRowPadding.left() / 2;
	const auto size = style::ConvertScale(kIconSize);
	const auto iconLeft = st::boxRowPadding.left();
	if (_from && _notice.kind == NoticeKind::Mention) {
		paintBadgedUserpic(p, iconLeft, padding, size);
	} else if (_from) {
		_from->paintUserpicLeft(
			p,
			_userpic,
			iconLeft,
			padding,
			width(),
			size);
	} else {
		{
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(Qt::NoPen);
			p.setBrush(KindColor(_notice));
			p.drawEllipse(iconLeft, padding, size, size);
		}
		const auto &icon = KindIcon(_notice.kind, _reply);
		icon.paint(
			p,
			iconLeft + (size - icon.width()) / 2,
			padding + (size - icon.height()) / 2,
			width(),
			st::settingsIconFg->c);
	}

	p.setPen(st::windowBoldFg);
	_title.draw(p, {
		.position = { left(), padding },
		.outerWidth = width(),
		.availableWidth = _titleWidth,
	});
	p.setPen(st::windowSubTextFg);
	p.setFont(st::normalFont);
	Ui::DrawTextLeft(
		p,
		width() - right() - _timeWidth,
		_timeTop,
		width(),
		_time,
		_timeWidth);

	if (!_photoRect.isEmpty()) {
		const auto ratio = style::DevicePixelRatio();
		if (_photoCache.size() != _photoRect.size() * ratio) {
			_photoCache = _photo.scaled(
				_photoRect.size() * ratio,
				Qt::IgnoreAspectRatio,
				Qt::SmoothTransformation);
			_photoCache.setDevicePixelRatio(ratio);
		}
		auto hq = PainterHighQualityEnabler(p);
		auto path = QPainterPath();
		path.addRoundedRect(
			_photoRect,
			st::roundRadiusLarge,
			st::roundRadiusLarge);
		p.setClipPath(path);
		p.drawImage(_photoRect, _photoCache);
		p.setClipping(false);
	}
}

void Entry::paintBadgedUserpic(QPainter &p, int x, int y, int size) {
	const auto badge = style::ConvertScale(kBadgeSize);
	const auto stroke = style::ConvertScale(kBadgeStroke);
	const auto inner = size - badge + style::ConvertScale(kBadgeShift);
	const auto ratio = style::DevicePixelRatio();
	const auto key = _from->userpicUniqueKey(_userpic);
	if (_userpicKey != key
		|| _userpicCache.size() != QSize(size, size) * ratio) {
		_userpicKey = key;
		_userpicCache = QImage(
			QSize(size, size) * ratio,
			QImage::Format_ARGB32_Premultiplied);
		_userpicCache.setDevicePixelRatio(ratio);
		_userpicCache.fill(Qt::transparent);
		auto q = QPainter(&_userpicCache);
		_from->paintUserpic(q, _userpic, 0, 0, size);
		auto hq = PainterHighQualityEnabler(q);
		q.setCompositionMode(QPainter::CompositionMode_Clear);
		q.setPen(Qt::NoPen);
		q.setBrush(Qt::black);
		q.drawEllipse(
			inner - stroke,
			inner - stroke,
			badge + 2 * stroke,
			badge + 2 * stroke);
	}
	const auto left = rtl() ? (width() - x - size) : x;
	p.drawImage(left, y, _userpicCache);
	const auto badgeLeft = left + inner;
	const auto badgeTop = y + inner;
	{
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(KindColor(_notice));
		p.drawEllipse(badgeLeft, badgeTop, badge, badge);
	}
	const auto &icon = MentionBadgeIcon(_reply);
	icon.paint(
		p,
		badgeLeft + (badge - icon.width()) / 2,
		badgeTop + (badge - icon.height()) / 2,
		width(),
		st::settingsIconFg->c);
}

void Entry::contextMenuEvent(QContextMenuEvent *e) {
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuWithIcons);
	fillMenu(_menu.get());
	_menu->popup(e->globalPos());
}

void Entry::fillMenu(not_null<Ui::PopupMenu*> menu) {
	const auto text = _value ? _notice.value : FullText(_notice);
	menu->addAction(Lower(u"Copy"_q), [=] {
		TextUtilities::SetClipboardText(TextForMimeData::Rich(
			base::duplicate(text)));
	}, &st::menuIconCopy);
	const auto session = &_controller->session();
	const auto id = _notice.id;
	menu->addAction(Lower(u"Delete"_q), [=] {
		crl::on_main(session, [=] {
			RemoveNotice(session, id);
		});
	}, &st::menuIconDelete);
}

void Entry::activate() {
	if (_value) {
		TextUtilities::SetClipboardText(TextForMimeData::Rich(
			base::duplicate(_notice.value)));
		_controller->showToast(Lower(u"Copied to clipboard."_q));
	} else if (_notice.kind == NoticeKind::Money) {
		if (!Platform::IsIOS()) {
			Wallet::ShowWallet(&_controller->session());
		}
	} else if (_notice.kind == NoticeKind::Mention && _notice.peer) {
		ShowMentionNotice(_controller, _notice);
	} else if (_notice.peer) {
		_controller->showPeerHistory(
			PeerId(PeerIdHelper(_notice.peer)),
			Window::SectionShow::Way::Forward);
	} else if (_notice.kind == NoticeKind::Update && !_buttons.empty()) {
		UrlClickHandler::Open(
			_notice.buttons.front().url,
			LinkContext(_controller));
	}
}

class NoticesSection final
	: public ::Settings::Section<NoticesSection> {
public:
	NoticesSection(
		QWidget *parent,
		not_null<Window::SessionController*> controller);

	[[nodiscard]] rpl::producer<QString> title() override;
	void fillTopBarMenu(const Ui::Menu::MenuCallback &addAction) override;
	base::weak_qptr<Ui::RpWidget> createPinnedToTop(
		not_null<QWidget*> parent) override;

private:
	void changed();
	void rebuild();

	const not_null<Main::Session*> _session;
	const not_null<Ui::VerticalLayout*> _content;
	Filter _filter = Filter::All;
	base::flat_set<uint64> _fresh;
	std::vector<uint64> _shown;
	std::vector<QPointer<Entry>> _entries;
	base::Timer _timer;
	bool _built = false;

};

NoticesSection::NoticesSection(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: ::Settings::Section<NoticesSection>(parent, controller)
, _session(&controller->session())
, _content(Ui::CreateChild<Ui::VerticalLayout>(this))
, _timer([=] {
	for (const auto &entry : _entries) {
		if (entry) {
			entry->refreshTime();
		}
	}
}) {
	Ui::ResizeFitChild(this, _content);
	_timer.callEach(kRefreshTimeAgo);
	NoticesChanges(
		_session
	) | rpl::on_next([=] {
		changed();
	}, lifetime());
	changed();
}

rpl::producer<QString> NoticesSection::title() {
	return rpl::single(Lower(u"Notifications"_q));
}

void NoticesSection::fillTopBarMenu(
		const Ui::Menu::MenuCallback &addAction) {
	if (Notices(_session).empty()) {
		return;
	}
	const auto session = _session;
	const auto window = controller();
	addAction({
		.text = Lower(u"Clear all"_q),
		.handler = [=] {
			window->show(Ui::MakeConfirmBox({
				.text = Lower(u"Clear all notifications?"_q),
				.confirmed = [=](Fn<void()> close) {
					ClearNotices(session);
					close();
				},
				.confirmText = Lower(u"Clear"_q),
				.confirmStyle = &st::attentionBoxButton,
			}));
		},
		.icon = &st::menuIconDeleteAttention,
		.isAttention = true,
	});
}

base::weak_qptr<Ui::RpWidget> NoticesSection::createPinnedToTop(
		not_null<QWidget*> parent) {
	const auto wrap = Ui::CreateChild<Ui::VerticalLayout>(parent.get());
	auto tabs = std::vector<Ui::SubTabs::Tab>();
	for (const auto &[filter, name] : {
			std::pair{ Filter::All, u"All"_q },
			std::pair{ Filter::Mentions, u"Mentions"_q },
			std::pair{ Filter::Limits, u"Limits"_q },
			std::pair{ Filter::Server, u"Server"_q },
			std::pair{ Filter::Tele, u"tele"_q },
			std::pair{ Filter::Copied, u"Copied"_q },
			std::pair{ Filter::Scripts, u"Scripts"_q } }) {
		tabs.push_back({
			.id = FilterId(filter),
			.text = { Lower(name) },
		});
	}
	const auto subtabs = wrap->add(
		object_ptr<Ui::SubTabs>(
			wrap,
			st::defaultSubTabs,
			Ui::SubTabs::Options{
				.selected = FilterId(_filter),
				.centered = true,
			},
			std::move(tabs)),
		QMargins(0, st::boxRowPadding.left() / 2, 0, 0));
	subtabs->activated(
	) | rpl::on_next([=](const QString &id) {
		subtabs->setActiveTab(id);
		const auto filter = FilterFromId(id);
		if (_filter != filter) {
			_filter = filter;
			rebuild();
		}
	}, subtabs->lifetime());
	wrap->paintRequest(
	) | rpl::on_next([=](QRect clip) {
		QPainter(wrap).fillRect(clip, st::windowBg);
	}, wrap->lifetime());
	return base::make_weak(static_cast<Ui::RpWidget*>(wrap));
}

void NoticesSection::changed() {
	auto unread = false;
	auto shown = std::vector<uint64>();
	for (const auto &notice : Notices(_session)) {
		if (notice.unread) {
			_fresh.emplace(notice.id);
			unread = true;
		}
		if (Matches(_filter, notice.kind)) {
			shown.push_back(notice.id);
		}
	}
	if (!_built || shown != _shown) {
		rebuild();
	}
	if (unread) {
		crl::on_main(this, [=] {
			MarkNoticesRead(_session);
		});
	}
}

void NoticesSection::rebuild() {
	_built = true;
	_shown.clear();
	_entries.clear();
	_content->clear();
	const auto &list = Notices(_session);
	for (const auto &notice : list) {
		if (!Matches(_filter, notice.kind)) {
			continue;
		}
		_shown.push_back(notice.id);
		_entries.push_back(_content->add(object_ptr<Entry>(
			_content,
			controller(),
			notice,
			_fresh.contains(notice.id))));
	}
	if (_shown.empty()) {
		_content->add(
			MakeMascotEmptyState(
				_content,
				MascotFace::Look,
				rpl::single(Lower(list.empty()
					? u"No notifications yet."_q
					: u"Nothing here."_q)),
				st::boxDividerLabel),
			st::boxRowPadding + QMargins(
				0,
				st::boxRowPadding.left(),
				0,
				st::boxRowPadding.left()));
	}
	_content->resizeToWidth(width());
}

} // namespace

void ShowNotices(not_null<Window::SessionController*> controller) {
	controller->showSettings(NoticesSection::Id());
}

} // namespace Tele

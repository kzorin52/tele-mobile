#include "tele/tele_shot.h"

#include "api/api_common.h"
#include "base/weak_ptr.h"
#include "chat_helpers/compose/compose_show.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "data/data_channel.h"
#include "data/data_chat_participant_status.h"
#include "data/data_forum_topic.h"
#include "data/data_groups.h"
#include "data/data_media_types.h"
#include "data/data_messages.h"
#include "data/data_peer.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "dialogs/dialogs_key.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/history_view_context_menu.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_list_widget.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "mainwidget.h"
#include "settings/settings_common.h"
#include "storage/localimageloader.h"
#include "storage/storage_media_prepare.h"
#include "tele/tele_docked_media.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "tele/tele_send_files.h"
#include "tele/tele_shot_sharp.h"
#include "tele/tele_translations.h"
#include "ui/cached_round_corners.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_style_radius.h"
#include "ui/chat/chat_theme.h"
#include "ui/chat/message_bubble.h"
#include "ui/effects/path_shift_gradient.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/toast/toast.h"
#include "ui/ui_utility.h"
#include "ui/userpic_view.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/menu/menu_action.h"
#include "ui/widgets/menu/menu_common.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/scroll_area.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_media_player.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QtCore/QBuffer>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QMimeData>
#include <QtGui/QClipboard>
#include <QtGui/QCursor>
#include <QtGui/QGuiApplication>

namespace Tele {
namespace {

using HistoryView::Context;
using HistoryView::Element;

constexpr auto kMaxSide = 16000;
constexpr auto kMaxPixels = 32 * 1024 * 1024;
constexpr auto kMaxScale = 4;
constexpr auto kScanStrip = 512;
constexpr auto kScanAlpha = 16;

constexpr auto kMaxSkippedScan = uint64(1'000'000);

struct ShotOptions {
	bool background = true;
	bool dates = false;
	bool skipped = false;
	bool transparent = false;
	bool incoming = false;
	uint16 hidden = uint16(ShotPart::Info);
	int scale = 1;
};

struct ShotFlags {
	uint16 hidden = 0;
	bool incoming = false;
};

struct PartKey {
	ShotPart part;
	const char *key;
};

constexpr auto kPartKeys = std::array{
	PartKey{ ShotPart::Names, "names" },
	PartKey{ ShotPart::Userpics, "userpics" },
	PartKey{ ShotPart::Replies, "replies" },
	PartKey{ ShotPart::Forwards, "forwards" },
	PartKey{ ShotPart::Previews, "previews" },
	PartKey{ ShotPart::Buttons, "buttons" },
	PartKey{ ShotPart::Reactions, "reactions" },
	PartKey{ ShotPart::Info, "info" },
};

[[nodiscard]] ShotOptions LoadOptions() {
	auto result = ShotOptions();
	const auto document = QJsonDocument::fromJson(ShotView().toUtf8());
	if (!document.isObject()) {
		return result;
	}
	const auto object = document.object();
	const auto flag = [&](const char *key, bool &value) {
		const auto i = object.find(QLatin1String(key));
		if (i != object.end() && i->isBool()) {
			value = i->toBool();
		}
	};
	flag("background", result.background);
	flag("dates", result.dates);
	flag("skipped", result.skipped);
	flag("transparent", result.transparent);
	for (const auto &[part, key] : kPartKeys) {
		auto shown = !(result.hidden & uint16(part));
		flag(key, shown);
		if (shown) {
			result.hidden &= ~uint16(part);
		} else {
			result.hidden |= uint16(part);
		}
	}
	const auto scale = object.value(u"scale"_q).toInt(result.scale);
	result.scale = std::clamp(scale, 1, kMaxScale);
	return result;
}

void SaveOptions(const ShotOptions &options) {
	auto object = QJsonObject();
	object.insert(u"background"_q, options.background);
	object.insert(u"dates"_q, options.dates);
	object.insert(u"skipped"_q, options.skipped);
	object.insert(u"transparent"_q, options.transparent);
	for (const auto &[part, key] : kPartKeys) {
		object.insert(QLatin1String(key), !(options.hidden & uint16(part)));
	}
	object.insert(u"scale"_q, options.scale);
	SetShotView(QString::fromUtf8(
		QJsonDocument(object).toJson(QJsonDocument::Compact)));
}

[[nodiscard]] bool &HidingButtons() {
	static auto result = false;
	return result;
}

class ButtonsScope final {
public:
	explicit ButtonsScope(bool hide) : _was(HidingButtons()) {
		HidingButtons() = hide;
	}
	~ButtonsScope() {
		HidingButtons() = _was;
	}

private:
	const bool _was = false;

};

using Keyboards = base::flat_map<
	not_null<HistoryItem*>,
	std::unique_ptr<ReplyKeyboard>>;

// keyboards belong to the item and are built once, outside the shot's
// emoji scope, so a shot lays out and paints its own ones
class KeyboardsScope final {
public:
	KeyboardsScope(
		const std::vector<not_null<HistoryItem*>> &items,
		Keyboards &keyboards)
	: _items(items)
	, _keyboards(keyboards) {
		if (!Depth()++) {
			swap();
		}
	}
	~KeyboardsScope() {
		if (!--Depth()) {
			swap();
		}
	}

private:
	[[nodiscard]] static int &Depth() {
		static auto result = 0;
		return result;
	}

	void swap() {
		for (const auto &item : _items) {
			if (const auto markup = item->Get<HistoryMessageReplyMarkup>()) {
				std::swap(markup->inlineKeyboard, _keyboards[item]);
			}
		}
	}

	const std::vector<not_null<HistoryItem*>> &_items;
	Keyboards &_keyboards;

};

[[nodiscard]] auto Registered()
-> base::flat_map<const HistoryView::ElementDelegate*, ShotFlags> & {
	static auto result = base::flat_map<
		const HistoryView::ElementDelegate*,
		ShotFlags>();
	return result;
}

[[nodiscard]] ShotFlags FlagsFor(not_null<const Element*> view) {
	const auto &registered = Registered();
	if (registered.empty()) {
		return {};
	}
	const auto i = registered.find(view->delegate().get());
	return (i != end(registered)) ? i->second : ShotFlags();
}

[[nodiscard]] int Padding() {
	return st::msgMargin.left();
}

[[nodiscard]] int TopPadding() {
	return std::max(Padding() - st::msgMargin.top(), 0);
}

[[nodiscard]] int BottomPadding() {
	return std::max(Padding() - st::msgMargin.bottom(), 0);
}

[[nodiscard]] int LayoutWidth(int chatWidth) {
	const auto skip = st::msgPhotoSkip
		+ st::msgMargin.left()
		+ st::msgMargin.right();
	return std::clamp(
		chatWidth,
		st::msgMinWidth + skip,
		st::msgMaxWidth + skip);
}

[[nodiscard]] bool Restricted(not_null<HistoryItem*> item) {
	return !item->history()->peer->allowsForwarding()
		|| item->forbidsForward()
		|| item->forbidsSaving();
}

[[nodiscard]] std::vector<not_null<HistoryItem*>> CollectItems(
		not_null<Main::Session*> session,
		const std::vector<FullMsgId> &ids) {
	auto &owner = session->data();
	auto result = std::vector<not_null<HistoryItem*>>();
	const auto add = [&](not_null<HistoryItem*> item) {
		if (!ranges::contains(result, item)) {
			result.push_back(item);
		}
	};
	for (const auto &id : ids) {
		const auto item = owner.message(id);
		if (!item || !item->isHistoryEntry() || item->isSponsored()) {
			continue;
		} else if (const auto group = owner.groups().find(item)) {
			for (const auto &part : group->items) {
				add(part);
			}
		} else {
			add(item);
		}
	}
	ranges::sort(result, [](
			not_null<HistoryItem*> a,
			not_null<HistoryItem*> b) {
		return a->position() < b->position();
	});
	return result;
}

using SkippedCounts = base::flat_map<FullMsgId, int>;

[[nodiscard]] SkippedCounts CountSkipped(
		const std::vector<not_null<HistoryItem*>> &items,
		Fn<bool(not_null<HistoryItem*>)> displayed) {
	auto result = SkippedCounts();
	if (!displayed) {
		return result;
	}
	for (auto i = 1; i < int(items.size()); ++i) {
		const auto from = items[i - 1];
		const auto till = items[i];
		if (from->history() != till->history()) {
			continue;
		}
		const auto owner = &till->history()->owner();
		const auto peer = till->history()->peer->id;
		const auto last = std::min(
			uint64(till->id.bare),
			uint64(from->id.bare) + kMaxSkippedScan);
		auto count = 0;
		auto groups = base::flat_set<not_null<const Data::Group*>>();
		for (auto id = uint64(from->id.bare) + 1; id < last; ++id) {
			const auto item = owner->message(peer, MsgId(int64(id)));
			if (!item || !displayed(item)) {
				continue;
			} else if (const auto group = owner->groups().find(item)) {
				if (!groups.emplace(group).second) {
					continue;
				}
			}
			++count;
		}
		if (count > 0) {
			result.emplace(till->fullId(), count);
		}
	}
	return result;
}

[[nodiscard]] QString SkippedText(int count) {
	return Lower(Plural(
		u"%1 message skipped"_q,
		u"%1 messages skipped"_q,
		count)).arg(count);
}

[[nodiscard]] QByteArray PngBytes(const QImage &image) {
	auto result = QByteArray();
	auto buffer = QBuffer(&result);
	buffer.open(QIODevice::WriteOnly);
	image.save(&buffer, "PNG");
	return result;
}

[[nodiscard]] bool FitsPhoto(QSize size) {
	const auto limit = PhotoSideLimit();
	return (size.width() <= limit)
		&& (size.height() <= limit)
		&& Ui::ValidateThumbDimensions(size.width(), size.height());
}

[[nodiscard]] bool CanSendShot(not_null<Data::Thread*> thread) {
	return Data::CanSendAnyOf(
		thread,
		ChatRestriction::SendPhotos | ChatRestriction::SendFiles);
}

[[nodiscard]] Ui::CornersPixmaps PrepareCorners(
		int radius,
		const style::color &bg,
		const style::color *shadow,
		int ratio) {
	const auto r = radius * ratio;
	const auto s = shadow ? (st::msgShadow * ratio) : 0;
	auto image = QImage(r * 3, r * 3 + s, QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);
	{
		auto p = QPainter(&image);
		auto hq = PainterHighQualityEnabler(p);
		p.setCompositionMode(QPainter::CompositionMode_Source);
		p.setPen(Qt::NoPen);
		if (shadow) {
			p.setBrush((*shadow)->b);
			p.drawRoundedRect(0, s, r * 3, r * 3, r, r);
		}
		p.setBrush(bg->b);
		p.drawRoundedRect(0, 0, r * 3, r * 3, r, r);
	}
	const auto parts = std::array{
		QRect(0, 0, r, r),
		QRect(r * 2, 0, r, r),
		QRect(0, r * 2, r, r + s),
		QRect(r * 2, r * 2, r, r + s),
	};
	auto result = Ui::CornersPixmaps();
	for (auto i = 0; i != 4; ++i) {
		result.p[i] = Ui::PixmapFromImage(image.copy(parts[i]));
		result.p[i].setDevicePixelRatio(ratio);
	}
	return result;
}

void ValidateCorners(
		Ui::CornersPixmaps &corners,
		int radius,
		const style::color &bg,
		const style::color *shadow,
		int ratio) {
	if (corners.p[0].isNull() || corners.p[0].devicePixelRatio() != ratio) {
		corners = PrepareCorners(radius, bg, shadow, ratio);
	}
}

void ValidateInvertedCorners(
		Ui::CornersPixmaps &corners,
		int radius,
		const style::color &bg,
		int ratio) {
	if (!corners.p[0].isNull() && corners.p[0].devicePixelRatio() == ratio) {
		return;
	}
	const auto size = radius * ratio;
	auto mask = QImage(size * 2, size * 2, QImage::Format_Grayscale8);
	{
		auto p = QPainter(&mask);
		auto hq = PainterHighQualityEnabler(p);
		p.fillRect(0, 0, size * 2, size * 2, Qt::white);
		p.setPen(Qt::NoPen);
		p.setBrush(Qt::black);
		p.drawEllipse(0, 0, size * 2, size * 2);
	}
	const auto circle = style::colorizeImage(mask, bg);
	const auto fill = [&](int index, int x, int y) {
		corners.p[index] = Ui::PixmapFromImage(
			circle.copy(QRect(x, y, size, size)));
		corners.p[index].setDevicePixelRatio(ratio);
	};
	fill(0, 0, 0);
	fill(1, size, 0);
	fill(2, size, size);
	fill(3, 0, size);
}

class ShotDelegate final : public HistoryView::DefaultElementDelegate {
public:
	ShotDelegate(
		not_null<const Ui::ChatStyle*> st,
		Context context,
		Fn<void()> update);
	~ShotDelegate();

	void setFlags(ShotFlags flags);

	Context elementContext() override;
	bool elementHideReply(not_null<const Element*> view) override;
	bool elementAnimationsPaused() override;
	not_null<Ui::PathShiftGradient*> elementPathShiftGradient() override;

private:
	const Context _context;
	const std::unique_ptr<Ui::PathShiftGradient> _pathGradient;

};

ShotDelegate::ShotDelegate(
	not_null<const Ui::ChatStyle*> st,
	Context context,
	Fn<void()> update)
: _context(context)
, _pathGradient(HistoryView::MakePathShiftGradient(st, std::move(update))) {
}

ShotDelegate::~ShotDelegate() {
	Registered().remove(this);
}

void ShotDelegate::setFlags(ShotFlags flags) {
	if (flags.hidden || flags.incoming) {
		Registered()[this] = flags;
	} else {
		Registered().remove(this);
	}
}

Context ShotDelegate::elementContext() {
	return _context;
}

bool ShotDelegate::elementHideReply(not_null<const Element*> view) {
	const auto &registered = Registered();
	const auto i = registered.find(this);
	return ((i != end(registered))
			&& (i->second.hidden & uint16(ShotPart::Replies)))
		|| DefaultElementDelegate::elementHideReply(view);
}

bool ShotDelegate::elementAnimationsPaused() {
	return false;
}

auto ShotDelegate::elementPathShiftGradient()
-> not_null<Ui::PathShiftGradient*> {
	return _pathGradient.get();
}

class ShotRenderer final : public base::has_weak_ptr {
public:
	ShotRenderer(
		not_null<Window::SessionController*> controller,
		std::vector<not_null<HistoryItem*>> items,
		SkippedCounts skipped,
		Context context,
		int chatWidth);
	~ShotRenderer();

	[[nodiscard]] rpl::producer<> repaints() const;
	[[nodiscard]] rpl::producer<int> layoutVersionValue() const;
	[[nodiscard]] rpl::producer<> removals() const;

	[[nodiscard]] const ShotOptions &options() const;
	void setOptions(ShotOptions options);

	[[nodiscard]] QSize size() const;
	[[nodiscard]] QSize exportSize() const;
	[[nodiscard]] int shownCount() const;
	[[nodiscard]] int totalCount() const;
	[[nodiscard]] HistoryItem *firstItem() const;
	[[nodiscard]] bool hasOutgoing() const;
	[[nodiscard]] bool hasSkipped() const;

	void paint(QPainter &p, QRect clip, int ratio);
	[[nodiscard]] QImage render();

private:
	struct Background {
		not_null<Ui::ChatTheme*> theme;
		QString key;
		qint64 prepared = 0;
		qint64 gradient = 0;
		QSize size;
		int ratio = 0;
		QImage image;
	};

	void subscribe();
	void applyFlags();
	[[nodiscard]] not_null<const Ui::ChatStyle*> style();
	void validateCorners(int ratio);
	[[nodiscard]] const Ui::BubblePattern *bubblesPattern(
		not_null<Ui::ChatTheme*> theme,
		int ratio);
	void schedule(bool full);
	void clear();
	void rebuild();
	void loadPhotos();
	void relayout();
	void refreshAttachments(int till);
	void computeBounds();
	void scanBounds(int &left, int &right);
	[[nodiscard]] int exportRatio() const;
	void paintContent(QPainter &p, QRect clip, int ratio);
	void paintUserpic(QPainter &p, not_null<Element*> view, int top);
	void paintDates(QPainter &p, QRect clip);
	void paintSkipped(QPainter &p, QRect clip);
	[[nodiscard]] int skippedBefore(int index) const;
	[[nodiscard]] int skippedHeight() const;
	void paintBackground(QPainter &p, QRect clip, int ratio);
	void validateBackground(
		not_null<Ui::ChatTheme*> theme,
		QSize size,
		int ratio);

	const not_null<Window::SessionController*> _controller;
	std::vector<not_null<HistoryItem*>> _items;
	const SkippedCounts _skipped;
	Keyboards _keyboards;
	const int _chatWidth = 0;
	const int _liveHeight = 0;
	const std::unique_ptr<Ui::ChatStyle> _style;
	base::weak_ptr<Ui::ChatTheme> _styleTheme;
	const std::unique_ptr<ShotDelegate> _delegate;
	std::vector<std::unique_ptr<Element>> _views;
	base::flat_set<const Element*> _viewSet;
	base::flat_set<not_null<Element*>> _dirty;
	std::vector<int> _tops;
	std::vector<std::pair<int, QString>> _skippedPills;
	base::flat_map<not_null<PeerData*>, Ui::PeerUserpicView> _userpics;
	base::flat_map<FullMsgId, Ui::PeerUserpicView> _hiddenUserpics;
	std::optional<Background> _background;
	std::vector<std::shared_ptr<Data::PhotoMedia>> _photos;
	std::unique_ptr<Ui::BubblePattern> _pattern;
	const Ui::BubblePattern *_patternSource = nullptr;
	qint64 _patternKey = 0;
	int _patternRatio = 0;
	ShotOptions _options;
	int _width = 0;
	int _height = 0;
	int _shown = 0;
	int _cropLeft = 0;
	int _cropWidth = 0;
	bool _scheduled = false;
	bool _pendingRebuild = false;
	bool _layingOut = false;
	bool _hasOutgoing = false;
	rpl::event_stream<> _repaints;
	rpl::event_stream<> _removals;
	rpl::variable<int> _layoutVersion = 0;
	rpl::lifetime _lifetime;

};

ShotRenderer::ShotRenderer(
	not_null<Window::SessionController*> controller,
	std::vector<not_null<HistoryItem*>> items,
	SkippedCounts skipped,
	Context context,
	int chatWidth)
: _controller(controller)
, _items(std::move(items))
, _skipped(std::move(skipped))
, _chatWidth(chatWidth)
, _liveHeight(controller->content()->height())
, _style(std::make_unique<Ui::ChatStyle>(
	controller->session().colorIndicesValue()))
, _delegate(std::make_unique<ShotDelegate>(
	_style.get(),
	context,
	[=] { _repaints.fire({}); })) {
	_options = LoadOptions();
	applyFlags();
	subscribe();
	rebuild();
	_hasOutgoing = ranges::any_of(_views, [](const auto &view) {
		return view->hasOutLayout();
	});
}

void ShotRenderer::applyFlags() {
	_delegate->setFlags({
		.hidden = _options.hidden,
		.incoming = _options.incoming,
	});
}

bool ShotRenderer::hasOutgoing() const {
	return _hasOutgoing;
}

bool ShotRenderer::hasSkipped() const {
	return !_skipped.empty();
}

int ShotRenderer::skippedBefore(int index) const {
	if (!_options.skipped || index <= 0 || index >= int(_views.size())) {
		return 0;
	}
	const auto i = _skipped.find(_views[index]->data()->fullId());
	return (i != end(_skipped)) ? i->second : 0;
}

int ShotRenderer::skippedHeight() const {
	return st::msgServiceMargin.top()
		+ st::msgServicePadding.top()
		+ st::msgServiceFont->height
		+ st::msgServicePadding.bottom()
		+ st::msgServiceMargin.bottom();
}

not_null<const Ui::ChatStyle*> ShotRenderer::style() {
	const auto theme = _controller->currentChatTheme();
	if (_styleTheme.get() != theme.get()) {
		_style->apply(theme);
		_styleTheme = base::make_weak(theme.get());
	}
	return _style.get();
}

void ShotRenderer::validateCorners(int ratio) {
	const auto st = style();
	for (const auto outbg : { false, true }) {
		auto &message = const_cast<Ui::MessageStyle&>(
			st->messageStyle(outbg, false));
		ValidateCorners(
			message.msgBgCornersSmall,
			Ui::BubbleRadiusSmall(),
			message.msgBg,
			&message.msgShadow,
			ratio);
		ValidateCorners(
			message.msgBgCornersLarge,
			Ui::BubbleRadiusLarge(),
			message.msgBg,
			&message.msgShadow,
			ratio);
	}
	const auto date = (st::msgDateImgPadding.y() * 2 + st::normalFont->height)
		/ 2;
	for (const auto selected : { false, true }) {
		auto &image = const_cast<Ui::MessageImageStyle&>(
			st->imageStyle(selected));
		ValidateCorners(
			image.msgDateImgBgCorners,
			date,
			image.msgDateImgBg,
			nullptr,
			ratio);
		ValidateCorners(
			image.msgServiceBgCornersSmall,
			Ui::BubbleRadiusSmall(),
			image.msgServiceBg,
			nullptr,
			ratio);
		ValidateCorners(
			image.msgServiceBgCornersLarge,
			Ui::BubbleRadiusLarge(),
			image.msgServiceBg,
			nullptr,
			ratio);
		ValidateCorners(
			image.msgShadowCornersSmall,
			Ui::BubbleRadiusSmall(),
			image.msgShadow,
			nullptr,
			ratio);
		ValidateCorners(
			image.msgShadowCornersLarge,
			Ui::BubbleRadiusLarge(),
			image.msgShadow,
			nullptr,
			ratio);
	}
	ValidateCorners(
		const_cast<Ui::CornersPixmaps&>(st->serviceBgCornersNormal()),
		Ui::HistoryServiceMsgRadius(),
		st->msgServiceBg(),
		nullptr,
		ratio);
	ValidateInvertedCorners(
		const_cast<Ui::CornersPixmaps&>(st->serviceBgCornersInverted()),
		Ui::HistoryServiceMsgInvertedRadius(),
		st->msgServiceBg(),
		ratio);
	for (auto i = 0; i != int(Ui::CachedCornerRadius::kCount); ++i) {
		const auto radius = Ui::CachedCornerRadius(i);
		ValidateCorners(
			const_cast<Ui::CornersPixmaps&>(
				st->msgSelectOverlayCorners(radius)),
			Ui::CachedCornerRadiusValue(radius),
			st->msgSelectOverlay(),
			nullptr,
			ratio);
	}
}

ShotRenderer::~ShotRenderer() {
	clear();
}

rpl::producer<> ShotRenderer::repaints() const {
	return _repaints.events();
}

rpl::producer<int> ShotRenderer::layoutVersionValue() const {
	return _layoutVersion.value();
}

rpl::producer<> ShotRenderer::removals() const {
	return _removals.events();
}

const ShotOptions &ShotRenderer::options() const {
	return _options;
}

void ShotRenderer::setOptions(ShotOptions options) {
	const auto rebuildNeeded = (_options.dates != options.dates)
		|| (_options.skipped != options.skipped)
		|| (_options.incoming != options.incoming)
		|| (_options.hidden != options.hidden);
	const auto scaleChanged = (_options.scale != options.scale);
	_options = options;
	SaveOptions(_options);
	if (rebuildNeeded) {
		applyFlags();
		rebuild();
	} else if (scaleChanged) {
		relayout();
	} else {
		_repaints.fire({});
	}
}

QSize ShotRenderer::size() const {
	return QSize(_cropWidth, _height);
}

QSize ShotRenderer::exportSize() const {
	return size() * exportRatio();
}

int ShotRenderer::exportRatio() const {
	return style::DevicePixelRatio() * _options.scale;
}

int ShotRenderer::shownCount() const {
	return _shown;
}

int ShotRenderer::totalCount() const {
	return int(_views.size());
}

HistoryItem *ShotRenderer::firstItem() const {
	return _items.empty() ? nullptr : _items.front().get();
}

void ShotRenderer::subscribe() {
	const auto session = &_controller->session();
	auto &owner = session->data();
	const auto ours = [=](not_null<const HistoryItem*> item) {
		return ranges::any_of(_items, [&](not_null<HistoryItem*> mine) {
			return (mine.get() == item.get());
		});
	};

	owner.viewRepaintRequest(
	) | rpl::filter([=](const Data::RequestViewRepaint &data) {
		return _viewSet.contains(data.view.get());
	}) | rpl::on_next([=](const Data::RequestViewRepaint &) {
		_repaints.fire({});
	}, _lifetime);

	owner.itemRepaintRequest(
	) | rpl::filter(ours) | rpl::on_next([=](
			not_null<const HistoryItem*>) {
		_repaints.fire({});
	}, _lifetime);

	session->downloaderTaskFinished(
	) | rpl::on_next([=] {
		_repaints.fire({});
	}, _lifetime);

	style::PaletteChanged(
	) | rpl::on_next([=] {
		_background = std::nullopt;
		_repaints.fire({});
	}, _lifetime);

	owner.viewResizeRequest(
	) | rpl::filter([=](not_null<Element*> view) {
		return !_layingOut && _viewSet.contains(view.get());
	}) | rpl::on_next([=](not_null<Element*> view) {
		_dirty.emplace(view);
		schedule(false);
	}, _lifetime);

	owner.itemResizeRequest(
	) | rpl::filter([=](not_null<const HistoryItem*> item) {
		return !_layingOut && ours(item);
	}) | rpl::on_next([=](not_null<const HistoryItem*> item) {
		for (const auto &view : _views) {
			if (view->data() == item) {
				_dirty.emplace(view.get());
			}
		}
		schedule(false);
	}, _lifetime);

	owner.itemViewRefreshRequest(
	) | rpl::filter(ours) | rpl::on_next([=](
			not_null<const HistoryItem*>) {
		schedule(true);
	}, _lifetime);

	owner.itemDataChanges(
	) | rpl::filter(ours) | rpl::on_next([=](not_null<HistoryItem*> item) {
		const auto scope = ShotEmojiScope();
		const auto buttons = ButtonsScope(
			_options.hidden & uint16(ShotPart::Buttons));
		const auto keyboards = KeyboardsScope(_items, _keyboards);
		for (const auto &view : _views) {
			if (view->data() == item) {
				view->itemDataChanged();
			}
		}
	}, _lifetime);

	owner.itemRemoved(
	) | rpl::filter(ours) | rpl::on_next([=](
			not_null<const HistoryItem*>) {
		clear();
		_items.clear();
		_keyboards.clear();
		_removals.fire({});
	}, _lifetime);
}

void ShotRenderer::schedule(bool full) {
	if (full) {
		_pendingRebuild = true;
	}
	if (_scheduled) {
		return;
	}
	_scheduled = true;
	crl::on_main(this, [=] {
		_scheduled = false;
		if (base::take(_pendingRebuild)) {
			rebuild();
		} else {
			relayout();
		}
	});
}

void ShotRenderer::clear() {
	_dirty.clear();
	_viewSet.clear();
	_tops.clear();
	_skippedPills.clear();
	_shown = 0;
	base::take(_views);
}

void ShotRenderer::rebuild() {
	const auto scope = ShotEmojiScope();
	const auto buttons = ButtonsScope(
		_options.hidden & uint16(ShotPart::Buttons));
	clear();
	_keyboards.clear();
	const auto keyboards = KeyboardsScope(_items, _keyboards);
	loadPhotos();
	for (const auto &item : _items) {
		auto view = item->createView(_delegate.get());
		_viewSet.emplace(view.get());
		_views.push_back(std::move(view));
	}
	relayout();
}

void ShotRenderer::loadPhotos() {
	if (!_photos.empty()) {
		return;
	}
	for (const auto &item : _items) {
		const auto media = item->media();
		const auto photo = media ? media->photo() : nullptr;
		if (!photo) {
			continue;
		}
		auto view = photo->createMediaView();
		if (!view->loaded()) {
			photo->load(Data::PhotoSize::Large, item->fullId());
		}
		_photos.push_back(std::move(view));
	}
}

void ShotRenderer::refreshAttachments(int till) {
	Element *previous = nullptr;
	for (auto i = 0; i != till; ++i) {
		const auto view = _views[i].get();
		if (view->isHidden()) {
			view->setDisplayDate(false);
			continue;
		} else if (!previous) {
			view->setDisplayDate(_options.dates);
			view->setAttachToPrevious(false);
		} else {
			view->setDisplayDate(_options.dates
				&& ((view->dateTime().date()
					!= previous->dateTime().date())
					|| previous->data()->hideDisplayDate()));
			const auto attached = !skippedBefore(i)
				&& view->computeIsAttachToPrevious(previous);
			view->setAttachToPrevious(attached, previous);
			previous->setAttachToNext(attached, view);
		}
		previous = view;
	}
	if (previous) {
		previous->setAttachToNext(false);
	}
}

void ShotRenderer::relayout() {
	const auto scope = ShotEmojiScope();
	const auto buttons = ButtonsScope(
		_options.hidden & uint16(ShotPart::Buttons));
	const auto keyboards = KeyboardsScope(_items, _keyboards);
	_layingOut = true;
	for (const auto &view : base::take(_dirty)) {
		view->initDimensions();
	}
	_width = LayoutWidth(_chatWidth);
	const auto ratio = exportRatio();
	const auto limit = std::min(
		kMaxSide,
		kMaxPixels / std::max(_width * ratio, 1)) / ratio;
	const auto count = int(_views.size());
	refreshAttachments(count);
	auto top = TopPadding();
	auto shown = 0;
	for (; shown != count; ++shown) {
		const auto height = _views[shown]->resizeGetHeight(_width)
			+ (skippedBefore(shown) ? skippedHeight() : 0);
		if (shown > 0 && top + height + BottomPadding() > limit) {
			break;
		}
		top += height;
	}
	if (shown < count) {
		refreshAttachments(shown);
	}
	_tops.clear();
	_skippedPills.clear();
	top = TopPadding();
	for (auto i = 0; i != shown; ++i) {
		if (const auto count = skippedBefore(i)) {
			_skippedPills.emplace_back(top, SkippedText(count));
			top += skippedHeight();
		}
		_tops.push_back(top);
		top += _views[i]->resizeGetHeight(_width);
	}
	_shown = shown;
	_height = std::min(top + BottomPadding(), limit);
	computeBounds();
	_layingOut = false;
	_layoutVersion = _layoutVersion.current() + 1;
}

void ShotRenderer::computeBounds() {
	auto left = _width;
	auto right = 0;
	const auto add = [&](int from, int till) {
		if (from < till) {
			left = std::min(left, from);
			right = std::max(right, till);
		}
	};
	auto badge = 0;
	for (auto i = 0; i != _shown; ++i) {
		const auto view = _views[i].get();
		if (view->isHidden()) {
			continue;
		}
		const auto inner = view->innerGeometry();
		add(inner.x(), inner.x() + inner.width());
		if (view->hasFromPhoto()) {
			add(st::historyPhotoLeft, st::historyPhotoLeft + st::msgPhotoSize);
		}
		if (const auto date = view->Get<HistoryView::DateBadge>()) {
			badge = std::max(
				badge,
				date->width
					+ st::msgServicePadding.left()
					+ st::msgServicePadding.right());
		}
	}
	for (const auto &[pillTop, text] : _skippedPills) {
		badge = std::max(
			badge,
			st::msgServiceFont->width(text)
				+ st::msgServicePadding.left()
				+ st::msgServicePadding.right());
	}
	scanBounds(left, right);
	if (left >= right) {
		left = 0;
		right = _width;
	}
	left = std::max(left - Padding(), 0);
	right = std::min(right + Padding(), _width);
	const auto need = std::min(badge + 2 * Padding(), _width);
	if (right - left < need) {
		const auto add = need - (right - left);
		left = std::max(left - add / 2, 0);
		right = std::min(left + need, _width);
		left = right - need;
	}
	_cropLeft = left;
	_cropWidth = std::max(right - left, 1);
}

void ShotRenderer::scanBounds(int &left, int &right) {
	if (_width <= 0 || _height <= 0) {
		return;
	}
	auto image = QImage(
		QSize(_width, kScanStrip),
		QImage::Format_ARGB32_Premultiplied);
	for (auto y = 0; y < _height; y += kScanStrip) {
		image.fill(Qt::transparent);
		{
			auto p = QPainter(&image);
			p.translate(0, -y);
			paintContent(
				p,
				QRect(0, y, _width, kScanStrip),
				style::DevicePixelRatio());
		}
		const auto rows = std::min(kScanStrip, _height - y);
		for (auto row = 0; row != rows; ++row) {
			const auto line = reinterpret_cast<const QRgb*>(
				image.constScanLine(row));
			for (auto x = 0; x < left; ++x) {
				if (qAlpha(line[x]) > kScanAlpha) {
					left = x;
					break;
				}
			}
			for (auto x = _width; x > right; --x) {
				if (qAlpha(line[x - 1]) > kScanAlpha) {
					right = x;
					break;
				}
			}
		}
	}
}

void ShotRenderer::paint(QPainter &p, QRect clip, int ratio) {
	clip = clip.intersected(QRect(QPoint(), size()));
	if (clip.isEmpty() || _views.empty()) {
		return;
	}
	const auto st = style();
	if (_options.background) {
		paintBackground(p, clip, ratio);
	} else if (!_options.transparent) {
		p.fillRect(clip, st->windowBg()->c);
	}
	p.translate(-_cropLeft, 0);
	paintContent(p, clip.translated(_cropLeft, 0), ratio);
	p.translate(_cropLeft, 0);
	paintDates(p, clip);
	paintSkipped(p, clip);
}

QImage ShotRenderer::render() {
	const auto ratio = exportRatio();
	const auto full = size();
	auto result = QImage(full * ratio, QImage::Format_ARGB32_Premultiplied);
	result.setDevicePixelRatio(ratio);
	result.fill(Qt::transparent);
	{
		const auto sharp = ShotSharpScope(ratio, style());
		auto p = QPainter(&result);
		if (ratio != style::DevicePixelRatio()) {
			p.setRenderHint(QPainter::SmoothPixmapTransform);
		}
		paint(p, QRect(QPoint(), full), ratio);
	}
	result.setDevicePixelRatio(1.);
	return result;
}

void ShotRenderer::paintContent(QPainter &p, QRect clip, int ratio) {
	const auto scope = ShotEmojiScope();
	const auto buttons = ButtonsScope(
		_options.hidden & uint16(ShotPart::Buttons));
	const auto keyboards = KeyboardsScope(_items, _keyboards);
	validateCorners(ratio);
	ValidateShotTextQuotes(style());
	const auto st = style();
	const auto theme = _controller->currentChatTheme();
	const auto viewport = std::max(_height, _liveHeight);
	auto context = Ui::ChatPaintContext{
		.st = st,
		.bubblesPattern = bubblesPattern(theme.get(), ratio),
		.viewport = QRect(0, _height - viewport, _width, viewport),
		.area = QRect(0, 0, _width, _height),
		.clip = clip,
		.now = crl::now(),
	};
	const auto till = clip.y() + clip.height();
	for (auto i = 0; i != _shown; ++i) {
		const auto view = _views[i].get();
		const auto top = _tops[i];
		const auto height = view->height();
		if (top >= till) {
			break;
		} else if (top + height <= clip.y() || view->isHidden()) {
			continue;
		}
		context.outbg = view->hasOutLayout();
		p.translate(0, top);
		view->draw(p, context.translated(0, -top));
		p.translate(0, -top);
	}
	for (auto i = 0; i != _shown; ++i) {
		const auto view = _views[i].get();
		if (view->isHidden() || !view->displayFromPhoto()) {
			continue;
		}
		const auto top = _tops[i]
			+ view->height()
			- view->marginBottom()
			- st::msgPhotoSize;
		if (top < till && top + st::msgPhotoSize > clip.y()) {
			paintUserpic(p, view, top);
		}
	}
}

const Ui::BubblePattern *ShotRenderer::bubblesPattern(
		not_null<Ui::ChatTheme*> theme,
		int ratio) {
	const auto original = theme->bubblesBackgroundPattern();
	if (!original || ratio <= style::DevicePixelRatio()) {
		return original;
	}
	const auto key = original->pixmap.cacheKey();
	if (!_pattern
		|| _patternSource != original
		|| _patternKey != key
		|| _patternRatio != ratio) {
		_pattern = ShotBubblePattern(*original, style(), ratio);
		_patternSource = original;
		_patternKey = key;
		_patternRatio = ratio;
	}
	return _pattern.get();
}

void ShotRenderer::paintUserpic(
		QPainter &p,
		not_null<Element*> view,
		int top) {
	const auto item = view->data();
	if (const auto from = view->displayFrom()) {
		from->paintUserpicLeft(
			p,
			_userpics[from],
			st::historyPhotoLeft,
			top,
			_width,
			st::msgPhotoSize);
	} else if (const auto info = item->displayHiddenSenderInfo()) {
		if (info->customUserpic.empty()) {
			info->emptyUserpic.paintCircle(
				p,
				st::historyPhotoLeft,
				top,
				_width,
				st::msgPhotoSize);
		} else {
			const auto valid = info->paintCustomUserpic(
				p,
				_hiddenUserpics[item->fullId()],
				st::historyPhotoLeft,
				top,
				_width,
				st::msgPhotoSize);
			if (!valid) {
				info->customUserpic.load(
					&item->history()->session(),
					item->fullId());
			}
		}
	}
}

void ShotRenderer::paintDates(QPainter &p, QRect clip) {
	const auto st = style();
	const auto till = clip.y() + clip.height();
	const auto &margin = st::msgServiceMargin;
	const auto &padding = st::msgServicePadding;
	const auto &font = st::msgServiceFont;
	const auto height = padding.top() + font->height + padding.bottom();
	const auto radius = Ui::HistoryServiceMsgRadius();
	for (auto i = 0; i != _shown; ++i) {
		const auto view = _views[i].get();
		const auto top = _tops[i];
		if (top >= till) {
			break;
		}
		const auto date = view->Get<HistoryView::DateBadge>();
		if (!date || top + date->height() <= clip.y()) {
			continue;
		}
		const auto available = _cropWidth - 2 * margin.left();
		const auto left = margin.left()
			+ (available - date->width - padding.left() - padding.right())
				/ 2;
		const auto rect = QRect(
			left,
			top + margin.top(),
			date->width + padding.left() + padding.left(),
			height);
		{
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(Qt::NoPen);
			p.setBrush(st->msgServiceBg());
			p.drawRoundedRect(rect, radius, radius);
		}
		p.setFont(font);
		p.setPen(st->msgServiceFg());
		p.drawText(
			left + padding.left(),
			top + margin.top() + padding.top() + font->ascent,
			date->text);
	}
}

void ShotRenderer::paintSkipped(QPainter &p, QRect clip) {
	const auto st = style();
	const auto till = clip.y() + clip.height();
	const auto &margin = st::msgServiceMargin;
	const auto &padding = st::msgServicePadding;
	const auto &font = st::msgServiceFont;
	const auto height = padding.top() + font->height + padding.bottom();
	const auto radius = Ui::HistoryServiceMsgRadius();
	for (const auto &[top, text] : _skippedPills) {
		if (top >= till || top + skippedHeight() <= clip.y()) {
			continue;
		}
		const auto width = font->width(text);
		const auto available = _cropWidth - 2 * margin.left();
		const auto left = margin.left()
			+ (available - width - padding.left() - padding.right()) / 2;
		const auto rect = QRect(
			left,
			top + margin.top(),
			width + padding.left() + padding.right(),
			height);
		{
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(Qt::NoPen);
			p.setBrush(st->msgServiceBg());
			p.drawRoundedRect(rect, radius, radius);
		}
		p.setFont(font);
		p.setPen(st->msgServiceFg());
		p.drawText(
			left + padding.left(),
			top + margin.top() + padding.top() + font->ascent,
			text);
	}
}

void ShotRenderer::paintBackground(QPainter &p, QRect clip, int ratio) {
	const auto theme = _controller->currentChatTheme();
	if (const auto color = theme->background().colorForFill) {
		p.fillRect(clip, *color);
		return;
	}
	const auto chunk = std::max(
		std::min(_height, std::max(_liveHeight, _cropWidth)),
		1);
	validateBackground(theme, QSize(_cropWidth, chunk), ratio);
	if (!_background || _background->image.isNull()) {
		p.fillRect(clip, style()->windowBg()->c);
		return;
	}
	const auto &image = _background->image;
	auto hq = PainterHighQualityEnabler(p);
	for (auto y = 0, index = 0; y < _height; y += chunk, ++index) {
		const auto rect = QRect(0, y, _cropWidth, chunk);
		const auto fill = rect.intersected(clip);
		if (fill.isEmpty()) {
			continue;
		}
		p.save();
		p.setClipRect(fill, Qt::IntersectClip);
		if (index % 2) {
			p.translate(0, y + chunk);
			p.scale(1., -1.);
			p.drawImage(QRect(0, 0, _cropWidth, chunk), image);
		} else {
			p.drawImage(rect, image);
		}
		p.restore();
	}
}

void ShotRenderer::validateBackground(
		not_null<Ui::ChatTheme*> theme,
		QSize size,
		int ratio) {
	const auto &background = theme->background();
	const auto prepared = background.prepared.cacheKey();
	const auto gradient = background.gradientForFill.cacheKey();
	if (_background
		&& _background->theme == theme
		&& _background->key == background.key
		&& _background->prepared == prepared
		&& _background->gradient == gradient
		&& _background->size == size
		&& _background->ratio == ratio) {
		return;
	}
	const auto styleRatio = style::DevicePixelRatio();
	const auto area = QSize(
		(size.width() * ratio + styleRatio - 1) / styleRatio,
		(size.height() * ratio + styleRatio - 1) / styleRatio);
	auto image = QImage(size * ratio, QImage::Format_ARGB32_Premultiplied);
	image.fill(style()->windowBg()->c);
	if (const auto request = theme->cacheBackgroundRequest(area)) {
		auto cached = Ui::CacheBackground(request);
		cached.image.setDevicePixelRatio(1.);
		auto q = QPainter(&image);
		q.drawImage(
			cached.x * styleRatio,
			cached.y * styleRatio,
			cached.image);
	}
	image.setDevicePixelRatio(ratio);
	_background = Background{
		.theme = theme,
		.key = background.key,
		.prepared = prepared,
		.gradient = gradient,
		.size = size,
		.ratio = ratio,
		.image = std::move(image),
	};
}

void PaintChecker(QPainter &p, QRect rect) {
	static const auto brush = [] {
		const auto cell = style::ConvertScale(8);
		auto image = QImage(
			QSize(cell, cell) * 2,
			QImage::Format_ARGB32_Premultiplied);
		image.fill(QColor(255, 255, 255));
		auto q = QPainter(&image);
		q.fillRect(0, 0, cell, cell, QColor(204, 204, 204));
		q.fillRect(cell, cell, cell, cell, QColor(204, 204, 204));
		q.end();
		return QBrush(image);
	}();
	p.fillRect(rect, brush);
}

void CopyShot(
		not_null<ShotRenderer*> shot,
		std::shared_ptr<Main::SessionShow> show) {
	auto image = shot->render();
	if (image.isNull()) {
		return;
	}
	auto mime = std::make_unique<QMimeData>();
	mime->setData(u"image/png"_q, PngBytes(image));
	mime->setImageData(std::move(image));
	QGuiApplication::clipboard()->setMimeData(mime.release());
	ShowTeleToast(show, {
		.text = { Lower(u"Shot copied to clipboard."_q) },
		.iconLottie = u"toast/copy"_q,
		.iconLottieSize = st::toastLottieIconSize,
	});
}

void SaveShot(
		not_null<Ui::GenericBox*> box,
		not_null<ShotRenderer*> shot,
		std::shared_ptr<Main::SessionShow> show) {
	FileDialog::GetWritePath(
		Core::App().getFileDialogParent(),
		Lower(u"Save shot"_q),
		u"PNG Image (*.png);;"_q + FileDialog::AllFilesFilter(),
		filedialogDefaultName(u"shot"_q, u".png"_q),
		crl::guard(box, [=](const QString &path) {
			if (path.isEmpty()) {
				return;
			}
			const auto image = shot->render();
			if (image.isNull() || !image.save(path, "PNG")) {
				ShowTeleToast(show, Lower(u"Couldn't save the shot."_q));
			}
		}));
}

void SendShot(
		not_null<Window::SessionController*> controller,
		not_null<Data::Thread*> thread,
		QImage &&image,
		bool asFile,
		Fn<void()> sent) {
	auto content = PngBytes(image);
	auto list = Storage::PrepareMediaFromImage(
		std::move(image),
		std::move(content),
		st::sendMediaPreviewSize);
	if (asFile) {
		list.overrideSendImagesAsPhotos = false;
	}
	if (DockedAdd(thread, controller->uiShow(), list)) {
		if (controller->activeChatCurrent().thread() != thread) {
			controller->showThread(
				thread,
				ShowAtTheEndMsgId,
				Window::SectionShow::Way::ClearStack);
		}
		if (sent) {
			sent();
		}
		return;
	}
	ShowSendFilesBox(controller, thread, std::move(list), std::move(sent));
}

class ShotGrid final : public Ui::RpWidget {
public:
	using RpWidget::RpWidget;

	void add(not_null<Ui::RpWidget*> cell);

private:
	int resizeGetHeight(int newWidth) override;

	std::vector<not_null<Ui::RpWidget*>> _cells;
	bool _inResize = false;

};

void ShotGrid::add(not_null<Ui::RpWidget*> cell) {
	_cells.push_back(cell);
	cell->heightValue() | rpl::on_next([=] {
		if (!_inResize) {
			resizeToWidth(width());
		}
	}, cell->lifetime());
}

int ShotGrid::resizeGetHeight(int newWidth) {
	if (newWidth <= 0) {
		return 0;
	}
	_inResize = true;
	const auto guard = gsl::finally([&] { _inResize = false; });

	const auto columns = (newWidth >= 2 * st::boxWidth) ? 2 : 1;
	const auto cellWidth = newWidth / columns;
	const auto count = int(_cells.size());
	auto top = 0;
	for (auto i = 0; i < count; i += columns) {
		auto rowHeight = 0;
		for (auto j = 0; j != columns && i + j != count; ++j) {
			const auto cell = _cells[i + j];
			const auto left = j * cellWidth;
			cell->resizeToWidth((j + 1 == columns)
				? (newWidth - left)
				: cellWidth);
			cell->moveToLeft(left, top, newWidth);
			rowHeight = std::max(rowHeight, cell->height());
		}
		top += rowHeight;
	}
	return top;
}

void ShotBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		std::vector<not_null<HistoryItem*>> items,
		SkippedCounts skipped,
		Context context,
		int chatWidth) {
	const auto shot = box->lifetime().make_state<ShotRenderer>(
		controller,
		std::move(items),
		std::move(skipped),
		context,
		chatWidth);
	const auto show = controller->uiShow();
	const auto padding = st::boxRowPadding.left();

	box->setTitle(rpl::single(Lower(u"Shot"_q)));
	box->setWidth(std::clamp(
		std::max(shot->size().width() + 2 * padding, 2 * st::boxWidth),
		st::boxWideWidth,
		std::max(st::boxWideWidth, controller->content()->width() * 9 / 10)));
	box->addTopButton(st::boxTitleClose, [=] { box->closeBox(); });

	shot->removals() | rpl::on_next([=] {
		box->closeBox();
	}, box->lifetime());

	const auto body = box->addRow(
		object_ptr<Ui::RpWidget>(box),
		style::margins());
	const auto previewScroll = Ui::CreateChild<Ui::ScrollArea>(
		body,
		st::boxScroll);
	const auto preview = previewScroll->setOwnedWidget(
		object_ptr<Ui::RpWidget>(previewScroll)).data();
	const auto panelScroll = Ui::CreateChild<Ui::ScrollArea>(
		body,
		st::boxScroll);
	const auto panel = panelScroll->setOwnedWidget(
		object_ptr<Ui::VerticalLayout>(panelScroll)).data();

	const auto previewShown = body->lifetime().make_state<int>(0);
	const auto layout = [=] {
		const auto width = body->width();
		const auto top = *previewShown;
		previewScroll->setGeometry(0, 0, width, top);
		panelScroll->setGeometry(
			0,
			top + st::lineWidth,
			width,
			std::max(body->height() - top - st::lineWidth, 0));
	};
	body->sizeValue() | rpl::on_next([=](QSize size) {
		panel->resizeToWidth(size.width());
		layout();
	}, body->lifetime());
	body->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(body);
		p.fillRect(
			0,
			*previewShown,
			body->width(),
			st::lineWidth,
			st::shadowFg);
	}, body->lifetime());
	rpl::combine(
		preview->heightValue(),
		panel->heightValue(),
		box->getDelegate()->contentHeightMaxValue()
	) | rpl::on_next([=](int previewHeight, int panelHeight, int maxHeight) {
		const auto available = std::max(maxHeight - st::lineWidth, 0);
		const auto panelShown = std::min(
			panelHeight,
			std::max(available - previewHeight, available / 3));
		*previewShown = std::min(previewHeight, available - panelShown);
		body->resize(
			body->width(),
			*previewShown + st::lineWidth + panelShown);
		layout();
		body->update();
	}, body->lifetime());

	const auto scaleFor = [=](int width) {
		const auto size = shot->size();
		const auto available = width - 2 * padding;
		return (size.width() > available && available > 0)
			? (available / float64(size.width()))
			: 1.;
	};
	rpl::combine(
		previewScroll->widthValue(),
		shot->layoutVersionValue()
	) | rpl::on_next([=](int width, int) {
		const auto k = scaleFor(width);
		const auto height = int(std::ceil(shot->size().height() * k));
		preview->resize(width, height);
		preview->update();
	}, preview->lifetime());
	shot->repaints() | rpl::on_next([=] {
		preview->update();
	}, preview->lifetime());
	preview->paintRequest() | rpl::on_next([=](QRect clip) {
		const auto size = shot->size();
		if (size.isEmpty()) {
			return;
		}
		const auto k = scaleFor(preview->width());
		const auto left = (k < 1.)
			? ((preview->width() - size.width() * k) / 2.)
			: float64((preview->width() - size.width()) / 2);
		const auto mapped = QRectF(clip).translated(-left, 0.);
		const auto inner = QRectF(
			mapped.x() / k,
			mapped.y() / k,
			mapped.width() / k,
			mapped.height() / k
		).toAlignedRect().intersected(QRect(QPoint(), size));
		if (inner.isEmpty()) {
			return;
		}
		auto p = QPainter(preview);
		p.translate(left, 0.);
		if (k < 1.) {
			p.scale(k, k);
			p.setRenderHint(QPainter::SmoothPixmapTransform);
		}
		p.setClipRect(inner);
		const auto &options = shot->options();
		if (!options.background && options.transparent) {
			PaintChecker(p, inner);
		}
		shot->paint(p, inner, style::DevicePixelRatio());
	}, preview->lifetime());

	const auto note = panel->add(
		object_ptr<Ui::SlideWrap<Ui::FlatLabel>>(
			panel,
			object_ptr<Ui::FlatLabel>(
				panel,
				shot->layoutVersionValue() | rpl::map([=](int) {
					return Lower(Plural(
						u"Too tall for one picture: only the first %1 of "
						"%2 message fit."_q,
						u"Too tall for one picture: only the first %1 of "
						"%2 messages fit."_q,
						shot->totalCount())).arg(
							shot->shownCount()).arg(shot->totalCount());
				}),
				st::boxDividerLabel),
			st::boxRowPadding));
	note->toggleOn(shot->layoutVersionValue() | rpl::map([=](int) {
		return shot->shownCount() < shot->totalCount();
	}));
	note->finishAnimating();

	const auto change = [=](Fn<void(ShotOptions&)> apply) {
		auto options = shot->options();
		apply(options);
		shot->setOptions(options);
	};
	const auto addToggle = [&](
			not_null<ShotGrid*> grid,
			const QString &text,
			bool value) {
		const auto result = Ui::CreateChild<Ui::SettingsButton>(
			grid.get(),
			rpl::single(Lower(text)),
			st::settingsButtonNoIcon);
		result->toggleOn(rpl::single(value));
		grid->add(result);
		return result;
	};
	const auto addTitle = [&](const QString &text) {
		Ui::AddSkip(panel);
		Ui::AddSubsectionTitle(panel, rpl::single(Lower(text)));
	};
	const auto addGroup = [&](const QString &text) {
		addTitle(text);
		return not_null<ShotGrid*>(panel->add(object_ptr<ShotGrid>(panel)));
	};
	const auto addDivider = [&] {
		Ui::AddSkip(panel);
		Ui::AddDivider(panel);
	};

	const auto messagesGroup = addGroup(u"Messages"_q);
	if (shot->hasOutgoing()) {
		addToggle(
			messagesGroup,
			u"My messages as incoming"_q,
			shot->options().incoming
		)->toggledChanges() | rpl::on_next([=](bool value) {
			change([&](ShotOptions &options) { options.incoming = value; });
		}, panel->lifetime());
	}
	addToggle(
		messagesGroup,
		u"Date badges"_q,
		shot->options().dates
	)->toggledChanges() | rpl::on_next([=](bool value) {
		change([&](ShotOptions &options) { options.dates = value; });
	}, panel->lifetime());
	if (shot->hasSkipped()) {
		addToggle(
			messagesGroup,
			u"Skipped messages"_q,
			shot->options().skipped
		)->toggledChanges() | rpl::on_next([=](bool value) {
			change([&](ShotOptions &options) { options.skipped = value; });
		}, panel->lifetime());
	}
	addDivider();

	const auto showGroup = addGroup(u"Show"_q);
	const auto parts = {
		std::pair{ ShotPart::Names, u"Names and badges"_q },
		std::pair{ ShotPart::Userpics, u"Userpics"_q },
		std::pair{ ShotPart::Replies, u"Replies and quotes"_q },
		std::pair{ ShotPart::Forwards, u"Forwarded from"_q },
		std::pair{ ShotPart::Previews, u"Link previews"_q },
		std::pair{ ShotPart::Buttons, u"Inline buttons"_q },
		std::pair{ ShotPart::Reactions, u"Reactions"_q },
		std::pair{ ShotPart::Info, u"Time and read checks"_q },
	};
	for (const auto &[part, text] : parts) {
		const auto bit = uint16(part);
		addToggle(
			showGroup,
			text,
			!(shot->options().hidden & bit)
		)->toggledChanges() | rpl::on_next([=](bool value) {
			change([&](ShotOptions &options) {
				if (value) {
					options.hidden &= ~bit;
				} else {
					options.hidden |= bit;
				}
			});
		}, panel->lifetime());
	}
	addDivider();

	const auto backgroundGroup = addGroup(u"Background"_q);
	const auto background = addToggle(
		backgroundGroup,
		u"Show background"_q,
		shot->options().background);
	const auto transparentWrap = Ui::CreateChild<
		Ui::SlideWrap<Ui::SettingsButton>>(
			backgroundGroup.get(),
			object_ptr<Ui::SettingsButton>(
				backgroundGroup,
				rpl::single(Lower(u"Transparent"_q)),
				st::settingsButtonNoIcon));
	backgroundGroup->add(transparentWrap);
	const auto transparent = transparentWrap->entity();
	transparent->toggleOn(rpl::single(shot->options().transparent));
	transparentWrap->toggleOn(background->toggledValue(
	) | rpl::map([](bool shown) {
		return !shown;
	}));
	transparentWrap->finishAnimating();
	background->toggledChanges() | rpl::on_next([=](bool value) {
		change([&](ShotOptions &options) { options.background = value; });
	}, background->lifetime());
	transparent->toggledChanges() | rpl::on_next([=](bool value) {
		change([&](ShotOptions &options) { options.transparent = value; });
	}, transparent->lifetime());
	addDivider();

	addTitle(u"Export"_q);
	const auto scaleButton = Settings::AddButtonWithLabel(
		panel,
		rpl::single(Lower(u"Scale"_q)),
		shot->layoutVersionValue() | rpl::map([=](int) {
			const auto size = shot->exportSize();
			return u"%1x, %2 \u00D7 %3 px"_q
				.arg(shot->options().scale)
				.arg(size.width())
				.arg(size.height());
		}),
		st::settingsButtonNoIcon);
	const auto scaleMenu = scaleButton->lifetime().make_state<
		base::unique_qptr<Ui::PopupMenu>>();
	scaleButton->setClickedCallback([=] {
		*scaleMenu = base::make_unique_q<Ui::PopupMenu>(
			scaleButton,
			st::popupMenuWithIcons);
		for (auto scale = 1; scale <= kMaxScale; ++scale) {
			const auto chosen = (scale == shot->options().scale);
			(*scaleMenu)->addAction(QString::number(scale) + u"x"_q, [=] {
				change([&](ShotOptions &options) { options.scale = scale; });
			}, chosen ? &st::mediaPlayerMenuCheck : nullptr);
		}
		(*scaleMenu)->popup(QCursor::pos());
	});
	Ui::AddSkip(panel);

	box->addButton(rpl::single(Lower(u"Copy"_q)), [=] {
		CopyShot(shot, show);
	});
	box->addButton(rpl::single(Lower(u"Save"_q)), [=] {
		SaveShot(box, shot, show);
	});
	const auto first = shot->firstItem();
	const auto target = first ? SendThread(controller, first) : nullptr;
	if (target && CanSendShot(target)) {
		box->addLeftButton(rpl::single(Lower(u"Send"_q)), [=] {
			const auto item = shot->firstItem();
			if (!item) {
				return;
			}
			const auto thread = SendThread(controller, item);
			auto image = shot->render();
			if (image.isNull()) {
				return;
			}
			const auto &options = shot->options();
			const auto asFile = (!options.background && options.transparent)
				|| !FitsPhoto(image.size());
			SendShot(
				controller,
				thread,
				std::move(image),
				asFile,
				crl::guard(box, [=] { box->closeBox(); }));
		});
	}
}

void InsertShotAction(
		not_null<Ui::PopupMenu*> menu,
		Fn<void()> callback) {
	const auto text = Lower(u"Shot"_q);
	const auto icon = &st::menuIconPhoto;
	const auto select = tr::lng_context_select_msg(tr::now);
	const auto clear = tr::lng_context_clear_selection(tr::now);
	const auto &actions = menu->menu()->items();
	auto position = -1;
	for (auto i = int(actions.size()); i != 0;) {
		const auto label = actions[--i]->text();
		if (label == select || label == clear) {
			position = i + 1;
			break;
		}
	}
	if (position < 0) {
		menu->addAction(text, std::move(callback), icon);
		return;
	}
	const auto raw = menu->menu();
	menu->insertAction(position, base::make_unique_q<Ui::Menu::Action>(
		raw,
		menu->st().menu,
		text,
		std::move(callback),
		icon,
		icon));
}

void AddShot(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		std::vector<FullMsgId> ids,
		Context context,
		int chatWidth,
		Fn<void()> clearSelection,
		Fn<bool(not_null<HistoryItem*>)> displayed) {
	const auto session = &controller->session();
	const auto items = CollectItems(session, ids);
	if (items.empty() || ranges::any_of(items, Restricted)) {
		return;
	}
	InsertShotAction(menu, [=] {
		auto items = CollectItems(session, ids);
		auto skipped = CountSkipped(items, displayed);
		if (clearSelection) {
			clearSelection();
		}
		if (!items.empty()) {
			controller->show(Box(
				ShotBox,
				controller,
				std::move(items),
				std::move(skipped),
				context,
				chatWidth));
		}
	});
}

} // namespace

bool ShotHides(
		not_null<const HistoryView::Element*> view,
		ShotPart part) {
	return FlagsFor(view).hidden & uint16(part);
}

bool ShotHidesInlineButtons() {
	return HidingButtons();
}

bool ShotShowsIncoming(not_null<const HistoryView::Element*> view) {
	return FlagsFor(view).incoming;
}

void AddShotAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		std::vector<FullMsgId> selected,
		HistoryItem *item,
		int chatWidth,
		Fn<void()> clearSelection) {
	if (!ShotInMenu() || menu->empty()) {
		return;
	}
	if (selected.empty()) {
		clearSelection = nullptr;
		if (item) {
			selected.push_back(item->fullId());
		}
	}
	if (!selected.empty()) {
		AddShot(
			menu,
			controller,
			std::move(selected),
			Context::History,
			chatWidth,
			std::move(clearSelection),
			[](not_null<HistoryItem*> item) {
				const auto view = item->mainView();
				return view && !view->isHidden();
			});
	}
}

void AddShotAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<HistoryView::ListWidget*> list,
		const HistoryView::ContextMenuRequest &request) {
	if (!ShotInMenu() || menu->empty()) {
		return;
	}
	auto ids = std::vector<FullMsgId>();
	auto clearSelection = Fn<void()>();
	if (request.overSelection && !request.selectedItems.empty()) {
		ids = list->getSelectedIds();
		clearSelection = crl::guard(list, [=] { list->cancelSelection(); });
	} else if (request.item) {
		ids.push_back(request.item->fullId());
	}
	if (!ids.empty()) {
		AddShot(
			menu,
			list->controller(),
			std::move(ids),
			list->delegate()->listContext(),
			list->width(),
			std::move(clearSelection),
			[weak = QPointer<HistoryView::ListWidget>(list.get())](
					not_null<HistoryItem*> item) {
				const auto view = weak
					? weak->viewByPosition(item->position())
					: nullptr;
				return view && !view->isHidden();
			});
	}
}

} // namespace Tele

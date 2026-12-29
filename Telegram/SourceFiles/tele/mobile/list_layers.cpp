#include "tele/mobile/list_layers.h"

#include "base/timer.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/history_view_list_widget.h"
#include "history/view/history_view_reply.h"
#include "history/view/media/history_view_media.h"
#include "mainwidget.h"
#include "tele/mobile/mobile_mode.h"
#include "tele/mobile/page_motion.h"
#include "tele/tele_snow.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/chat_theme.h"
#include "ui/emoji_config.h"
#include "ui/power_saving.h"
#include "ui/ui_phone_mode.h"
#include "ui/widgets/elastic_scroll.h"
#include "ui/widgets/scroll_layer.h"
#include "window/section_widget.h"
#include "window/window_session_controller.h"

namespace Tele::Mobile {
namespace {

constexpr auto kListsOnLayers = true;

struct UnderKey {
	const void *theme = nullptr;
	QSize fill;
	QPoint shift;
	QRgb color = 0;
	qint64 was = 0;
	qint64 now = 0;
	qint64 prepared = 0;
	float64 shown = 0.;
	bool waiting = false;

	friend inline bool operator==(UnderKey, UnderKey) = default;
};

[[nodiscard]] UnderKey ComputeUnderKey(const ChatLayerArgs &args) {
	const auto theme = args.theme();
	const auto &background = theme->background();
	const auto insets = Ui::PhoneInsets();
	const auto content = args.controller->content();
	auto result = UnderKey{
		.theme = theme.get(),
		.fill = QSize(
			args.section->width() + insets.left() + insets.right(),
			content->height()),
		.shift = (args.scroll->pos()
			- QPoint(-insets.left(), content->backgroundFromY())),
	};
	if (background.colorForFill) {
		result.color = background.colorForFill->rgba();
		return result;
	}
	const auto &state = theme->backgroundState(result.fill);
	result.was = state.was.pixmap.cacheKey();
	result.now = state.now.pixmap.cacheKey();
	result.prepared = background.prepared.cacheKey();
	result.shown = state.shown;
	result.waiting = state.now.waitingForNegativePattern;
	return result;
}

[[nodiscard]] std::optional<Ui::ScrollLayerUnderKey> ShareUnder(
		const UnderKey &key) {
	if (!key.color && (key.shown < 1. || key.waiting || !key.now)) {
		return std::nullopt;
	}
	const auto pack = [](int a, int b) {
		return (uint64(uint32(a)) << 32) | uint32(b);
	};
	return Ui::ScrollLayerUnderKey{
		pack(key.fill.width(), key.fill.height()),
		pack(key.shift.x(), key.shift.y()),
		key.color,
		uint64(key.now),
		uint64(key.prepared),
	};
}

void RepaintAtMidnight(
		not_null<Ui::ScrollLayer*> layer,
		rpl::lifetime &lifetime) {
	const auto timer = lifetime.make_state<base::Timer>();
	const auto schedule = [=] {
		const auto now = QDateTime::currentDateTime();
		timer->callOnce(crl::time(1000)
			+ now.msecsTo(now.date().addDays(1).startOfDay()));
	};
	timer->setCallback([=] {
		layer->invalidate();
		schedule();
	});
	schedule();
}

} // namespace

void SetupChatLayer(ChatLayerArgs &&args) {
	if (!Enabled() || !kListsOnLayers) {
		return;
	}
	const auto list = args.list;
	const auto key = std::make_shared<UnderKey>();
	list->setScrollLayer(std::make_unique<Ui::ScrollLayer>(
		Ui::ScrollLayerArgs{
			.scroll = args.scroll,
			.content = list,
			.allowed = [=] {
				const auto theme = args.theme();
				return !theme->background().giftId
					&& !theme->bubblesBackgroundPattern()
					&& !SnowShown(args.section);
			},
			.covered = [=] { return MotionCovers(list); },
			.underChanged = [=] {
				const auto now = ComputeUnderKey(args);
				if (*key == now) {
					return false;
				}
				*key = now;
				return true;
			},
			.paintUnder = [=](QPainter &p, QRect clip) {
				const auto shift = args.scroll->pos();
				p.translate(-shift);
				Window::SectionWidget::PaintBackground(
					p,
					args.controller,
					args.theme(),
					args.section,
					clip.translated(shift));
			},
			.underShared = [=] { return ShareUnder(*key); },
			.floating = [=] { return list->floatingParts(); },
			.paintFloating = [=](QPainter &p, QRect clip) {
				list->paintFloating(p, clip);
			},
			.prepareAhead = [=](int y, bool down) {
				return list->prepareAhead(y, down);
			},
			.paintsAhead = true,
		}));
	rpl::merge(
		args.controller->chatStyle()->paletteChanged(),
		PowerSaving::Changes(),
		Ui::Emoji::Updated()
	) | rpl::on_next([=] {
		list->scrollLayer()->invalidate();
	}, list->lifetime());
}

base::weak_ptr<Ui::ScrollLayer> SetupRowsLayer(
		not_null<Ui::ElasticScroll*> scroll,
		not_null<Ui::RpWidget*> rows) {
	if (!Enabled() || !kListsOnLayers) {
		return nullptr;
	}
	const auto layer = rows->lifetime().make_state<Ui::ScrollLayer>(
		Ui::ScrollLayerArgs{
			.scroll = scroll,
			.content = rows,
			.covered = [=] { return MotionCovers(rows); },
			.paintsAhead = true,
		});
	rpl::merge(
		PowerSaving::Changes(),
		Ui::Emoji::Updated()
	) | rpl::on_next([=] {
		layer->invalidate();
	}, rows->lifetime());
	RepaintAtMidnight(layer, rows->lifetime());
	return base::make_weak(layer);
}

bool DrawnComplete(not_null<const HistoryView::Element*> view) {
	const auto item = view->data();
	const auto media = view->media();
	const auto reply = item->Get<HistoryMessageReply>();
	const auto views = item->Get<HistoryMessageViews>();
	return (!media || media->drawnComplete())
		&& (!reply
			|| (!reply->resolvedStory
				&& !reply->fields().externalMedia
				&& (!reply->resolvedMessage
					|| !reply->resolvedMessage->media())))
		&& !item->effectId()
		&& (!views || views->recentRepliers.empty())
		&& !view->reactionsLoading();
}

} // namespace Tele::Mobile

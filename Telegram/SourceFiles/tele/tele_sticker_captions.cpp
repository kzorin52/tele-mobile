#include "tele/tele_sticker_captions.h"

#include "api/api_common.h"
#include "boxes/premium_preview_box.h"
#include "boxes/send_gif_with_caption_box.h"
#include "chat_helpers/compose/compose_show.h"
#include "chat_helpers/message_field.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/ui_integration.h"
#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_premium_limits.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "data/stickers/data_stickers.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_item_preview.h"
#include "history/view/history_view_text_helper.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "menu/menu_send.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "tele/tele_spoilers.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/chat/chat_style.h"
#include "ui/chat/message_bubble.h"
#include "ui/emoji_config.h"
#include "ui/item_text_options.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/power_saving.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"

namespace Tele {
namespace {

constexpr auto kCompactThreshold = 256;

using Element = HistoryView::Element;

struct State {
	State();

	std::unordered_map<const Element*, base::weak_ptr<Element>> views;
	size_t compactAt = kCompactThreshold;
	rpl::lifetime lifetime;
};

void RefreshAll(State &state) {
	auto items = base::flat_set<not_null<HistoryItem*>>();
	for (const auto &[key, weak] : base::take(state.views)) {
		if (const auto view = weak.get()) {
			items.emplace(view->data());
		}
	}
	state.compactAt = kCompactThreshold;
	for (const auto &item : items) {
		item->history()->owner().requestItemViewRefresh(item);
	}
	InvalidateAllPreviews();
}

State &Get() {
	static State state;
	return state;
}

State::State() {
	StickerCaptionsShowChanges() | rpl::on_next([] {
		RefreshAll(Get());
	}, lifetime);
}

void Track(not_null<Element*> view) {
	auto &state = Get();
	auto &weak = state.views[view.get()];
	if (weak.get() == view.get()) {
		return;
	}
	weak = base::make_weak(view.get());
	if (state.views.size() < state.compactAt) {
		return;
	}
	for (auto i = begin(state.views); i != end(state.views);) {
		if (i->second.get()) {
			++i;
		} else {
			i = state.views.erase(i);
		}
	}
	state.compactAt = std::max(
		size_t(kCompactThreshold),
		state.views.size() * 2);
}

[[nodiscard]] bool IsCaptionedSticker(not_null<const HistoryItem*> item) {
	if (item->isService() || item->emptyText()) {
		return false;
	}
	const auto media = item->media();
	const auto document = media ? media->document() : nullptr;
	return document && document->sticker();
}

[[nodiscard]] bool IsEmojiQuery(const QString &text) {
	auto length = 0;
	return Ui::Emoji::Find(text, &length) && (text.size() <= length);
}

[[nodiscard]] QString StickerLabel(not_null<const DocumentData*> document) {
	auto emoji = document->sticker()->alt;
	if (const auto found = Ui::Emoji::Find(emoji)) {
		emoji = found->text();
	}
	return emoji.isEmpty()
		? tr::lng_in_dlg_sticker(tr::now)
		: tr::lng_in_dlg_sticker_emoji(tr::now, lt_emoji, emoji);
}

} // namespace

StickerCaption::StickerCaption(not_null<HistoryView::Element*> view)
: _view(view) {
}

void StickerCaption::invalidate() {
	_dirty = true;
}

void StickerCaption::refresh() {
	if (!_dirty) {
		return;
	}
	_dirty = false;
	const auto item = _view->data();
	const auto view = _view;
	_text = Ui::Text::String(st::msgMinWidth);
	_text.setMarkedText(
		st::messageTextStyle,
		item->translatedTextWithLocalEntities(),
		Ui::ItemTextOptions(item),
		Core::TextContext({
			.session = &item->history()->session(),
			.repaint = [=] { view->customEmojiRepaint(); },
		}));
	HistoryView::InitElementTextPart(_view, _text);
	RevealElementSpoilers(_view, _text);
}

int StickerCaption::optimalWidth() const {
	const auto &padding = st::msgPadding;
	return std::min(
		padding.left() + _text.maxWidth() + padding.right(),
		int(st::msgMaxWidth));
}

int StickerCaption::heightFor(int width) const {
	const auto &padding = st::msgPadding;
	const auto inner = std::max(width - padding.left() - padding.right(), 1);
	return st::mediaInBubbleSkip
		+ padding.top()
		+ _text.countHeight(inner)
		+ padding.bottom();
}

QSize StickerCaption::resize(QSize body) {
	const auto &padding = st::msgPadding;
	_outer = body.width();
	_top = body.height();
	const auto available = std::max(
		std::min(optimalWidth(), _outer) - padding.left() - padding.right(),
		1);
	auto real = 0;
	for (const auto width : _text.countLineWidths(available)) {
		accumulate_max(real, width);
	}
	_textWidth = std::clamp(real, 1, available);
	_blockHeight = heightFor(available + padding.left() + padding.right());
	return { body.width(), body.height() + _blockHeight };
}

int StickerCaption::bodyHeight(int full) const {
	return full - _blockHeight;
}

bool StickerCaption::covers(QPoint point) const {
	return (point.y() >= _top);
}

QRect StickerCaption::bubble() const {
	const auto &padding = st::msgPadding;
	const auto width = padding.left() + _textWidth + padding.right();
	auto left = _view->hasRightLayout() ? (_outer - width) : 0;
	if (rtl()) {
		left = _outer - left - width;
	}
	return QRect(
		left,
		_top + st::mediaInBubbleSkip,
		width,
		_blockHeight - st::mediaInBubbleSkip);
}

QPoint StickerCaption::textPosition() const {
	return bubble().topLeft()
		+ QPoint(st::msgPadding.left(), st::msgPadding.top());
}

void StickerCaption::draw(
		QPainter &p,
		const Ui::ChatPaintContext &context) const {
	using Corner = Ui::BubbleCornerRounding;
	const auto right = _view->hasRightLayout();
	const auto tail = _view->isBubbleAttachedToNext()
		? Corner::Small
		: HideBubbleTails()
		? Corner::Large
		: Corner::Tail;
	Ui::PaintBubble(p, Ui::SimpleBubble{
		.st = context.st,
		.geometry = bubble(),
		.pattern = context.bubblesPattern,
		.patternViewport = context.viewport,
		.outerWidth = _outer,
		.selected = context.selected(),
		.outbg = context.outbg,
		.rounding = {
			.topLeft = Corner::Large,
			.topRight = Corner::Large,
			.bottomLeft = right ? Corner::Large : tail,
			.bottomRight = right ? tail : Corner::Large,
		},
	});
	const auto stm = context.messageStyle();
	p.setPen(stm->historyTextFg);
	_view->prepareCustomEmojiPaint(_text);
	auto highlightRequest = context.computeHighlightCache();
	_text.draw(p, {
		.position = textPosition(),
		.availableWidth = _textWidth,
		.palette = &stm->textPalette,
		.pre = stm->preCache.get(),
		.blockquote = context.quoteCache(
			_view->contentColorCollectible(),
			_view->contentColorIndex()),
		.colors = context.st->highlightColors(),
		.spoiler = Ui::Text::DefaultSpoilerCache(),
		.now = context.now,
		.pausedEmoji = context.paused || On(PowerSaving::kEmojiChat),
		.pausedSpoiler = context.paused || On(PowerSaving::kChatSpoiler),
		.selection = context.selection,
		.highlight = highlightRequest ? &*highlightRequest : nullptr,
		.useFullWidth = true,
		.repaintEmoji = _text.hasCustomEmoji()
			? _view->delegate()->elementEmojiRepaint(_view, p)
			: nullptr,
	});
}

HistoryView::PointState StickerCaption::pointState(QPoint point) const {
	return bubble().contains(point)
		? HistoryView::PointState::Inside
		: HistoryView::PointState::Outside;
}

HistoryView::TextState StickerCaption::textState(
		QPoint point,
		const HistoryView::StateRequest &request) const {
	return HistoryView::TextState(_view, _text.getState(
		point - textPosition(),
		_textWidth,
		request.forText()));
}

TextForMimeData StickerCaption::selectedText(TextSelection selection) const {
	return _text.toTextForMimeData(selection);
}

HistoryView::SelectedQuote StickerCaption::selectedQuote(
		TextSelection selection) const {
	return HistoryView::Element::FindSelectedQuote(
		_text,
		selection,
		_view->data());
}

TextSelection StickerCaption::selectionFromQuote(
		const HistoryView::SelectedQuote &quote) const {
	return HistoryView::Element::FindSelectionFromQuote(_text, quote);
}

TextSelection StickerCaption::adjustSelection(
		TextSelection selection,
		TextSelectType type) const {
	return _text.adjustSelection(selection, type);
}

uint16 StickerCaption::length() const {
	return _text.length();
}

void RefreshStickerCaption(
		std::unique_ptr<StickerCaption> &caption,
		not_null<HistoryView::Element*> view,
		bool beside,
		int &maxWidth,
		int &minHeight) {
	if (!IsCaptionedSticker(view->data())) {
		caption = nullptr;
		return;
	}
	Track(view);
	if (!StickerCaptionsShow()) {
		caption = nullptr;
		return;
	}
	if (!caption) {
		caption = std::make_unique<StickerCaption>(view);
	}
	caption->refresh();
	if (!beside) {
		accumulate_max(maxWidth, caption->optimalWidth());
	}
	minHeight += caption->heightFor(
		std::min(maxWidth, caption->optimalWidth()));
}

QSize ResizeStickerCaption(StickerCaption *caption, QSize body) {
	return caption ? caption->resize(body) : body;
}

TextWithEntities StickerCaptionText(not_null<const HistoryItem*> item) {
	return StickerCaptionsShow() ? item->originalText() : TextWithEntities();
}

HistoryView::ItemPreview StickerPreview(
		not_null<const Data::Media*> media,
		const HistoryView::ToPreviewOptions &options) {
	Get();
	const auto document = media->document();
	if (!StickerCaptionsShow()
		|| !document
		|| !document->sticker()
		|| !(options.hideCaption || options.ignoreMessageText)) {
		return media->Data::Media::toPreview(options);
	}
	return { .text = Ui::Text::Colorized(StickerLabel(document)) };
}

bool StickerCaptionEditable(not_null<const DocumentData*> document) {
	return StickerCaptionsSend() && document->sticker();
}

bool StickerCaptionTooLong(
		not_null<Ui::InputField*> field,
		const std::shared_ptr<ChatHelpers::Show> &show) {
	const auto remove = Ui::ComputeFieldCharacterCount(field)
		- Data::PremiumLimits(&show->session()).captionLengthCurrent();
	if (remove <= 0) {
		return false;
	}
	ShowTeleToast(
		show,
		tr::lng_edit_limit_reached(tr::now, lt_count, remove));
	return true;
}

StickerCaptionTake TakeStickerCaption(
		Api::MessageToSend &message,
		not_null<DocumentData*> document,
		Ui::InputField *field,
		bool editing,
		const std::shared_ptr<ChatHelpers::Show> &show) {
	const auto sticker = document->sticker();
	if (!StickerCaptionsSend()
		|| !sticker
		|| (sticker->setType == Data::StickersType::Emoji)
		|| !field
		|| field->isHidden()
		|| editing
		|| !message.textWithTags.text.isEmpty()
		|| IsEmojiQuery(field->getTextWithTags().text)) {
		return StickerCaptionTake::None;
	}
	auto text = field->getTextWithAppliedMarkdown();
	if (text.text.trimmed().isEmpty()) {
		return StickerCaptionTake::None;
	} else if (StickerCaptionTooLong(field, show)) {
		return StickerCaptionTake::TooLong;
	}
	message.textWithTags = std::move(text);
	return StickerCaptionTake::Taken;
}

void AddStickerCaptionAction(
		not_null<Ui::PopupMenu*> menu,
		const SendMenu::Details &details,
		const style::ComposeIcons &icons,
		Fn<void()> callback) {
	if (!StickerCaptionsSend()
		|| (details.type == SendMenu::Type::Disabled)) {
		return;
	}
	menu->addAction(
		Lower(u"Send with caption\u2026"_q),
		std::move(callback),
		&icons.menuGifCaption);
}

void SendStickerWithCaptionBox(
		not_null<Ui::GenericBox*> box,
		not_null<DocumentData*> document,
		not_null<PeerData*> peer,
		const SendMenu::Details &details,
		TextWithTags initialText,
		Fn<void(Api::SendOptions, TextWithTags, Ui::PreparedList&&)> done,
		Fn<void(TextWithTags)> cancelled) {
	const auto window = Core::App().findWindow(box);
	const auto controller = window ? window->sessionController() : nullptr;
	if (!controller) {
		return;
	}
	const auto show = controller->uiShow();
	box->setTitle(rpl::single(Lower(u"Send with caption"_q)));
	box->setWidth(st::boxWidth);

	const auto input = box->addRow(
		object_ptr<Ui::InputField>(
			box,
			st::defaultComposeFiles.caption,
			Ui::InputField::Mode::MultiLine,
			tr::lng_photo_caption()),
		st::boxRowPadding);
	Ui::SetupCaptionFieldInBox(
		box,
		controller,
		input,
		controller->session().user(),
		[](not_null<DocumentData*>) { return false; },
		PremiumFeature::AnimatedEmoji);
	box->setFocusCallback([=] {
		input->setFocus();
	});
	input->setTextWithTags(std::move(initialText));
	input->setSubmitSettings(Core::App().settings().sendSubmitWay());
	InitMessageField(
		controller,
		input,
		[](not_null<DocumentData*>) { return true; });

	const auto confirmed = box->lifetime().make_state<bool>(false);
	const auto send = [=](Api::SendOptions options) {
		if (StickerCaptionTooLong(input, show)) {
			return;
		}
		*confirmed = true;
		done(
			std::move(options),
			input->getTextWithAppliedMarkdown(),
			Ui::PreparedList());
	};
	if (cancelled) {
		box->boxClosing() | rpl::on_next([=] {
			if (!*confirmed) {
				cancelled(input->getTextWithTags());
			}
		}, box->lifetime());
	}
	const auto confirm = box->addButton(
		tr::lng_send_button(),
		[=] { send({}); });
	SendMenu::SetupMenuAndShortcuts(
		confirm,
		show,
		[details] { return details; },
		SendMenu::DefaultCallback(show, send));
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
	input->submits() | rpl::on_next([=] {
		send({});
	}, input->lifetime());
}

} // namespace Tele

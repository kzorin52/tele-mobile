/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/timer.h"
#include "base/weak_ptr.h"
#include "history/view/media/history_view_media.h"
#include "ui/text/text.h"

class QPainter;

struct HistoryMessageVia;
struct HistoryMessageReply;
struct HistoryMessageForwarded;

namespace Tele {
class StickerCaption;
} // namespace Tele

namespace HistoryView {

class Reply;
struct TopicButton;

class UnwrappedMedia final : public Media {
public:
	class Content {
	public:
		[[nodiscard]] virtual QSize countOptimalSize() = 0;
		[[nodiscard]] virtual QSize countCurrentSize(int newWidth);

		virtual void draw(
			QPainter &p,
			const PaintContext &context,
			const QRect &r) = 0;

		virtual void paintedAt(QRect rect) {
		}
		[[nodiscard]] virtual ClickHandlerPtr link() {
			return nullptr;
		}
		[[nodiscard]] virtual ClickHandlerPtr linkAt(QPoint point, int width) {
			return link();
		}

		[[nodiscard]] virtual DocumentData *document() {
			return nullptr;
		}
		virtual void stickerClearLoopPlayed() {
		}
		virtual std::unique_ptr<StickerPlayer> stickerTakePlayer(
			not_null<DocumentData*> data,
			const Lottie::ColorReplacements *replacements);

		[[nodiscard]] virtual bool drawnComplete() const {
			return false;
		}
		virtual bool hasHeavyPart() const {
			return false;
		}
		virtual void unloadHeavyPart() {
		}
		virtual void refreshLink() {
		}
		[[nodiscard]] virtual bool alwaysShowOutTimestamp() {
			return false;
		}
		virtual bool hasTextForCopy() const {
			return false;
		}
		virtual bool updateItemData() {
			return false;
		}
		virtual ~Content() = default;

	};

	UnwrappedMedia(
		not_null<Element*> parent,
		std::unique_ptr<Content> content);
	~UnwrappedMedia();

	void draw(QPainter &p, const PaintContext &context) const override;
	PointState pointState(QPoint point) const override;
	TextState textState(QPoint point, StateRequest request) const override;

	bool hasTextForCopy() const override;
	TextForMimeData selectedText(TextSelection selection) const override;
	SelectedQuote selectedQuote(TextSelection selection) const override;
	TextSelection selectionFromQuote(
		const SelectedQuote &quote) const override;
	TextSelection adjustSelection(
		TextSelection selection,
		TextSelectType type) const override;
	uint16 fullSelectionLength() const override;
	void parentTextUpdated() override;

	bool toggleSelectionByHandlerClick(const ClickHandlerPtr &p) const override {
		return true;
	}
	bool dragItemByHandler(const ClickHandlerPtr &p) const override;
	[[nodiscard]] bool ownsLink(const ClickHandlerPtr &p) const {
		return p && (_content->link() == p);
	}

	DocumentData *getDocument() const override {
		return _content->document();
	}

	bool needsBubble() const override {
		return false;
	}
	bool unwrapped() const override {
		return true;
	}
	bool drawsOwnEphemeralBadge() const override {
		return true;
	}
	bool customInfoLayout() const override {
		return true;
	}
	QRect contentRectForReactions() const override;
	std::optional<int> reactionButtonCenterOverride() const override;
	QPoint resolveCustomInfoRightBottom() const override;

	bool updateItemData() override {
		return _content->updateItemData();
	}

	void stickerClearLoopPlayed() override {
		_content->stickerClearLoopPlayed();
	}
	std::unique_ptr<StickerPlayer> stickerTakePlayer(
		not_null<DocumentData*> data,
		const Lottie::ColorReplacements *replacements) override;

	bool drawnComplete() const override {
		return _content->drawnComplete();
	}
	bool hasHeavyPart() const override {
		return _content->hasHeavyPart();
	}
	void unloadHeavyPart() override {
		_content->unloadHeavyPart();
	}

private:
	struct SurroundingInfo {
		QSize topicSize;
		QSize ephemeralSize;
		int height = 0;
		int panelHeight = 0;
		int forwardedHeight = 0;
		bool forwardedBreakEverywhere = false;

		explicit operator bool() const {
			return (height > 0);
		}
	};
	void refreshEphemeralText();
	[[nodiscard]] SurroundingInfo surroundingInfo(
		const TopicButton *topic,
		const Reply *reply,
		const HistoryMessageVia *via,
		const HistoryMessageForwarded *forwarded,
		int outerw) const;
	void drawSurrounding(
		QPainter &p,
		const QRect &inner,
		const PaintContext &context,
		const TopicButton *topic,
		const Reply *reply,
		const HistoryMessageVia *via,
		const HistoryMessageForwarded *forwarded) const;

	QSize countOptimalSize() override;
	QSize countCurrentSize(int newWidth) override;

	bool needInfoDisplay() const;
	int bottomInfoWidth() const;
	int bottomInfoHeight() const;
	int additionalWidth(
		const TopicButton *topic,
		const Reply *reply,
		const HistoryMessageVia *via,
		const HistoryMessageForwarded *forwarded) const;

	int calculateFullRight(const QRect &inner) const;
	QPoint calculateFastActionPosition(
		QRect inner,
		bool rightAligned,
		int replyLeft,
		int replyRight,
		int replyHeight,
		int fullBottom,
		int fullRight,
		QSize size) const;

	const HistoryMessageForwarded *getDisplayedForwardedInfo() const;
	[[nodiscard]] int height() const;

	std::unique_ptr<Content> _content;
	std::unique_ptr<Tele::StickerCaption> _teleCaption;
	Ui::Text::String _ephemeralText = { 1 };
	QSize _contentSize;
	int _topAdded = 0;
	bool _additionalOnTop = false;

};

} // namespace HistoryView

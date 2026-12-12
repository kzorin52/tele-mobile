#include "tele/tele_bubble_badges.h"

#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/stickers/data_custom_emoji.h"
#include "main/main_session.h"
#include "tele/tele_invisible.h"
#include "tele/tele_options.h"
#include "tele/tele_shot_sharp.h"
#include "ui/painter.h"
#include "ui/text/text.h"
#include "ui/text/text_custom_emoji.h"
#include "ui/text/text_options.h"
#include "ui/text/text_utilities.h"
#include "ui/unread_badge.h"
#include "styles/style_chat.h"
#include "styles/style_info.h"

namespace Tele {
namespace {

constexpr auto kVerifiedBit = uint64(1);

[[nodiscard]] QString CheckData() {
	return u"tele-badge-check"_q;
}

[[nodiscard]] DocumentId VerifyIcon(not_null<PeerData*> peer) {
	const auto details = peer->botVerifyDetails();
	return details ? details->iconId : DocumentId();
}

[[nodiscard]] QImage CheckFrame(const QColor &color, int ratio) {
	static auto frames = base::flat_map<std::pair<QRgb, int>, QImage>();
	if (frames.size() > 32) {
		frames.clear();
	}
	auto &frame = frames[{ color.rgba(), ratio }];
	if (frame.isNull()) {
		const auto scale = style::Scale() * ratio;
		frame = st::infoVerifiedStar.instance(color, scale, true);
		auto q = QPainter(&frame);
		q.setCompositionMode(QPainter::CompositionMode_DestinationOut);
		q.drawImage(
			0,
			0,
			st::infoVerifiedCheck.instance(QColor(0, 0, 0), scale, true));
	}
	return frame;
}

class CheckObject final : public Ui::Text::CustomEmoji {
public:
	explicit CheckObject(style::font font);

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
	const style::font _font;
	const int _size = 0;

};

CheckObject::CheckObject(style::font font)
: _font(font)
, _size(std::min(font->height, st::infoVerifiedStar.height())) {
}

int CheckObject::width() {
	return _size;
}

QString CheckObject::entityData() {
	return CheckData();
}

std::optional<Ui::Text::CustomEmojiVerticalMetrics> CheckObject::vertical(
		const style::TextStyle &st) {
	return Ui::Text::CustomEmojiVerticalMetrics{
		.ascent = _font->ascent,
		.descent = _font->descent,
	};
}

Ui::Text::CustomEmojiSemantics CheckObject::semantics() {
	return {
		.isEmoji = false,
		.isRealCustomEmoji = false,
		.exportEntity = false,
		.unloadPersistentAnimation = false,
		.allowCustomEmojiClick = false,
	};
}

void CheckObject::paint(QPainter &p, const Context &context) {
	const auto sharp = ShotSharpRatio();
	const auto ratio = sharp ? sharp : style::DevicePixelRatio();
	const auto frame = CheckFrame(context.textColor, ratio);
	const auto top = context.position.y() + (_font->height - _size) / 2.;
	auto hq = PainterHighQualityEnabler(p);
	p.drawImage(
		QRectF(context.position.x(), top, _size, _size),
		frame);
}

void CheckObject::unload() {
}

bool CheckObject::ready() {
	return true;
}

bool CheckObject::readyInDefaultState() {
	return true;
}

} // namespace

uint64 BubbleBadgesKey(not_null<PeerData*> peer) {
	if (!BubbleBadges()) {
		return 0;
	}
	return (uint64(VerifyIcon(peer)) << 1)
		| (peer->isVerified() ? kVerifiedBit : 0);
}

int BubbleCheckWidth(uint64 badges) {
	return (badges & kVerifiedBit)
		? (st::msgNameFont->spacew + st::infoVerifiedStar.width())
		: 0;
}

void PaintBubbleCheck(QPainter &p, int left, int top, const QColor &color) {
	static auto frames = base::flat_map<QRgb, QImage>();
	const auto &star = st::infoVerifiedStar;
	if (const auto ratio = ShotSharpRatio()) {
		const auto scale = style::Scale() * ratio;
		auto frame = star.instance(color, scale, true);
		{
			auto q = QPainter(&frame);
			q.setCompositionMode(QPainter::CompositionMode_DestinationOut);
			q.drawImage(
				0,
				0,
				st::infoVerifiedCheck.instance(QColor(0, 0, 0), scale, true));
		}
		const auto size = QSizeF(frame.size()) / ratio;
		auto hq = PainterHighQualityEnabler(p);
		p.drawImage(
			QRectF(
				QPointF(
					left + st::msgNameFont->spacew,
					top + (st::msgNameFont->height - size.height()) / 2.),
				size),
			frame);
		return;
	}
	if (frames.size() > 32) {
		frames.clear();
	}
	auto &frame = frames[color.rgba()];
	if (frame.isNull()) {
		const auto ratio = style::DevicePixelRatio();
		frame = QImage(
			star.size() * ratio,
			QImage::Format_ARGB32_Premultiplied);
		frame.setDevicePixelRatio(ratio);
		frame.fill(Qt::transparent);
		auto q = QPainter(&frame);
		star.paint(q, 0, 0, star.width(), color);
		q.setCompositionMode(QPainter::CompositionMode_DestinationOut);
		st::infoVerifiedCheck.paint(q, 0, 0, star.width(), QColor(0, 0, 0));
	}
	p.drawImage(
		left + st::msgNameFont->spacew,
		top + (st::msgNameFont->height - star.height()) / 2,
		frame);
}

void SetBubbleName(
		Ui::Text::String &name,
		not_null<PeerData*> peer,
		uint64 badges,
		Fn<void()> repaint) {
	if (!badges) {
		SetNameText(
			name,
			st::msgNameStyle,
			peer->name(),
			Ui::NameTextOptions());
		return;
	}
	auto text = InvisibleNameMarked(peer->name());
	if (const auto icon = VerifyIcon(peer)) {
		text = Data::SingleCustomEmoji(icon).append(' ').append(
			std::move(text));
	}
	const auto session = &peer->session();
	name.setMarkedText(st::msgNameStyle, text, Ui::NameTextOptions(), {
		.repaint = std::move(repaint),
		.customEmojiFactory = [=](
				QStringView data,
				const Ui::Text::MarkedContext &context)
		-> std::unique_ptr<Ui::Text::CustomEmoji> {
			if (auto object = MakeNameObject(data, st::msgNameStyle)) {
				return object;
			}
			return session->data().customEmojiManager().create(
				data,
				context.repaint);
		},
	});
}

TextWithEntities BadgedHeaderName(PeerData *peer, TextWithEntities name) {
	if (!peer || !BubbleBadges()) {
		return name;
	}
	auto result = TextWithEntities();
	if (const auto icon = VerifyIcon(peer)) {
		result.append(Data::SingleCustomEmoji(icon)).append(' ');
	}
	result.append(std::move(name));
	if (peer->isVerified()) {
		result.append(' ').append(Ui::Text::SingleCustomEmoji(CheckData()));
	}
	return result;
}

Ui::Text::MarkedContext WithBadgeObjects(
		Ui::Text::MarkedContext context,
		const style::TextStyle &st) {
	if (!BubbleBadges()) {
		return context;
	}
	const auto font = st.font;
	auto original = std::move(context.customEmojiFactory);
	context.customEmojiFactory = [=](
			QStringView data,
			const Ui::Text::MarkedContext &context)
	-> std::unique_ptr<Ui::Text::CustomEmoji> {
		if (data == CheckData()) {
			return std::make_unique<CheckObject>(font);
		}
		return original ? original(data, context) : nullptr;
	};
	return context;
}

} // namespace Tele

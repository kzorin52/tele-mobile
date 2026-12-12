#pragma once

#include "base/weak_ptr.h"
#include "info/peer_gifts/info_peer_gifts_common.h"
#include "tele/tele_gift_studio_data.h"

#include <QtCore/QJsonObject>

namespace Data {
class DocumentMedia;
} // namespace Data

namespace Lottie {
class Instance;
} // namespace Lottie

namespace Main {
class Session;
} // namespace Main

namespace Tele::GiftGrid {

inline constexpr auto kColumns = 3;

enum class CellKind : uchar {
	Empty,
	Unique,
	Regular,
};

enum class Ribbon : uchar {
	Auto,
	None,
	Limited,
	SoldOut,
	Custom,
};

struct Cell {
	CellKind kind = CellKind::Empty;
	QString collection;
	QString model;
	QString backdrop;
	QString symbol;
	int number = 1;
	uint64 giftId = 0;
	bool price = true;
	Ribbon ribbon = Ribbon::Auto;
	QString ribbonText;
	QColor ribbonColor;
	bool pinned = false;
	bool hidden = false;
	bool excluded = false;

	friend inline bool operator==(const Cell &, const Cell &) = default;
};

struct Resolved {
	GiftStudio::Colors colors;
	QByteArray modelJson;
	QByteArray symbolJson;
	std::optional<Data::StarGift> gift;
	bool failed = false;
};

struct RibbonLook {
	QString text;
	QColor bg1;
	QColor bg2;
	QColor fg;

	friend inline bool operator==(
		const RibbonLook &,
		const RibbonLook &) = default;
};

[[nodiscard]] QJsonObject SerializeCell(const Cell &cell);
[[nodiscard]] Cell ParseCell(const QJsonObject &object);
[[nodiscard]] int ParseNumber(const QString &text);
[[nodiscard]] bool CanPin(const Cell &cell);
[[nodiscard]] bool SameSource(const Cell &a, const Cell &b);
[[nodiscard]] Ribbon AutoRibbon(const Data::StarGift &gift);
[[nodiscard]] Cell CellFromUnique(const Data::UniqueGift &unique);

[[nodiscard]] RibbonLook ComputeRibbon(
	const Cell &cell,
	const Resolved &resolved);
[[nodiscard]] Info::PeerGifts::GiftDescriptor Descriptor(
	const Cell &cell,
	const Resolved &resolved);
[[nodiscard]] QString FormatStars(int64 stars);

class Library final : public base::has_weak_ptr {
public:
	explicit Library(not_null<Main::Session*> session);
	~Library();

	[[nodiscard]] not_null<Main::Session*> session() const;
	[[nodiscard]] not_null<Info::PeerGifts::Delegate*> delegate();
	[[nodiscard]] QSize single();
	[[nodiscard]] QMargins extend() const;

	void collections(
		Fn<void(const std::vector<QString>&)> done,
		Fn<void()> fail);
	void parts(
		const QString &collection,
		Fn<void(const GiftStudio::Parts&)> done,
		Fn<void()> fail);
	void catalog(Fn<void(const std::vector<Data::StarGift>&)> done);
	[[nodiscard]] std::optional<Data::StarGift> findGift(uint64 id) const;

	void resolve(const Cell &cell, Fn<void(Resolved)> done);
	void stickerBytes(
		not_null<DocumentData*> document,
		Fn<void(QByteArray)> done);

private:
	[[nodiscard]] not_null<DocumentData*> localSticker(
		const QString &key,
		const QByteArray &json);
	void resolveUnique(const Cell &cell, Fn<void(Resolved)> done);
	void resolveUniqueParts(const Cell &cell, Fn<void(Resolved)> done);
	void resolveRegular(const Cell &cell, Fn<void(Resolved)> done);

	const not_null<Main::Session*> _session;
	Info::PeerGifts::Delegate _delegate;
	std::vector<QString> _collections;
	base::flat_map<QString, GiftStudio::Parts> _parts;
	std::vector<Data::StarGift> _catalog;
	bool _catalogLoaded = false;
	base::flat_map<QString, std::shared_ptr<Data::DocumentMedia>> _media;
	std::vector<std::shared_ptr<Data::DocumentMedia>> _loading;
	rpl::lifetime _lifetime;

};

class CellDelegate final : public Info::PeerGifts::GiftButtonDelegate {
public:
	explicit CellDelegate(not_null<Library*> library);

	void setCell(const Cell &cell, const Resolved &resolved);

	TextWithEntities star() override;
	TextWithEntities monostar() override;
	TextWithEntities monoton() override;
	TextWithEntities ministar() override;
	Ui::Text::MarkedContext textContext() override;
	QSize buttonSize() override;
	QMargins buttonExtend() const override;
	auto buttonPatternEmoji(
		not_null<Data::UniqueGift*> unique,
		Fn<void()> repaint)
	-> std::unique_ptr<Ui::Text::CustomEmoji> override;
	QImage background() override;
	rpl::producer<not_null<DocumentData*>> sticker(
		const Info::PeerGifts::GiftDescriptor &descriptor) override;
	not_null<StickerPremiumMark*> hiddenMark() override;
	QImage cachedBadge(const Info::PeerGifts::GiftBadge &badge) override;
	bool amPremium() override;
	void invalidateCache() override;
	QImage &craftUnavailableFrameCache(
		not_null<Info::PeerGifts::GiftButton*> button,
		TimeId until) override;

private:
	const not_null<Library*> _library;
	Cell _cell;
	Resolved _resolved;
	RibbonLook _look;
	QImage _badge;
	bool _badgeValid = false;

};

[[nodiscard]] std::unique_ptr<Lottie::Instance> MakeLottie(
	const QByteArray &bytes);
[[nodiscard]] std::unique_ptr<Ui::Text::CustomEmoji> MakeSymbolEmoji(
	const QByteArray &json);
[[nodiscard]] QImage RenderLottieFrame(
	const QByteArray &json,
	QSize size,
	int frame);

} // namespace Tele::GiftGrid

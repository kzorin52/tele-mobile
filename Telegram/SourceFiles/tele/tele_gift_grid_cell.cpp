#include "tele/tele_gift_grid_cell.h"

#include "base/call_delayed.h"
#include "base/random.h"
#include "base/unixtime.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_session.h"
#include "data/data_star_gift.h"
#include "lang/lang_keys.h"
#include "lang/lang_tag.h"
#include "lottie/details/lottie_instance.h"
#include "lottie/lottie_common.h"
#include "main/main_session.h"
#include "tele/tele_gift_fake_upgrade.h"
#include "ui/emoji_config.h"
#include "ui/image/image_prepare.h"
#include "ui/text/text_custom_emoji.h"

#include <QtCore/QFile>

namespace Tele::GiftGrid {
namespace {

constexpr auto kMaxName = 128;
constexpr auto kMaxRibbon = 32;
constexpr auto kMaxNumber = 999'999'999;
constexpr auto kLoadTimeout = crl::time(15000);
constexpr auto kStickerSide = 512;
constexpr auto kReportedSize = int64(64 * 1024);

[[nodiscard]] QString RibbonName(Ribbon ribbon) {
	switch (ribbon) {
	case Ribbon::Auto: return u"auto"_q;
	case Ribbon::None: return u"none"_q;
	case Ribbon::Limited: return u"limited"_q;
	case Ribbon::SoldOut: return u"sold_out"_q;
	case Ribbon::Custom: return u"custom"_q;
	}
	return u"auto"_q;
}

[[nodiscard]] Ribbon ParseRibbon(const QString &name) {
	return (name == u"none"_q)
		? Ribbon::None
		: (name == u"limited"_q)
		? Ribbon::Limited
		: (name == u"sold_out"_q)
		? Ribbon::SoldOut
		: (name == u"custom"_q)
		? Ribbon::Custom
		: Ribbon::Auto;
}

template <typename List>
[[nodiscard]] auto FindByName(const List &list, const QString &name)
-> const typename List::value_type * {
	for (const auto &item : list) {
		if (item.name == name) {
			return &item;
		}
	}
	for (const auto &item : list) {
		if (!item.name.compare(name, Qt::CaseInsensitive)) {
			return &item;
		}
	}
	return nullptr;
}

class SymbolEmoji final : public Ui::Text::CustomEmoji {
public:
	explicit SymbolEmoji(const QByteArray &json);

	int width() override;
	QString entityData() override;
	void paint(QPainter &p, const Context &context) override;
	void unload() override;
	bool ready() override;
	bool readyInDefaultState() override;

private:
	QImage _mask;
	QImage _tinted;
	QColor _color;

};

SymbolEmoji::SymbolEmoji(const QByteArray &json) {
	const auto side = Ui::Emoji::GetSizeLarge();
	_mask = RenderLottieFrame(json, QSize(side, side), 0);
}

int SymbolEmoji::width() {
	return Ui::Emoji::GetSizeLarge() / style::DevicePixelRatio();
}

QString SymbolEmoji::entityData() {
	return u"tele-gift-grid-symbol"_q;
}

void SymbolEmoji::paint(QPainter &p, const Context &context) {
	if (_mask.isNull()) {
		return;
	}
	const auto color = *context.textColor;
	if (_tinted.isNull() || _color != color) {
		_color = color;
		_tinted = _mask;
		auto q = QPainter(&_tinted);
		q.setCompositionMode(QPainter::CompositionMode_SourceIn);
		q.fillRect(QRect(QPoint(), _tinted.size()), color);
		q.end();
		_tinted.setDevicePixelRatio(style::DevicePixelRatio());
	}
	p.drawImage(context.position, _tinted);
}

void SymbolEmoji::unload() {
	_tinted = QImage();
}

bool SymbolEmoji::ready() {
	return !_mask.isNull();
}

bool SymbolEmoji::readyInDefaultState() {
	return ready();
}

} // namespace

QJsonObject SerializeCell(const Cell &cell) {
	auto result = QJsonObject();
	switch (cell.kind) {
	case CellKind::Empty:
		return result;
	case CellKind::Unique:
		result.insert(u"kind"_q, u"unique"_q);
		result.insert(u"collection"_q, cell.collection);
		result.insert(u"model"_q, cell.model);
		result.insert(u"backdrop"_q, cell.backdrop);
		result.insert(u"symbol"_q, cell.symbol);
		result.insert(u"number"_q, cell.number);
		break;
	case CellKind::Regular:
		result.insert(u"kind"_q, u"gift"_q);
		result.insert(u"gift"_q, QString::number(cell.giftId));
		result.insert(u"price"_q, cell.price);
		break;
	}
	result.insert(u"ribbon"_q, RibbonName(cell.ribbon));
	if (!cell.ribbonText.isEmpty()) {
		result.insert(u"ribbon_text"_q, cell.ribbonText);
	}
	if (cell.ribbonColor.isValid()) {
		result.insert(
			u"ribbon_color"_q,
			cell.ribbonColor.name(QColor::HexRgb));
	}
	if (cell.pinned) {
		result.insert(u"pinned"_q, true);
	}
	if (cell.hidden) {
		result.insert(u"hidden"_q, true);
	}
	if (cell.excluded) {
		result.insert(u"excluded"_q, true);
	}
	return result;
}

Cell ParseCell(const QJsonObject &object) {
	auto result = Cell();
	const auto text = [&](const QString &key) {
		return object.value(key).toString().left(kMaxName);
	};
	const auto kind = object.value(u"kind"_q).toString();
	if (kind == u"unique"_q) {
		result.kind = CellKind::Unique;
		result.collection = text(u"collection"_q);
		result.model = text(u"model"_q);
		result.backdrop = text(u"backdrop"_q);
		result.symbol = text(u"symbol"_q);
		result.number = std::clamp(
			object.value(u"number"_q).toInt(1),
			0,
			kMaxNumber);
		if (result.collection.isEmpty()
			|| result.model.isEmpty()
			|| result.backdrop.isEmpty()
			|| result.symbol.isEmpty()) {
			return Cell();
		}
	} else if (kind == u"gift"_q) {
		result.kind = CellKind::Regular;
		result.giftId = object.value(u"gift"_q).toString().toULongLong();
		result.price = object.value(u"price"_q).toBool(true);
		if (!result.giftId) {
			return Cell();
		}
	} else {
		return Cell();
	}
	result.ribbon = ParseRibbon(object.value(u"ribbon"_q).toString());
	result.ribbonText = object.value(
		u"ribbon_text"_q).toString().left(kMaxRibbon);
	const auto color = QColor(object.value(u"ribbon_color"_q).toString());
	if (color.isValid()) {
		result.ribbonColor = color;
	}
	result.pinned = object.value(u"pinned"_q).toBool()
		&& (result.kind == CellKind::Unique);
	result.hidden = object.value(u"hidden"_q).toBool();
	result.excluded = object.value(u"excluded"_q).toBool();
	return result;
}

int ParseNumber(const QString &text) {
	auto digits = QString();
	for (const auto &ch : text) {
		if (ch.isDigit()) {
			digits.append(ch);
		}
	}
	if (digits.isEmpty()) {
		return -1;
	}
	auto ok = false;
	const auto value = digits.left(9).toInt(&ok);
	return ok ? std::clamp(value, 0, kMaxNumber) : -1;
}

bool CanPin(const Cell &cell) {
	return (cell.kind == CellKind::Unique);
}

bool SameSource(const Cell &a, const Cell &b) {
	return (a.kind == b.kind)
		&& (a.collection == b.collection)
		&& (a.model == b.model)
		&& (a.backdrop == b.backdrop)
		&& (a.symbol == b.symbol)
		&& (a.giftId == b.giftId);
}

Ribbon AutoRibbon(const Data::StarGift &gift) {
	return !gift.limitedCount
		? Ribbon::None
		: (gift.soldOut || !gift.limitedLeft)
		? Ribbon::SoldOut
		: Ribbon::Limited;
}

Cell CellFromUnique(const Data::UniqueGift &unique) {
	return Cell{
		.kind = CellKind::Unique,
		.collection = unique.title,
		.model = unique.model.name,
		.backdrop = unique.backdrop.name,
		.symbol = unique.pattern.name,
		.number = unique.number,
	};
}

RibbonLook ComputeRibbon(const Cell &cell, const Resolved &resolved) {
	const auto unique = (cell.kind == CellKind::Unique);
	auto kind = cell.ribbon;
	if (kind == Ribbon::Auto && !unique) {
		const auto &gift = resolved.gift;
		kind = (!gift || !gift->limitedCount)
			? Ribbon::None
			: (gift->soldOut || !gift->limitedLeft)
			? Ribbon::SoldOut
			: Ribbon::Limited;
	}
	auto result = RibbonLook();
	switch (kind) {
	case Ribbon::None:
		return result;
	case Ribbon::Auto:
		result.text = '#' + Lang::FormatCountDecimal(cell.number);
		break;
	case Ribbon::Limited:
		result.text = tr::lng_gift_stars_limited(tr::now);
		break;
	case Ribbon::SoldOut:
		result.text = tr::lng_gift_stars_sold_out(tr::now);
		break;
	case Ribbon::Custom:
		result.text = cell.ribbonText.trimmed();
		break;
	}
	if (result.text.isEmpty()) {
		return RibbonLook();
	}
	const auto white = QColor(255, 255, 255);
	const auto clear = QColor(0, 0, 0, 0);
	if (cell.ribbonColor.isValid()) {
		result.bg1 = cell.ribbonColor;
		result.bg2 = clear;
		result.fg = white;
	} else if (unique
		&& kind != Ribbon::Limited
		&& kind != Ribbon::SoldOut) {
		result.bg1 = resolved.colors.edge;
		result.bg2 = resolved.colors.pattern;
		result.fg = white;
	} else {
		result.bg1 = (kind == Ribbon::SoldOut)
			? st::attentionButtonFg->c
			: st::windowActiveTextFg->c;
		result.bg2 = clear;
		result.fg = st::windowBg->c;
	}
	return result;
}

Info::PeerGifts::GiftDescriptor Descriptor(
		const Cell &cell,
		const Resolved &resolved) {
	Expects(resolved.gift.has_value());

	auto info = *resolved.gift;
	if (cell.kind == CellKind::Unique) {
		return Info::PeerGifts::GiftTypeStars{
			.info = std::move(info),
			.pinned = cell.pinned,
			.hidden = cell.hidden,
			.mine = true,
		};
	}
	info.limitedCount = std::max(info.limitedCount, 1);
	if (cell.price) {
		info.starsResellMin = info.stars;
		info.resellCount = 1;
	}
	return Info::PeerGifts::GiftTypeStars{
		.info = std::move(info),
		.hidden = cell.hidden,
		.resale = cell.price,
	};
}

QString FormatStars(int64 stars) {
	const auto onlyK = (stars < 100'000'000);
	return (stars >= 1'000'000)
		? Lang::FormatCountToShort(stars, onlyK).string
		: Lang::FormatCountDecimal(stars);
}

std::unique_ptr<Lottie::Instance> MakeLottie(const QByteArray &bytes) {
	if (bytes.isEmpty()) {
		return nullptr;
	}
	auto result = Lottie::Instance::Create(
		Lottie::ReadUtf8(Images::UnpackGzip(bytes)),
		nullptr);
	if (!result
		|| result->framesCount() <= 0
		|| result->frameRate() <= 0.
		|| result->size().isEmpty()) {
		return nullptr;
	}
	return result;
}

QImage RenderLottieFrame(const QByteArray &json, QSize size, int frame) {
	auto instance = MakeLottie(json);
	if (!instance || size.isEmpty()) {
		return QImage();
	}
	auto result = QImage(size, QImage::Format_ARGB32_Premultiplied);
	instance->renderToPrepared(
		result,
		std::clamp(frame, 0, instance->framesCount() - 1));
	return result;
}

std::unique_ptr<Ui::Text::CustomEmoji> MakeSymbolEmoji(
		const QByteArray &json) {
	return std::make_unique<SymbolEmoji>(json);
}

Library::Library(not_null<Main::Session*> session)
: _session(session)
, _delegate(session, Info::PeerGifts::GiftButtonMode::Minimal) {
}

Library::~Library() = default;

not_null<Main::Session*> Library::session() const {
	return _session;
}

not_null<Info::PeerGifts::Delegate*> Library::delegate() {
	return &_delegate;
}

QSize Library::single() {
	return _delegate.buttonSize();
}

QMargins Library::extend() const {
	return _delegate.buttonExtend();
}

void Library::collections(
		Fn<void(const std::vector<QString>&)> done,
		Fn<void()> fail) {
	if (!_collections.empty()) {
		done(_collections);
		return;
	}
	GiftStudio::RequestGifts(crl::guard(this, [=](
			std::vector<QString> list) {
		_collections = std::move(list);
		done(_collections);
	}), crl::guard(this, fail));
}

void Library::parts(
		const QString &collection,
		Fn<void(const GiftStudio::Parts&)> done,
		Fn<void()> fail) {
	if (const auto i = _parts.find(collection); i != end(_parts)) {
		GiftStudio::SyncCustomModels(i->second.models);
		done(i->second);
		return;
	}
	GiftStudio::RequestParts(collection, crl::guard(this, [=](
			GiftStudio::Parts parts) {
		const auto i = _parts.emplace(collection, std::move(parts)).first;
		done(i->second);
	}), crl::guard(this, fail));
}

void Library::catalog(Fn<void(const std::vector<Data::StarGift>&)> done) {
	if (_catalogLoaded) {
		done(_catalog);
		return;
	}
	RequestGiftCatalog(_session, crl::guard(this, [=](
			const std::vector<Data::StarGift> &list) {
		if (!list.empty()) {
			_catalog = list;
			_catalogLoaded = true;
		}
		done(_catalog);
	}));
}

std::optional<Data::StarGift> Library::findGift(uint64 id) const {
	for (const auto &gift : _catalog) {
		if (gift.id == id) {
			return gift;
		}
	}
	return std::nullopt;
}

void Library::resolve(const Cell &cell, Fn<void(Resolved)> done) {
	switch (cell.kind) {
	case CellKind::Empty:
		done(Resolved());
		return;
	case CellKind::Unique:
		resolveUnique(cell, std::move(done));
		return;
	case CellKind::Regular:
		resolveRegular(cell, std::move(done));
		return;
	}
}

void Library::resolveUnique(const Cell &cell, Fn<void(Resolved)> done) {
	if (GiftStudio::IsRegularGift(cell.collection) && _collections.empty()) {
		const auto retry = [=] {
			resolveUniqueParts(cell, done);
		};
		collections([=](const std::vector<QString> &) {
			retry();
		}, retry);
		return;
	}
	resolveUniqueParts(cell, std::move(done));
}

void Library::resolveUniqueParts(const Cell &cell, Fn<void(Resolved)> done) {
	const auto fail = [=] {
		done(Resolved{ .failed = true });
	};
	parts(cell.collection, [=](const GiftStudio::Parts &parts) {
		const auto modelIndex = GiftStudio::FindModel(parts.models, cell.model);
		const auto model = (modelIndex >= 0)
			? &parts.models[modelIndex]
			: nullptr;
		const auto backdrop = FindByName(parts.backdrops, cell.backdrop);
		const auto symbol = FindByName(parts.symbols, cell.symbol);
		if (!model || !backdrop || !symbol) {
			fail();
			return;
		}
		struct Pending {
			QByteArray model;
			QByteArray symbol;
			int left = 2;
			bool failed = false;
		};
		const auto pending = std::make_shared<Pending>();
		const auto modelAttribute = *model;
		const auto symbolAttribute = *symbol;
		const auto title = GiftStudio::CollectionTitle(cell.collection);
		const auto modelName = model->name;
		const auto symbolName = symbol->name;
		const auto backdropName = backdrop->name;
		const auto colors = backdrop->colors;
		const auto modelPermille = model->permille;
		const auto symbolPermille = symbol->permille;
		const auto backdropPermille = backdrop->permille;
		const auto finish = crl::guard(this, [=] {
			if (--pending->left) {
				return;
			} else if (pending->failed) {
				fail();
				return;
			}
			const auto key = cell.collection + '\n';
			const auto document = localSticker(
				u"model\n"_q + key + modelAttribute.key(),
				pending->model);
			const auto pattern = localSticker(
				u"symbol\n"_q + key + symbolName,
				pending->symbol);
			auto unique = std::make_shared<Data::UniqueGift>(
				Data::UniqueGift{
					.id = base::RandomValue<CollectibleId>(),
					.title = title,
					.nanoTonForResale = 0,
					.starsForResale = 0,
					.number = cell.number,
					.model = Data::UniqueGiftModel{
						{ modelName, modelPermille },
						document,
					},
					.pattern = Data::UniqueGiftPattern{
						{ symbolName, symbolPermille },
						pattern,
					},
					.backdrop = Data::UniqueGiftBackdrop{
						{ backdropName, backdropPermille },
						colors.center,
						colors.edge,
						colors.pattern,
						colors.text,
					},
				});
			done(Resolved{
				.colors = colors,
				.modelJson = pending->model,
				.symbolJson = pending->symbol,
				.gift = Data::StarGift{
					.id = base::RandomValue<uint64>(),
					.unique = std::move(unique),
					.document = document,
					.resellTitle = title,
					.limitedCount = 1,
				},
			});
		});
		GiftStudio::RequestModel(cell.collection, modelAttribute, [=](
				QByteArray json) {
			pending->model = std::move(json);
			finish();
		}, [=] {
			pending->failed = true;
			finish();
		});
		GiftStudio::RequestSymbol(cell.collection, symbolAttribute, [=](
				QByteArray json) {
			pending->symbol = std::move(json);
			finish();
		}, [=] {
			pending->failed = true;
			finish();
		});
	}, fail);
}

void Library::resolveRegular(const Cell &cell, Fn<void(Resolved)> done) {
	const auto id = cell.giftId;
	catalog([=](const std::vector<Data::StarGift> &) {
		auto gift = findGift(id);
		if (!gift) {
			done(Resolved{ .failed = true });
			return;
		}
		gift->unique = nullptr;
		gift->auctionSlug = QString();
		gift->auctionStartDate = 0;
		gift->requirePremium = false;
		gift->lockedUntilDate = 0;
		gift->perUserTotal = 0;
		gift->perUserRemains = 0;
		done(Resolved{ .gift = std::move(gift) });
	});
}

not_null<DocumentData*> Library::localSticker(
		const QString &key,
		const QByteArray &json) {
	static auto Ids = base::flat_map<QString, DocumentId>();
	auto &id = Ids[key];
	if (!id) {
		id = base::RandomValue<DocumentId>();
	}
	const auto document = _session->data().document(
		id,
		0,
		QByteArray(),
		base::unixtime::now(),
		QVector<MTPDocumentAttribute>{
			MTP_documentAttributeSticker(
				MTP_flags(0),
				MTP_string(),
				MTP_inputStickerSetEmpty(),
				MTPMaskCoords()),
			MTP_documentAttributeImageSize(
				MTP_int(kStickerSide),
				MTP_int(kStickerSide)),
		},
		u"application/x-tgsticker"_q,
		InlineImageLocation(),
		ImageWithLocation(),
		ImageWithLocation(),
		false,
		0,
		std::min(int64(json.size()), kReportedSize));
	auto media = document->createMediaView();
	media->setBytes(json);
	_media[key] = std::move(media);
	return document;
}

void Library::stickerBytes(
		not_null<DocumentData*> document,
		Fn<void(QByteArray)> done) {
	const auto media = document->createMediaView();
	const auto read = [=] {
		auto bytes = media->bytes();
		if (bytes.isEmpty()) {
			auto file = QFile(document->filepath());
			if (file.open(QIODevice::ReadOnly)) {
				bytes = file.readAll();
			}
		}
		return bytes;
	};
	if (media->loaded()) {
		done(read());
		return;
	}
	_loading.push_back(media);
	const auto finished = std::make_shared<bool>(false);
	const auto finish = [=](QByteArray bytes) {
		if (!*finished) {
			*finished = true;
			done(std::move(bytes));
		}
	};
	media->automaticLoad(document->stickerSetOrigin(), nullptr);
	_session->downloaderTaskFinished(
	) | rpl::filter([=] {
		return !*finished && media->loaded();
	}) | rpl::take(1) | rpl::on_next([=] {
		finish(read());
	}, _lifetime);
	base::call_delayed(kLoadTimeout, this, [=] {
		finish(media->loaded() ? read() : QByteArray());
	});
}

CellDelegate::CellDelegate(not_null<Library*> library)
: _library(library) {
}

void CellDelegate::setCell(const Cell &cell, const Resolved &resolved) {
	_cell = cell;
	_resolved = resolved;
	const auto look = ComputeRibbon(cell, resolved);
	if (look != _look) {
		_look = look;
		_badgeValid = false;
	}
}

TextWithEntities CellDelegate::star() {
	return _library->delegate()->star();
}

TextWithEntities CellDelegate::monostar() {
	return _library->delegate()->monostar();
}

TextWithEntities CellDelegate::monoton() {
	return _library->delegate()->monoton();
}

TextWithEntities CellDelegate::ministar() {
	return _library->delegate()->ministar();
}

Ui::Text::MarkedContext CellDelegate::textContext() {
	return _library->delegate()->textContext();
}

QSize CellDelegate::buttonSize() {
	return _library->delegate()->buttonSize();
}

QMargins CellDelegate::buttonExtend() const {
	return _library->delegate()->buttonExtend();
}

auto CellDelegate::buttonPatternEmoji(
	not_null<Data::UniqueGift*> unique,
	Fn<void()> repaint)
-> std::unique_ptr<Ui::Text::CustomEmoji> {
	return MakeSymbolEmoji(_resolved.symbolJson);
}

QImage CellDelegate::background() {
	return _library->delegate()->background();
}

rpl::producer<not_null<DocumentData*>> CellDelegate::sticker(
		const Info::PeerGifts::GiftDescriptor &descriptor) {
	return _library->delegate()->sticker(descriptor);
}

not_null<StickerPremiumMark*> CellDelegate::hiddenMark() {
	return _library->delegate()->hiddenMark();
}

QImage CellDelegate::cachedBadge(const Info::PeerGifts::GiftBadge &badge) {
	if (!_badgeValid) {
		_badge = _look.text.isEmpty()
			? QImage()
			: Info::PeerGifts::ValidateRotatedBadge({
				.text = _look.text,
				.bg1 = _look.bg1,
				.bg2 = _look.bg2,
				.fg = _look.fg,
				.small = true,
			}, QMargins());
		_badgeValid = true;
	}
	return _badge;
}

bool CellDelegate::amPremium() {
	return _library->delegate()->amPremium();
}

void CellDelegate::invalidateCache() {
	_library->delegate()->invalidateCache();
	_look = ComputeRibbon(_cell, _resolved);
	_badgeValid = false;
}

QImage &CellDelegate::craftUnavailableFrameCache(
		not_null<Info::PeerGifts::GiftButton*> button,
		TimeId until) {
	return _library->delegate()->craftUnavailableFrameCache(button, until);
}

} // namespace Tele::GiftGrid

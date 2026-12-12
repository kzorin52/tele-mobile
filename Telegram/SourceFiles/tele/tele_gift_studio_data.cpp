#include "tele/tele_gift_studio_data.h"

#include "data/data_star_gift.h"
#include "lottie/details/lottie_instance.h"
#include "lottie/lottie_common.h"
#include "settings.h"
#include "tele/tele_gift_studio_emoji.h"
#include "tele/tele_gift_studio_store.h"
#include "tele/tele_launch_flags.h"
#include "tele/tele_lowercase.h"
#include "ui/image/image_prepare.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSaveFile>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Tele::GiftStudio {
namespace {

constexpr auto kHost = "https://api.changes.tg/";
constexpr auto kTimeout = 20 * 1000;
constexpr auto kMaxSize = qint64(8 * 1024 * 1024);
constexpr auto kMaxMemory = qint64(48 * 1024 * 1024);
constexpr auto kMaxPreviewRequests = 6;
constexpr auto kOriginalKey = "@original";
constexpr auto kCustomPrefix = "@my/";
constexpr auto kMaxCustomModel = qint64(1024 * 1024);
constexpr auto kCustomIdLength = 16;
constexpr auto kPreviewSide = 64;
constexpr auto kSourceSeparator = ':';
constexpr auto kTeddyCollection = "Teddy Bear (fake)";
constexpr auto kTeddyTitle = "Teddy Bear";
constexpr auto kEmojiPrefix = "@emoji/";
constexpr auto kTeddyOriginal = uint64(5224731332222948037ULL);
constexpr auto kTeddyPermille = 100;

struct FakeModel {
	const char *name = nullptr;
	uint64 document = 0;
};

constexpr auto kTeddyModels = std::array<FakeModel, 9>{ {
	{ "New Year's", 5226692594678924691ULL },
	{ "Valentine's", 5224216743601277523ULL },
	{ "March 8th", 5294364490236734763ULL },
	{ "Lucky One", 5316536232405145208ULL },
	{ "Clowning", 5361934504875297884ULL },
	{ "Easter", 5393437879538063724ULL },
	{ "Working Class", 5449398593280580173ULL },
	{ "Football Lover", 5398020738491919159ULL },
	{ "Explosive", 5470129614439362117ULL },
} };

struct RegularName {
	uint64 id = 0;
	const char *name = nullptr;
};

constexpr auto kRegularNames = std::array<RegularName, 30>{ {
	{ 5170145012310081615ULL, "Ribbon Heart" },
	{ 5170233102089322756ULL, "Cuddle Bear" },
	{ 5170250947678437525ULL, "Surprise Box" },
	{ 5168103777563050263ULL, "Red Rose" },
	{ 5170144170496491616ULL, "Candle Cake" },
	{ 5170314324215857265ULL, "Tulip Bouquet" },
	{ 5170564780938756245ULL, "Space Rocket" },
	{ 5168043875654172773ULL, "Golden Cup" },
	{ 5170690322832818290ULL, "Sparkle Ring" },
	{ 5170521118301225164ULL, "Blue Gem" },
	{ 6028601630662853006ULL, "Bubbly Bottle" },
	{ 5872744075014177223ULL, "Kitty Valentine" },
	{ 5933770397739647689ULL, "March Eight" },
	{ 5773791997064119815ULL, "Easter Kulich" },
	{ 5807641025165919973ULL, "May Day" },
	{ 5830323722413671504ULL, "Victory Star" },
	{ 5832325860073407546ULL, "Dove Stamp" },
	{ 5897607679345427347ULL, "Golden Sundae" },
	{ 5832279504491381684ULL, "Hoodie Bear" },
	{ 5834918435477259676ULL, "Beach Castle" },
	{ 5832371318007268701ULL, "Coco Cocktail" },
	{ 5884080014126745057ULL, "Secret Case" },
	{ 6003477390536213997ULL, "Durov Figurine" },
	{ 6001425315291727333ULL, "Training Shirt" },
	{ 6001229799790478558ULL, "Black Sneakers" },
	{ 5775955135867913556ULL, "Spooky Grave" },
	{ 5776227780391864916ULL, "Ruby Coffin" },
	{ 5775966332847654507ULL, "Slasher Mask" },
	{ 5818708013426410448ULL, "Silver Plane" },
	{ 5956308547863052791ULL, "Fire Horse" },
} };

[[nodiscard]] const char *RegularTitle(const QString &collection) {
	auto ok = false;
	const auto id = CollectionBase(collection).toULongLong(&ok);
	if (!ok) {
		return nullptr;
	}
	for (const auto &entry : kRegularNames) {
		if (entry.id == id) {
			return entry.name;
		}
	}
	return nullptr;
}

struct Pending {
	std::vector<Fn<void(QByteArray)>> done;
	std::vector<Fn<void()>> fail;
};

struct Pool {
	std::vector<Backdrop> backdrops;
	std::vector<Attribute> symbols;
};

struct Cache {
	base::flat_map<QString, QByteArray> bytes;
	base::flat_map<QString, int> regularNumbers;
	std::optional<Pool> pool;
	std::vector<Fn<void(const Pool&)>> poolDone;
	std::vector<Fn<void()>> poolFail;
	qint64 total = 0;
	base::flat_map<QString, Pending> pending;
	base::flat_map<QString, QImage> previews;
	base::flat_set<QString> failedPreviews;
	base::flat_set<QString> renderingPreviews;
	int previewRequests = 0;
};

[[nodiscard]] Cache &Data() {
	static auto result = Cache();
	return result;
}

[[nodiscard]] QNetworkAccessManager *Manager() {
	static const auto result = new QNetworkAccessManager(
		QCoreApplication::instance());
	return result;
}

[[nodiscard]] QString Segment(const QString &value) {
	return QString::fromLatin1(QUrl::toPercentEncoding(value));
}

[[nodiscard]] QString DiskFolder() {
	return cWorkingDir() + u"tdata/tele_gift_studio/"_q;
}

[[nodiscard]] QString DiskPath(const QString &path) {
	const auto hash = QCryptographicHash::hash(
		path.toUtf8(),
		QCryptographicHash::Sha1);
	return DiskFolder() + QString::fromLatin1(hash.toHex());
}

[[nodiscard]] QString ModelsFolder() {
	return cWorkingDir() + u"tdata/tele_gift_studio_models/"_q;
}

[[nodiscard]] QString CustomId(const QString &key) {
	if (!IsCustomModel(key)) {
		return QString();
	}
	const auto result = key.mid(int(std::strlen(kCustomPrefix)));
	if (result.size() != kCustomIdLength) {
		return QString();
	}
	for (const auto ch : result) {
		const auto hex = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
		if (!hex) {
			return QString();
		}
	}
	return result;
}

[[nodiscard]] QString CustomFile(const QString &id) {
	return ModelsFolder() + id + u".tgs"_q;
}

[[nodiscard]] QString CustomPath(const QString &id) {
	return u"my/"_q + id;
}

[[nodiscard]] uint64 EmojiId(const QString &key) {
	if (!key.startsWith(QLatin1String(kEmojiPrefix))) {
		return 0;
	}
	auto ok = false;
	const auto result = key.mid(
		int(std::strlen(kEmojiPrefix))).toULongLong(&ok);
	return ok ? result : 0;
}

[[nodiscard]] QString EmojiKey(uint64 id) {
	return QString::fromLatin1(kEmojiPrefix) + QString::number(id);
}

[[nodiscard]] QString EmojiPath(uint64 id) {
	return u"emoji/"_q + QString::number(id);
}

[[nodiscard]] uint64 ModelEmoji(const QString &gift, const QString &key) {
	return (key == QLatin1String(kOriginalKey))
		? (IsFakeCollection(gift) ? kTeddyOriginal : 0)
		: EmojiId(key);
}

[[nodiscard]] bool LocalPreview(
		PreviewKind kind,
		const QString &gift,
		const QString &name) {
	switch (kind) {
	case PreviewKind::Gift: return IsFakeCollection(gift);
	case PreviewKind::Model:
		return IsCustomModel(name) || (ModelEmoji(gift, name) != 0);
	case PreviewKind::Symbol: return false;
	}
	return false;
}

[[nodiscard]] bool ValidLottie(const QByteArray &json) {
	const auto instance = Lottie::Instance::Create(
		Lottie::ReadUtf8(json),
		nullptr);
	return instance
		&& (instance->framesCount() > 0)
		&& (instance->frameRate() > 0.)
		&& !instance->size().isEmpty();
}

[[nodiscard]] QImage RenderPreview(const QByteArray &json) {
	const auto instance = Lottie::Instance::Create(
		Lottie::ReadUtf8(json),
		nullptr);
	if (!instance || instance->framesCount() <= 0) {
		return QImage();
	}
	auto result = QImage(
		QSize(kPreviewSide, kPreviewSide),
		QImage::Format_ARGB32_Premultiplied);
	result.fill(Qt::transparent);
	instance->renderToPrepared(result, 0);
	return result;
}

[[nodiscard]] QByteArray ReadDisk(const QString &path) {
	auto file = QFile(DiskPath(path));
	if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxSize) {
		return QByteArray();
	}
	return file.readAll();
}

void WriteDisk(const QString &path, const QByteArray &bytes) {
	QDir().mkpath(DiskFolder());
	auto file = QFile(DiskPath(path));
	if (file.open(QIODevice::WriteOnly)) {
		file.write(bytes);
	}
}

void Remember(const QString &path, const QByteArray &bytes) {
	auto &data = Data();
	if (data.bytes.contains(path)) {
		return;
	} else if (data.total + bytes.size() > kMaxMemory) {
		data.bytes.clear();
		data.total = 0;
	}
	data.total += bytes.size();
	data.bytes.emplace(path, bytes);
}

void Fetch(
		const QString &path,
		bool disk,
		Fn<void(QByteArray)> done,
		Fn<void()> fail) {
	auto &data = Data();
	if (const auto i = data.bytes.find(path); i != end(data.bytes)) {
		done(i->second);
		return;
	}
	if (disk) {
		auto bytes = ReadDisk(path);
		if (!bytes.isEmpty()) {
			Remember(path, bytes);
			done(std::move(bytes));
			return;
		}
	}
	if (OfflineForLaunch()) {
		fail();
		return;
	}
	auto &pending = data.pending[path];
	pending.done.push_back(std::move(done));
	pending.fail.push_back(std::move(fail));
	if (pending.done.size() > 1) {
		return;
	}
	auto request = QNetworkRequest(
		QUrl::fromEncoded(QByteArray(kHost) + path.toLatin1()));
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setTransferTimeout(std::chrono::milliseconds(kTimeout));
	const auto reply = Manager()->get(request);
	QTimer::singleShot(kTimeout, reply, [=] {
		reply->abort();
	});
	QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [=](
			qint64 ready,
			qint64 total) {
		if (ready > kMaxSize || total > kMaxSize) {
			reply->abort();
		}
	});
	QObject::connect(reply, &QNetworkReply::finished, reply, [=] {
		reply->deleteLater();
		const auto status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		auto bytes = (status == 200 && reply->error() == QNetworkReply::NoError)
			? reply->readAll()
			: QByteArray();
		auto callbacks = Data().pending.take(path).value_or(Pending());
		if (bytes.isEmpty()) {
			LOG(("Tele Gift Studio Error: %1 %2").arg(path).arg(status
				? QString::number(status)
				: reply->errorString()));
			for (const auto &callback : callbacks.fail) {
				callback();
			}
			return;
		}
		Remember(path, bytes);
		if (disk) {
			WriteDisk(path, bytes);
		}
		for (const auto &callback : callbacks.done) {
			callback(bytes);
		}
	});
}

[[nodiscard]] QJsonArray ParseArray(const QByteArray &bytes) {
	auto error = QJsonParseError();
	const auto document = QJsonDocument::fromJson(bytes, &error);
	return (error.error == QJsonParseError::NoError && document.isArray())
		? document.array()
		: QJsonArray();
}

[[nodiscard]] Data::UniqueGiftRarity ParseTier(const QString &text) {
	using Rarity = Data::UniqueGiftRarity;
	const auto lower = text.trimmed().toLower();
	return (lower == u"uncommon"_q)
		? Rarity::Uncommon
		: (lower == u"rare"_q)
		? Rarity::Rare
		: (lower == u"epic"_q)
		? Rarity::Epic
		: (lower == u"legendary"_q)
		? Rarity::Legendary
		: Rarity::Default;
}

[[nodiscard]] std::vector<Attribute> ParseAttributes(
		const QByteArray &bytes) {
	auto result = std::vector<Attribute>();
	for (const auto &value : ParseArray(bytes)) {
		const auto object = value.toObject();
		const auto name = object.value(u"name"_q).toString();
		if (!name.isEmpty()) {
			result.push_back({
				.name = name,
				.permille = object.value(u"rarityPermille"_q).toInt(),
				.tier = ParseTier(object.value(u"rarityTier"_q).toString()),
			});
		}
	}
	return result;
}

[[nodiscard]] QColor ParseColor(const QJsonValue &value) {
	const auto rgb = uint32(value.toInt());
	return QColor((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

[[nodiscard]] std::vector<Backdrop> ParseBackdrops(const QByteArray &bytes) {
	auto result = std::vector<Backdrop>();
	for (const auto &value : ParseArray(bytes)) {
		const auto object = value.toObject();
		const auto name = object.value(u"name"_q).toString();
		if (!name.isEmpty()) {
			result.push_back({
				.name = name,
				.permille = object.value(u"rarityPermille"_q).toInt(),
				.colors = {
					.center = ParseColor(object.value(u"centerColor"_q)),
					.edge = ParseColor(object.value(u"edgeColor"_q)),
					.pattern = ParseColor(object.value(u"patternColor"_q)),
					.text = ParseColor(object.value(u"textColor"_q)),
				},
			});
		}
	}
	return result;
}

[[nodiscard]] QString AssetPath(
		const QString &kind,
		const QString &gift,
		const QString &name,
		const QString &extension) {
	return kind + '/' + Segment(gift) + '/' + Segment(name) + extension;
}

[[nodiscard]] QString PreviewPath(
		PreviewKind kind,
		const QString &gift,
		const QString &name) {
	const auto extension = u".png?size=64"_q;
	switch (kind) {
	case PreviewKind::Gift:
		return IsFakeCollection(gift)
			? (EmojiPath(kTeddyOriginal) + u".png"_q)
			: (u"original/"_q + Segment(CollectionBase(gift)) + extension);
	case PreviewKind::Model:
		if (const auto emoji = ModelEmoji(gift, name)) {
			return EmojiPath(emoji) + u".png"_q;
		}
		return IsOriginalModel(name)
			? (u"original/"_q + Segment(CollectionBase(gift)) + extension)
			: IsCustomModel(name)
			? CustomPath(CustomId(name))
			: AssetPath(u"model"_q, gift, name, extension);
	case PreviewKind::Symbol:
		return AssetPath(u"symbol"_q, gift, name, extension);
	}
	return QString();
}

[[nodiscard]] std::vector<QString> ParseGifts(const QByteArray &bytes) {
	auto result = std::vector<QString>();
	for (const auto &value : ParseArray(bytes)) {
		const auto name = value.toString();
		if (!name.isEmpty()) {
			result.push_back(name);
		}
	}
	return result;
}

struct Dates {
	base::flat_map<QString, qint64> upgradable;
	std::vector<std::pair<QString, qint64>> regular;
};

[[nodiscard]] Dates ParseDates(const QByteArray &bytes) {
	auto result = Dates();
	for (const auto &value : ParseArray(bytes)) {
		const auto object = value.toObject();
		const auto name = object.value(u"name"_q).toString();
		const auto upgradable = object.value(u"upgradableAt"_q);
		const auto released = object.value(u"releasedAt"_q);
		const auto date = upgradable.isDouble() ? upgradable : released;
		if (!object.value(u"upgradable"_q).toBool(true)) {
			const auto id = object.value(u"id"_q).toString();
			auto ok = false;
			id.toULongLong(&ok);
			if (ok) {
				result.regular.emplace_back(
					id,
					released.isDouble() ? qint64(released.toDouble()) : 0);
			}
		} else if (!name.isEmpty() && date.isDouble()) {
			result.upgradable.emplace(name, qint64(date.toDouble()));
		}
	}
	return result;
}

[[nodiscard]] std::vector<QString> RegularGifts(
		std::vector<std::pair<QString, qint64>> list) {
	auto &numbers = Data().regularNumbers;
	numbers.clear();
	for (auto i = 0; i != int(list.size()); ++i) {
		numbers.emplace(list[i].first, i + 1);
	}
	ranges::reverse(list);
	ranges::stable_sort(list, ranges::greater(), [](const auto &entry) {
		return entry.second;
	});
	return list | ranges::views::transform([](const auto &entry) {
		return entry.first;
	}) | ranges::to_vector;
}

void SortNewestFirst(
		std::vector<QString> &gifts,
		const base::flat_map<QString, qint64> &dates) {
	ranges::reverse(gifts);
	const auto date = [&](const QString &name) {
		const auto i = dates.find(name);
		return (i != end(dates))
			? i->second
			: std::numeric_limits<qint64>::max();
	};
	ranges::stable_sort(gifts, ranges::greater(), date);
}

void RequestLottie(
		const QString &path,
		Fn<void(QByteArray)> done,
		Fn<void()> fail) {
	Fetch(path, true, [=](QByteArray bytes) {
		done(Images::UnpackGzip(bytes));
	}, fail);
}

template <typename Item>
void MergeUnique(
		std::vector<Item> &to,
		base::flat_set<QString> &names,
		std::vector<Item> &&from,
		const QString &source) {
	for (auto &item : from) {
		if (names.emplace(item.name).second) {
			if constexpr (std::is_same_v<Item, Attribute>) {
				item.source = source;
			}
			to.push_back(std::move(item));
		}
	}
}

void RequestPool(Fn<void(const Pool&)> done, Fn<void()> fail) {
	auto &data = Data();
	if (data.pool) {
		done(*data.pool);
		return;
	}
	data.poolDone.push_back(std::move(done));
	data.poolFail.push_back(std::move(fail));
	if (data.poolDone.size() > 1) {
		return;
	}
	const auto failed = [] {
		Data().poolDone.clear();
		for (const auto &callback : base::take(Data().poolFail)) {
			callback();
		}
	};
	Fetch(u"gifts"_q, false, [=](QByteArray bytes) {
		const auto gifts = ParseGifts(bytes);
		if (gifts.empty()) {
			failed();
			return;
		}
		struct Collected {
			std::vector<std::vector<Backdrop>> backdrops;
			std::vector<std::vector<Attribute>> symbols;
			int left = 0;
			bool incomplete = false;
		};
		const auto count = int(gifts.size());
		const auto collected = std::make_shared<Collected>();
		collected->backdrops.resize(count);
		collected->symbols.resize(count);
		collected->left = 2 * count;
		const auto check = [=] {
			if (--collected->left) {
				return;
			}
			auto pool = Pool();
			auto backdropNames = base::flat_set<QString>();
			auto symbolNames = base::flat_set<QString>();
			for (auto i = 0; i != count; ++i) {
				MergeUnique(
					pool.backdrops,
					backdropNames,
					std::move(collected->backdrops[i]),
					gifts[i]);
				MergeUnique(
					pool.symbols,
					symbolNames,
					std::move(collected->symbols[i]),
					gifts[i]);
			}
			ranges::stable_sort(pool.backdrops, ranges::less(), &Backdrop::permille);
			ranges::stable_sort(pool.symbols, ranges::less(), &Attribute::permille);
			if (pool.backdrops.empty() || pool.symbols.empty()) {
				failed();
				return;
			}
			auto &data = Data();
			data.poolFail.clear();
			if (collected->incomplete) {
				for (const auto &callback : base::take(data.poolDone)) {
					callback(pool);
				}
				return;
			}
			data.pool = std::move(pool);
			for (const auto &callback : base::take(data.poolDone)) {
				callback(*data.pool);
			}
		};
		const auto skip = [=] {
			collected->incomplete = true;
			check();
		};
		for (auto i = 0; i != count; ++i) {
			const auto segment = Segment(gifts[i]);
			Fetch(u"backdrops/"_q + segment + u"?sorted"_q, false, [=](
					QByteArray bytes) {
				collected->backdrops[i] = ParseBackdrops(bytes);
				check();
			}, skip);
			Fetch(u"symbols/"_q + segment + u"?sorted"_q, false, [=](
					QByteArray bytes) {
				collected->symbols[i] = ParseAttributes(bytes);
				check();
			}, skip);
		}
	}, failed);
}

void RequestEmoji(
		uint64 id,
		Fn<void(QByteArray)> done,
		Fn<void()> fail) {
	const auto path = EmojiPath(id);
	auto &data = Data();
	if (const auto i = data.bytes.find(path); i != end(data.bytes)) {
		done(i->second);
		return;
	}
	if (const auto raw = ReadDisk(path); !raw.isEmpty()) {
		auto json = Images::UnpackGzip(raw);
		Remember(path, json);
		done(std::move(json));
		return;
	}
	auto &pending = data.pending[path];
	pending.done.push_back(std::move(done));
	pending.fail.push_back(std::move(fail));
	if (pending.done.size() > 1) {
		return;
	}
	const auto failed = [=] {
		auto callbacks = Data().pending.take(path).value_or(Pending());
		for (const auto &callback : callbacks.fail) {
			callback();
		}
	};
	LoadEmojiSticker(id, [=](QByteArray raw) {
		auto json = Images::UnpackGzip(raw);
		if (json == raw || !ValidLottie(json)) {
			failed();
			return;
		}
		WriteDisk(path, raw);
		Remember(path, json);
		auto callbacks = Data().pending.take(path).value_or(Pending());
		for (const auto &callback : callbacks.done) {
			callback(json);
		}
	}, failed);
}

[[nodiscard]] Attribute OriginalModel() {
	return {
		.name = ModelTitle(QString::fromLatin1(kOriginalKey)),
		.id = QString::fromLatin1(kOriginalKey),
	};
}

void RequestFakeParts(Fn<void(Parts)> done, Fn<void()> fail) {
	auto models = std::vector<Attribute>{ OriginalModel() };
	for (const auto &model : kTeddyModels) {
		models.push_back({
			.name = QString::fromUtf8(model.name),
			.permille = kTeddyPermille,
			.id = EmojiKey(model.document),
		});
	}
	SyncCustomModels(models);
	RequestPool([=](const Pool &pool) {
		done(Parts{
			.models = models,
			.backdrops = pool.backdrops,
			.symbols = pool.symbols,
		});
	}, fail);
}

void RequestRegularParts(
		const QString &gift,
		Fn<void(Parts)> done,
		Fn<void()> fail) {
	auto models = std::vector<Attribute>{ OriginalModel() };
	SyncCustomModels(models);
	const auto source = RegularSource(gift);
	if (source.isEmpty()) {
		RequestPool([=](const Pool &pool) {
			done(Parts{
				.models = models,
				.backdrops = pool.backdrops,
				.symbols = pool.symbols,
			});
		}, fail);
		return;
	}
	struct Collected {
		Parts parts;
		int left = 2;
		bool failed = false;
	};
	const auto collected = std::make_shared<Collected>();
	collected->parts.models = std::move(models);
	const auto check = [=] {
		if (--collected->left || collected->failed) {
			return;
		}
		auto &parts = collected->parts;
		if (parts.backdrops.empty() || parts.symbols.empty()) {
			fail();
		} else {
			done(std::move(parts));
		}
	};
	const auto failed = [=] {
		if (!collected->failed) {
			collected->failed = true;
			fail();
		}
	};
	const auto segment = Segment(source);
	Fetch(u"backdrops/"_q + segment + u"?sorted"_q, false, [=](
			QByteArray bytes) {
		collected->parts.backdrops = ParseBackdrops(bytes);
		check();
	}, failed);
	Fetch(u"symbols/"_q + segment + u"?sorted"_q, false, [=](
			QByteArray bytes) {
		auto symbols = ParseAttributes(bytes);
		for (auto &symbol : symbols) {
			symbol.source = source;
		}
		collected->parts.symbols = std::move(symbols);
		check();
	}, failed);
}

} // namespace

int RarityValue(const Attribute &attribute) {
	return (attribute.tier != Data::UniqueGiftRarity::Default)
		? int(attribute.tier)
		: attribute.permille;
}

bool IsRegularGift(const QString &collection) {
	const auto base = CollectionBase(collection);
	if (base.isEmpty()) {
		return false;
	}
	for (const auto ch : base) {
		if (!ch.isDigit()) {
			return false;
		}
	}
	return true;
}

bool IsFakeCollection(const QString &collection) {
	return (collection == QLatin1String(kTeddyCollection));
}

bool IsVirtualCollection(const QString &collection) {
	return IsRegularGift(collection) || IsFakeCollection(collection);
}

CollectionGroup CollectionGroupOf(const QString &collection) {
	return IsFakeCollection(collection)
		? CollectionGroup::Extra
		: IsRegularGift(collection)
		? CollectionGroup::Gift
		: CollectionGroup::Collectible;
}

bool IsLegacyTitle(const QString &title) {
	return !title.compare(
		QLatin1String(kTeddyCollection),
		Qt::CaseInsensitive);
}

QString CollectionBase(const QString &collection) {
	const auto separator = collection.indexOf(kSourceSeparator);
	return (separator > 0) ? collection.left(separator) : collection;
}

QString RegularSource(const QString &collection) {
	const auto separator = collection.indexOf(kSourceSeparator);
	return (separator > 0) ? collection.mid(separator + 1) : QString();
}

QString RegularCollection(
		const QString &collection,
		const QString &source) {
	const auto base = CollectionBase(collection);
	return source.isEmpty() ? base : (base + kSourceSeparator + source);
}

QString CollectionTitle(const QString &collection) {
	if (IsFakeCollection(collection)) {
		return QString::fromLatin1(kTeddyTitle);
	} else if (!IsRegularGift(collection)) {
		return collection;
	} else if (const auto name = RegularTitle(collection)) {
		return QString::fromUtf8(name);
	}
	const auto &numbers = Data().regularNumbers;
	const auto i = numbers.find(CollectionBase(collection));
	return (i != end(numbers))
		? Lower(u"Regular gift #%1"_q).arg(i->second)
		: Lower(u"Regular gift"_q);
}

QString AssetCollection(
		const QString &collection,
		const Attribute &attribute) {
	return attribute.source.isEmpty() ? collection : attribute.source;
}

void RequestGifts(
		Fn<void(std::vector<QString>)> done,
		Fn<void()> fail) {
	struct Collected {
		std::vector<QString> gifts;
		Dates dates;
		int left = 2;
		bool failed = false;
	};
	const auto collected = std::make_shared<Collected>();
	const auto check = [=] {
		if (--collected->left || collected->failed) {
			return;
		}
		auto &gifts = collected->gifts;
		if (gifts.empty()) {
			fail();
			return;
		}
		SortNewestFirst(gifts, collected->dates.upgradable);
		auto regular = RegularGifts(std::move(collected->dates.regular));
		gifts.insert(end(gifts), regular.begin(), regular.end());
		gifts.push_back(QString::fromLatin1(kTeddyCollection));
		done(std::move(gifts));
	};
	Fetch(u"gifts"_q, false, [=](QByteArray bytes) {
		collected->gifts = ParseGifts(bytes);
		check();
	}, [=] {
		collected->failed = true;
		fail();
	});
	Fetch(u"dates"_q, false, [=](QByteArray bytes) {
		collected->dates = ParseDates(bytes);
		check();
	}, check);
}

void RequestIds(
		Fn<void(base::flat_map<uint64, QString>)> done,
		Fn<void()> fail) {
	Fetch(u"ids"_q, false, [=](QByteArray bytes) {
		auto error = QJsonParseError();
		const auto document = QJsonDocument::fromJson(bytes, &error);
		if (error.error != QJsonParseError::NoError
			|| !document.isObject()) {
			fail();
			return;
		}
		auto result = base::flat_map<uint64, QString>();
		const auto object = document.object();
		for (auto i = object.begin(); i != object.end(); ++i) {
			auto ok = false;
			const auto id = i.key().toULongLong(&ok);
			const auto name = i.value().toString();
			if (ok && !name.isEmpty()) {
				result.emplace(id, name);
			}
		}
		done(std::move(result));
	}, fail);
}

void RequestParts(
		const QString &gift,
		Fn<void(Parts)> done,
		Fn<void()> fail) {
	if (IsFakeCollection(gift)) {
		RequestFakeParts(std::move(done), std::move(fail));
		return;
	} else if (IsRegularGift(gift)) {
		RequestRegularParts(gift, std::move(done), std::move(fail));
		return;
	}
	struct Collected {
		Parts parts;
		int left = 3;
		bool failed = false;
	};
	const auto collected = std::make_shared<Collected>();
	const auto check = [=] {
		if (--collected->left || collected->failed) {
			return;
		}
		auto &parts = collected->parts;
		if (parts.models.empty()
			|| parts.backdrops.empty()
			|| parts.symbols.empty()) {
			fail();
		} else {
			done(std::move(parts));
		}
	};
	const auto failed = [=] {
		if (!collected->failed) {
			collected->failed = true;
			fail();
		}
	};
	const auto segment = Segment(gift);
	Fetch(u"models/"_q + segment + u"?sorted"_q, false, [=](QByteArray bytes) {
		auto models = ParseAttributes(bytes);
		if (!models.empty()) {
			models.insert(begin(models), OriginalModel());
		}
		SyncCustomModels(models);
		collected->parts.models = std::move(models);
		check();
	}, failed);
	Fetch(u"backdrops/"_q + segment + u"?sorted"_q, false, [=](
			QByteArray bytes) {
		collected->parts.backdrops = ParseBackdrops(bytes);
		check();
	}, failed);
	Fetch(u"symbols/"_q + segment + u"?sorted"_q, false, [=](
			QByteArray bytes) {
		collected->parts.symbols = ParseAttributes(bytes);
		check();
	}, failed);
}

bool IsOriginalModel(const QString &key) {
	return (key == QLatin1String(kOriginalKey));
}

bool IsCustomModel(const QString &key) {
	return key.startsWith(QLatin1String(kCustomPrefix));
}

QString ModelTitle(const QString &key) {
	if (IsOriginalModel(key)) {
		return Lower(u"Original"_q);
	} else if (const auto emoji = EmojiId(key)) {
		for (const auto &model : kTeddyModels) {
			if (model.document == emoji) {
				return QString::fromUtf8(model.name);
			}
		}
		return Lower(u"Missing model"_q);
	} else if (!IsCustomModel(key)) {
		return key;
	}
	const auto id = CustomId(key);
	for (const auto &model : CustomModels()) {
		if (model.id == id) {
			return model.name;
		}
	}
	return Lower(u"Missing model"_q);
}

ImportedModel ImportModel(const QString &path) {
	const auto error = [](const QString &text) {
		return ImportedModel{ .error = Lower(text) };
	};
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return error(u"Couldn't read the file."_q);
	} else if (file.size() > kMaxCustomModel) {
		return error(u"The file is larger than 1 MB."_q);
	}
	const auto bytes = file.readAll();
	if (bytes.size() < 2
		|| uchar(bytes[0]) != 0x1F
		|| uchar(bytes[1]) != 0x8B) {
		return error(u"That's not a .tgs file: it isn't gzip-compressed."_q);
	}
	const auto json = Images::UnpackGzip(bytes);
	if (json.isEmpty() || json == bytes) {
		return error(u"Couldn't unpack the .tgs file."_q);
	} else if (!ValidLottie(json)) {
		return error(u"Couldn't read the animation in this .tgs file."_q);
	}
	const auto id = QString::fromLatin1(QCryptographicHash::hash(
		bytes,
		QCryptographicHash::Sha1).toHex().left(kCustomIdLength));
	const auto target = CustomFile(id);
	if (!QFile::exists(target)) {
		QDir().mkpath(ModelsFolder());
		auto saved = QSaveFile(target);
		if (!saved.open(QIODevice::WriteOnly)
			|| saved.write(bytes) != bytes.size()
			|| !saved.commit()) {
			return error(u"Couldn't copy the model into tdata."_q);
		}
	}
	auto name = QFileInfo(path).completeBaseName().trimmed();
	AddCustomModel({
		.id = id,
		.name = name.isEmpty() ? u"model"_q : name,
	});
	return { .key = QString::fromLatin1(kCustomPrefix) + id };
}

void RemoveModel(const QString &key) {
	const auto id = CustomId(key);
	if (id.isEmpty()) {
		return;
	}
	QFile::remove(CustomFile(id));
	auto &data = Data();
	const auto path = CustomPath(id);
	if (const auto i = data.bytes.find(path); i != end(data.bytes)) {
		data.total -= i->second.size();
		data.bytes.erase(i);
	}
	const auto preview = PreviewPath(PreviewKind::Model, QString(), key);
	data.previews.remove(preview);
	data.failedPreviews.remove(preview);
	RemoveCustomModel(id);
}

void SyncCustomModels(std::vector<Attribute> &models) {
	models.erase(
		ranges::remove(models, true, &Attribute::custom),
		end(models));
	for (const auto &model : CustomModels()) {
		models.push_back({
			.name = model.name,
			.id = QString::fromLatin1(kCustomPrefix) + model.id,
			.custom = true,
		});
	}
}

int FindModel(const std::vector<Attribute> &models, const QString &key) {
	if (key.isEmpty()) {
		return -1;
	}
	for (auto i = 0; i != int(models.size()); ++i) {
		if (models[i].key() == key) {
			return i;
		}
	}
	for (auto i = 0; i != int(models.size()); ++i) {
		if (!models[i].name.compare(key, Qt::CaseInsensitive)) {
			return i;
		}
	}
	return -1;
}

int DefaultModel(const std::vector<Attribute> &models) {
	const auto i = ranges::find_if(models, [](const Attribute &model) {
		return (model.permille > 0);
	});
	return (i != end(models))
		? int(i - begin(models))
		: models.empty()
		? -1
		: 0;
}

void RequestModel(
		const QString &gift,
		const Attribute &model,
		Fn<void(QByteArray)> done,
		Fn<void()> fail) {
	const auto &key = model.key();
	if (const auto emoji = ModelEmoji(gift, key)) {
		RequestEmoji(emoji, std::move(done), std::move(fail));
		return;
	} else if (IsCustomModel(key)) {
		const auto id = CustomId(key);
		const auto path = CustomPath(id);
		auto &data = Data();
		if (const auto i = data.bytes.find(path); i != end(data.bytes)) {
			done(i->second);
			return;
		}
		auto file = QFile(CustomFile(id));
		if (id.isEmpty()
			|| !file.open(QIODevice::ReadOnly)
			|| file.size() > kMaxCustomModel) {
			fail();
			return;
		}
		auto json = Images::UnpackGzip(file.readAll());
		Remember(path, json);
		done(std::move(json));
		return;
	}
	RequestLottie(
		(IsOriginalModel(key)
			? (u"original/"_q + Segment(CollectionBase(gift)) + u".tgs"_q)
			: AssetPath(u"model"_q, gift, key, u".tgs"_q)),
		std::move(done),
		std::move(fail));
}

void RequestSymbol(
		const QString &gift,
		const Attribute &symbol,
		Fn<void(QByteArray)> done,
		Fn<void()> fail) {
	RequestLottie(
		AssetPath(
			u"symbol"_q,
			AssetCollection(gift, symbol),
			symbol.key(),
			u".tgs"_q),
		std::move(done),
		std::move(fail));
}

QImage LookupPreview(
		PreviewKind kind,
		const QString &gift,
		const QString &name) {
	const auto &previews = Data().previews;
	const auto i = previews.find(PreviewPath(kind, gift, name));
	return (i != end(previews)) ? i->second : QImage();
}

void RequestPreview(
		PreviewKind kind,
		const QString &gift,
		const QString &name,
		Fn<void()> ready) {
	auto &data = Data();
	const auto path = PreviewPath(kind, gift, name);
	if (data.previews.contains(path)
		|| data.failedPreviews.contains(path)
		|| data.pending.contains(path)
		|| data.renderingPreviews.contains(path)
		|| data.previewRequests >= kMaxPreviewRequests) {
		return;
	}
	++data.previewRequests;
	const auto finish = [=](QImage image) {
		auto &data = Data();
		--data.previewRequests;
		data.renderingPreviews.remove(path);
		if (image.isNull()) {
			data.failedPreviews.emplace(path);
		} else {
			data.previews.emplace(path, std::move(image));
		}
		ready();
	};
	if (LocalPreview(kind, gift, name)) {
		data.renderingPreviews.emplace(path);
		const auto key = (kind == PreviewKind::Gift)
			? QString::fromLatin1(kOriginalKey)
			: name;
		RequestModel(gift, Attribute{ .id = key }, [=](QByteArray json) {
			crl::async([=] {
				auto image = RenderPreview(json);
				crl::on_main([=, image = std::move(image)]() mutable {
					finish(std::move(image));
				});
			});
		}, [=] {
			finish(QImage());
		});
		return;
	}
	Fetch(path, true, [=](QByteArray bytes) {
		auto image = QImage::fromData(bytes, "PNG");
		finish(image.isNull()
			? QImage()
			: std::move(image).convertToFormat(
				QImage::Format_ARGB32_Premultiplied));
	}, [=] {
		finish(QImage());
	});
}

} // namespace Tele::GiftStudio

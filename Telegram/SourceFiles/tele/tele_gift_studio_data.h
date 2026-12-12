#pragma once

namespace Data {
enum class UniqueGiftRarity : int;
} // namespace Data

namespace Tele::GiftStudio {

struct Attribute {
	QString name;
	int permille = 0;
	QString id;
	QString source;
	bool custom = false;
	Data::UniqueGiftRarity tier = {};

	[[nodiscard]] const QString &key() const {
		return id.isEmpty() ? name : id;
	}
};

struct Colors {
	QColor center;
	QColor edge;
	QColor pattern;
	QColor text;
};

struct Backdrop {
	QString name;
	int permille = 0;
	Colors colors;
};

struct Parts {
	std::vector<Attribute> models;
	std::vector<Backdrop> backdrops;
	std::vector<Attribute> symbols;
};

enum class CollectionGroup {
	Collectible,
	Gift,
	Extra,
};

enum class PreviewKind {
	Gift,
	Model,
	Symbol,
};

[[nodiscard]] int RarityValue(const Attribute &attribute);

[[nodiscard]] bool IsRegularGift(const QString &collection);
[[nodiscard]] bool IsFakeCollection(const QString &collection);
[[nodiscard]] bool IsVirtualCollection(const QString &collection);
[[nodiscard]] CollectionGroup CollectionGroupOf(const QString &collection);
[[nodiscard]] bool IsLegacyTitle(const QString &title);
[[nodiscard]] QString CollectionBase(const QString &collection);
[[nodiscard]] QString RegularSource(const QString &collection);
[[nodiscard]] QString RegularCollection(
	const QString &collection,
	const QString &source);
[[nodiscard]] QString CollectionTitle(const QString &collection);
[[nodiscard]] QString AssetCollection(
	const QString &collection,
	const Attribute &attribute);

void RequestGifts(
	Fn<void(std::vector<QString>)> done,
	Fn<void()> fail);
void RequestIds(
	Fn<void(base::flat_map<uint64, QString>)> done,
	Fn<void()> fail);
void RequestParts(
	const QString &gift,
	Fn<void(Parts)> done,
	Fn<void()> fail);
struct ImportedModel {
	QString key;
	QString error;
};

[[nodiscard]] bool IsOriginalModel(const QString &key);
[[nodiscard]] bool IsCustomModel(const QString &key);
[[nodiscard]] ImportedModel ImportModel(const QString &path);
void RemoveModel(const QString &key);
void SyncCustomModels(std::vector<Attribute> &models);
[[nodiscard]] QString ModelTitle(const QString &key);
[[nodiscard]] int FindModel(
	const std::vector<Attribute> &models,
	const QString &key);
[[nodiscard]] int DefaultModel(const std::vector<Attribute> &models);

void RequestModel(
	const QString &gift,
	const Attribute &model,
	Fn<void(QByteArray)> done,
	Fn<void()> fail);
void RequestSymbol(
	const QString &gift,
	const Attribute &symbol,
	Fn<void(QByteArray)> done,
	Fn<void()> fail);

[[nodiscard]] QImage LookupPreview(
	PreviewKind kind,
	const QString &gift,
	const QString &name);
void RequestPreview(
	PreviewKind kind,
	const QString &gift,
	const QString &name,
	Fn<void()> ready);

} // namespace Tele::GiftStudio

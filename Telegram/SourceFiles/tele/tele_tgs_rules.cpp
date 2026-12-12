#include "tele/tele_tgs_rules.h"

#include "tele/tele_lowercase.h"
#include "tele/tele_translations.h"
#include "ui/image/image_prepare.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

namespace Tele {
namespace {

constexpr auto kMaxDepth = 256;
constexpr auto kGzipTops20 = 10;
constexpr auto kGzipUnix = 3;
constexpr auto kGzipHeaderCrc = 0x02;

struct Found {
	int expressions = 0;
	int masks = 0;
	int mattes = 0;
	int effects = 0;
	int images = 0;
	int solids = 0;
	int texts = 0;
	int threeD = 0;
	int autoOrient = 0;
	int timeRemap = 0;
	int timeStretch = 0;
	int stars = 0;
	int repeaters = 0;
};

[[nodiscard]] bool Truthy(const QJsonValue &value) {
	return value.isBool() ? value.toBool() : (value.toDouble() != 0.);
}

void WalkShapes(const QJsonValue &value, Found &found, int depth) {
	if (depth > kMaxDepth) {
		return;
	} else if (value.isArray()) {
		for (const auto &item : value.toArray()) {
			WalkShapes(item, found, depth + 1);
		}
		return;
	} else if (!value.isObject()) {
		return;
	}
	const auto object = value.toObject();
	const auto type = object.value(u"ty"_q).toString();
	if (type == u"sr"_q) {
		++found.stars;
	} else if (type == u"rp"_q) {
		++found.repeaters;
	}
	if (object.value(u"x"_q).isString()) {
		++found.expressions;
	}
	for (auto i = object.begin(); i != object.end(); ++i) {
		if (i.value().isObject() || i.value().isArray()) {
			WalkShapes(i.value(), found, depth + 1);
		}
	}
}

void WalkLayers(const QJsonArray &layers, Found &found) {
	for (const auto &value : layers) {
		const auto layer = value.toObject();
		const auto type = layer.value(u"ty"_q).toInt(-1);
		if (type == 1) {
			++found.solids;
		} else if (type == 2) {
			++found.images;
		} else if (type == 5) {
			++found.texts;
		}
		if (Truthy(layer.value(u"ddd"_q))) {
			++found.threeD;
		}
		if (Truthy(layer.value(u"ao"_q))) {
			++found.autoOrient;
		}
		if (Truthy(layer.value(u"hasMask"_q))
			|| !layer.value(u"masksProperties"_q).toArray().isEmpty()) {
			++found.masks;
		}
		if (Truthy(layer.value(u"tt"_q)) || Truthy(layer.value(u"td"_q))) {
			++found.mattes;
		}
		if (!layer.value(u"ef"_q).toArray().isEmpty()) {
			++found.effects;
		}
		if (layer.contains(u"tm"_q)) {
			++found.timeRemap;
		}
		if (layer.contains(u"sr"_q) && layer.value(u"sr"_q).toDouble() != 1.) {
			++found.timeStretch;
		}
		WalkShapes(layer.value(u"ks"_q), found, 0);
		WalkShapes(layer.value(u"shapes"_q), found, 0);
	}
}

} // namespace

TgsReport CheckTgsSticker(const QByteArray &file) {
	auto result = TgsReport();
	if (file.size() > kTgsMaxBytes) {
		result.errors.push_back(Lower(u"it's %1 KB, over 64 KB"_q).arg(
			QString::number(file.size() / 1024., 'f', 1)));
	}
	const auto gzipped = (file.size() > 2)
		&& (uchar(file[0]) == 0x1F)
		&& (uchar(file[1]) == 0x8B);
	if (!gzipped) {
		result.errors.push_back(Lower(u"it isn't gzip-compressed"_q));
		return result;
	}
	if (file.size() > 9 && uchar(file[9]) == kGzipTops20) {
		result.errors.push_back(
			Lower(u"its gzip header names TOPS-20 as the OS, which Telegram "
				"rejects"_q));
	}
	auto error = QJsonParseError();
	const auto document = QJsonDocument::fromJson(
		Images::UnpackGzip(file),
		&error);
	if (error.error != QJsonParseError::NoError || !document.isObject()) {
		result.errors.push_back(Lower(u"it isn't valid Lottie JSON"_q));
		return result;
	}
	const auto root = document.object();
	const auto rate = root.value(u"fr"_q).toDouble();
	const auto width = root.value(u"w"_q).toDouble();
	const auto height = root.value(u"h"_q).toDouble();
	const auto frames = root.value(u"op"_q).toDouble()
		- root.value(u"ip"_q).toDouble();
	if (rate != 60. && rate != 30.) {
		result.errors.push_back(
			Lower(u"it runs at %1 fps, not 60"_q).arg(rate));
	}
	if (width != kTgsSide || height != kTgsSide) {
		result.errors.push_back(
			Lower(u"it's %1 \u00D7 %2, not 512 \u00D7 512"_q)
				.arg(width)
				.arg(height));
	}
	if (frames <= 0. || frames > kTgsMaxFrames) {
		const auto count = std::isfinite(frames)
			? int64(std::clamp(frames, -1e9, 1e9))
			: int64(0);
		result.errors.push_back(Lower(Plural(
			u"it's %1 frame long, more than 3 seconds"_q,
			u"it's %1 frames long, more than 3 seconds"_q,
			count)).arg(frames));
	}
	if (root.value(u"tgs"_q).toInt() != 1) {
		result.warnings.push_back(Lower(u"no \"tgs\": 1 key"_q));
	}
	auto found = Found();
	if (Truthy(root.value(u"ddd"_q))) {
		++found.threeD;
	}
	WalkLayers(root.value(u"layers"_q).toArray(), found);
	for (const auto &value : root.value(u"assets"_q).toArray()) {
		const auto asset = value.toObject();
		if (asset.contains(u"p"_q) && !asset.contains(u"layers"_q)) {
			++found.images;
		}
		WalkLayers(asset.value(u"layers"_q).toArray(), found);
	}
	const auto warn = [&](
			int count,
			const QString &one,
			const QString &other) {
		if (count) {
			result.warnings.push_back(
				Lower(Plural(one, other, count)).arg(count));
		}
	};
	warn(found.expressions, u"%1 expression"_q, u"%1 expressions"_q);
	warn(found.masks, u"%1 masked layer"_q, u"%1 masked layers"_q);
	warn(found.mattes, u"%1 track matte"_q, u"%1 track mattes"_q);
	warn(found.effects, u"%1 layer effect"_q, u"%1 layer effects"_q);
	warn(found.images, u"%1 image"_q, u"%1 images"_q);
	warn(found.solids, u"%1 solid layer"_q, u"%1 solid layers"_q);
	warn(found.texts, u"%1 text layer"_q, u"%1 text layers"_q);
	warn(found.threeD, u"%1 3D layer"_q, u"%1 3D layers"_q);
	warn(
		found.autoOrient,
		u"%1 auto-oriented layer"_q,
		u"%1 auto-oriented layers"_q);
	warn(found.timeRemap, u"%1 time remap"_q, u"%1 time remaps"_q);
	warn(found.timeStretch, u"%1 time stretch"_q, u"%1 time stretches"_q);
	warn(found.stars, u"%1 star shape"_q, u"%1 star shapes"_q);
	warn(found.repeaters, u"%1 repeater"_q, u"%1 repeaters"_q);
	return result;
}

bool PassesTgsServerChecks(const QByteArray &file) {
	return CheckTgsSticker(file).errors.isEmpty();
}

bool RepairTgsHeader(QByteArray &file) {
	if (file.size() <= 9
		|| uchar(file[0]) != 0x1F
		|| uchar(file[1]) != 0x8B
		|| (uchar(file[3]) & kGzipHeaderCrc)
		|| uchar(file[9]) != kGzipTops20) {
		return false;
	}
	file[9] = char(kGzipUnix);
	return true;
}

} // namespace Tele

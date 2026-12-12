#include "tele/tele_gift_studio_export.h"

#include "lottie/details/lottie_instance.h"
#include "lottie/lottie_common.h"
#include "tele/tele_gift_studio_sticker.h"
#include "tele/tele_gift_studio_video.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_translations.h"
#include "ui/image/image_prepare.h"

#include <QtCore/QBuffer>
#include <QtCore/QCryptographicHash>
#include <QtGui/QPainterPath>
#include <QtGui/QImageReader>

#include <zlib.h>

namespace Tele::GiftStudio {
namespace {

constexpr auto kMaxMacroblocks = 36864;
constexpr auto kMacroblock = 16;
constexpr auto kCheckSide = 256;

constexpr auto kMaxDepth = 256;
constexpr auto kColors = 255;
constexpr auto kTransparent = 255;
constexpr auto kBins = 32 * 32 * 32;
constexpr auto kHistogramPixels = 24. * 1024 * 1024;

struct Json {
	enum class Type : uchar {
		Scalar,
		Array,
		Object,
	};

	Type type = Type::Scalar;
	QByteArray raw;
	std::vector<Json> items;
	std::vector<std::pair<QByteArray, Json>> fields;

	[[nodiscard]] Json *find(const QByteArray &key) {
		for (auto &[name, value] : fields) {
			if (name == key) {
				return &value;
			}
		}
		return nullptr;
	}
	[[nodiscard]] const Json *find(const QByteArray &key) const {
		return const_cast<Json*>(this)->find(key);
	}
	void set(const QByteArray &key, Json value) {
		if (const auto existing = find(key)) {
			*existing = std::move(value);
		} else {
			fields.emplace_back(key, std::move(value));
		}
	}
	void remove(const QByteArray &key) {
		fields.erase(ranges::remove(fields, key, [](const auto &pair) {
			return pair.first;
		}), end(fields));
	}
	[[nodiscard]] QByteArray text() const {
		return (raw.size() >= 2 && raw.startsWith('"'))
			? raw.mid(1, raw.size() - 2)
			: raw;
	}
	[[nodiscard]] double number(double fallback) const {
		auto ok = false;
		const auto result = raw.toDouble(&ok);
		return ok ? result : fallback;
	}
};

class JsonParser final {
public:
	explicit JsonParser(const QByteArray &data) : _data(data) {
	}

	[[nodiscard]] std::optional<Json> parse() {
		auto result = Json();
		if (!value(result, 0)) {
			return std::nullopt;
		}
		skip();
		return (_index == _data.size())
			? std::make_optional(std::move(result))
			: std::nullopt;
	}

private:
	[[nodiscard]] bool atEnd() const {
		return _index >= _data.size();
	}
	[[nodiscard]] char current() const {
		return _data[_index];
	}
	void skip() {
		while (!atEnd()) {
			const auto ch = current();
			if (ch != ' ' && ch != '\n' && ch != '\r' && ch != '\t') {
				break;
			}
			++_index;
		}
	}
	[[nodiscard]] bool string(QByteArray &raw) {
		if (atEnd() || current() != '"') {
			return false;
		}
		const auto start = _index++;
		while (!atEnd()) {
			const auto ch = _data[_index++];
			if (ch == '\\') {
				++_index;
			} else if (ch == '"') {
				raw = _data.mid(start, _index - start);
				return true;
			}
		}
		return false;
	}
	[[nodiscard]] bool scalar(QByteArray &raw) {
		const auto start = _index;
		while (!atEnd()) {
			const auto ch = current();
			if ((ch >= '0' && ch <= '9')
				|| (ch >= 'a' && ch <= 'z')
				|| ch == '-'
				|| ch == '+'
				|| ch == '.'
				|| ch == 'E') {
				++_index;
			} else {
				break;
			}
		}
		raw = _data.mid(start, _index - start);
		return !raw.isEmpty();
	}
	[[nodiscard]] bool separator(char closing, bool &closed) {
		skip();
		if (atEnd()) {
			return false;
		} else if (current() == ',') {
			++_index;
			return true;
		} else if (current() == closing) {
			++_index;
			closed = true;
			return true;
		}
		return false;
	}
	[[nodiscard]] bool value(Json &result, int depth) {
		skip();
		if (atEnd() || depth > kMaxDepth) {
			return false;
		}
		const auto ch = current();
		if (ch == '"') {
			return string(result.raw);
		} else if (ch != '{' && ch != '[') {
			return scalar(result.raw);
		}
		const auto object = (ch == '{');
		const auto closing = object ? '}' : ']';
		result.type = object ? Json::Type::Object : Json::Type::Array;
		++_index;
		skip();
		if (!atEnd() && current() == closing) {
			++_index;
			return true;
		}
		for (auto closed = false; !closed;) {
			auto item = Json();
			if (object) {
				skip();
				auto key = QByteArray();
				if (!string(key)) {
					return false;
				}
				skip();
				if (atEnd() || current() != ':') {
					return false;
				}
				++_index;
				if (!value(item, depth + 1)) {
					return false;
				}
				result.fields.emplace_back(
					key.mid(1, key.size() - 2),
					std::move(item));
			} else {
				if (!value(item, depth + 1)) {
					return false;
				}
				result.items.push_back(std::move(item));
			}
			if (!separator(closing, closed)) {
				return false;
			}
		}
		return true;
	}

	const QByteArray &_data;
	int _index = 0;

};

[[nodiscard]] QByteArray RoundNumber(const QByteArray &raw, int decimals) {
	if (decimals < 0
		|| raw.isEmpty()
		|| raw.startsWith('"')
		|| (raw.indexOf('.') < 0 && raw.indexOf('e') < 0
			&& raw.indexOf('E') < 0)) {
		return raw;
	}
	auto ok = false;
	const auto value = raw.toDouble(&ok);
	if (!ok) {
		return raw;
	}
	auto result = QByteArray::number(value, 'f', decimals);
	if (result.indexOf('.') >= 0) {
		while (result.endsWith('0')) {
			result.chop(1);
		}
		if (result.endsWith('.')) {
			result.chop(1);
		}
	}
	if (result == "-0") {
		result = "0";
	}
	return result;
}

void WriteJson(QByteArray &out, const Json &value, int decimals = -1) {
	switch (value.type) {
	case Json::Type::Scalar:
		out.append(RoundNumber(value.raw, decimals));
		return;
	case Json::Type::Array:
		out.append('[');
		for (auto i = 0; i != int(value.items.size()); ++i) {
			if (i) {
				out.append(',');
			}
			WriteJson(out, value.items[i], decimals);
		}
		out.append(']');
		return;
	case Json::Type::Object:
		out.append('{');
		for (auto i = 0; i != int(value.fields.size()); ++i) {
			if (i) {
				out.append(',');
			}
			out.append('"').append(value.fields[i].first).append("\":");
			WriteJson(out, value.fields[i].second, decimals);
		}
		out.append('}');
		return;
	}
}

[[nodiscard]] Json JsonString(const QByteArray &text) {
	auto result = Json();
	result.raw = '"' + text + '"';
	return result;
}

[[nodiscard]] Json JsonNumber(double value) {
	auto result = Json();
	result.raw = QByteArray::number(value, 'g', 12);
	return result;
}

[[nodiscard]] Json JsonArray(std::vector<Json> items) {
	auto result = Json();
	result.type = Json::Type::Array;
	result.items = std::move(items);
	return result;
}

[[nodiscard]] Json JsonNumbers(std::initializer_list<double> values) {
	auto items = std::vector<Json>();
	items.reserve(values.size());
	for (const auto value : values) {
		items.push_back(JsonNumber(value));
	}
	return JsonArray(std::move(items));
}

[[nodiscard]] Json JsonObject(
		std::vector<std::pair<QByteArray, Json>> fields) {
	auto result = Json();
	result.type = Json::Type::Object;
	result.fields = std::move(fields);
	return result;
}

[[nodiscard]] Json JsonStatic(Json value) {
	return JsonObject({
		{ "a", JsonNumber(0) },
		{ "k", std::move(value) },
	});
}

[[nodiscard]] Json TakeArray(Json &object, const QByteArray &key) {
	const auto found = object.find(key);
	return (found && found->type == Json::Type::Array)
		? std::move(*found)
		: JsonArray({});
}

void PrefixLayers(Json &layers, const QByteArray &prefix) {
	for (auto &layer : layers.items) {
		if (const auto ref = layer.find("refId")) {
			*ref = JsonString(prefix + ref->text());
		}
	}
}

void PrefixAssets(Json &assets, const QByteArray &prefix) {
	for (auto &asset : assets.items) {
		if (const auto id = asset.find("id")) {
			*id = JsonString(prefix + id->text());
		}
		if (const auto layers = asset.find("layers")) {
			PrefixLayers(*layers, prefix);
		}
	}
}

void TintJson(Json &value, const Json &color, int depth = 0) {
	if (depth > kMaxDepth) {
		return;
	}
	for (auto &item : value.items) {
		TintJson(item, color, depth + 1);
	}
	for (auto &[key, field] : value.fields) {
		TintJson(field, color, depth + 1);
	}
	const auto type = value.find("ty");
	if (!type) {
		return;
	}
	const auto kind = type->text();
	const auto fill = (kind == "fl" || kind == "gf");
	const auto stroke = (kind == "st" || kind == "gs");
	if (!fill && !stroke) {
		return;
	}
	if (kind == "gf" || kind == "gs") {
		*type = JsonString(fill ? "fl" : "st");
		for (const auto key : { "g", "s", "e", "t", "h", "a" }) {
			value.remove(key);
		}
	}
	value.set("c", color);
}

struct Histogram {
	std::vector<uint64> count = std::vector<uint64>(kBins);
	std::vector<uint64> red = std::vector<uint64>(kBins);
	std::vector<uint64> green = std::vector<uint64>(kBins);
	std::vector<uint64> blue = std::vector<uint64>(kBins);
};

[[nodiscard]] int Bin(int r, int g, int b) {
	return ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3);
}

[[nodiscard]] uint32 Straight(uint32 pixel) {
	const auto alpha = pixel >> 24;
	return (alpha == 0xFF || !alpha) ? pixel : qUnpremultiply(pixel);
}

[[nodiscard]] bool Hidden(const QImage &base, int x, int y) {
	return (reinterpret_cast<const uint32*>(base.constScanLine(y))[x] >> 24)
		< 0x80;
}

void Accumulate(
		Histogram &histogram,
		const QImage &base,
		const QImage &image,
		QPoint origin,
		QRect rect,
		QRect skip,
		int stride,
		uint64 weight) {
	for (auto y = rect.y(); y < rect.y() + rect.height(); y += stride) {
		const auto line = reinterpret_cast<const uint32*>(
			image.constScanLine(y - origin.y()));
		for (auto x = rect.x(); x < rect.x() + rect.width(); x += stride) {
			if (skip.contains(x, y) || Hidden(base, x, y)) {
				continue;
			}
			const auto pixel = Straight(line[x - origin.x()]);
			const auto r = int((pixel >> 16) & 0xFF);
			const auto g = int((pixel >> 8) & 0xFF);
			const auto b = int(pixel & 0xFF);
			const auto bin = Bin(r, g, b);
			histogram.count[bin] += weight;
			histogram.red[bin] += r * weight;
			histogram.green[bin] += g * weight;
			histogram.blue[bin] += b * weight;
		}
	}
}

struct ColorBox {
	std::vector<int> bins;
	uint64 weight = 0;
	std::array<int, 3> low = {};
	std::array<int, 3> high = {};
};

[[nodiscard]] int BinChannel(int bin, int channel) {
	return (bin >> (10 - 5 * channel)) & 0x1F;
}

void MeasureBox(ColorBox &box, const Histogram &histogram) {
	box.weight = 0;
	box.low = { 31, 31, 31 };
	box.high = { 0, 0, 0 };
	for (const auto bin : box.bins) {
		box.weight += histogram.count[bin];
		for (auto channel = 0; channel != 3; ++channel) {
			const auto value = BinChannel(bin, channel);
			box.low[channel] = std::min(box.low[channel], value);
			box.high[channel] = std::max(box.high[channel], value);
		}
	}
}

[[nodiscard]] std::vector<std::array<uchar, 3>> MedianCut(
		const Histogram &histogram) {
	auto all = ColorBox();
	for (auto bin = 0; bin != kBins; ++bin) {
		if (histogram.count[bin]) {
			all.bins.push_back(bin);
		}
	}
	MeasureBox(all, histogram);
	auto boxes = std::vector<ColorBox>();
	boxes.push_back(std::move(all));
	while (int(boxes.size()) < kColors) {
		auto best = -1;
		auto bestScore = 0.;
		for (auto i = 0; i != int(boxes.size()); ++i) {
			const auto &box = boxes[i];
			if (box.bins.size() < 2) {
				continue;
			}
			auto range = 0;
			for (auto channel = 0; channel != 3; ++channel) {
				range = std::max(range, box.high[channel] - box.low[channel]);
			}
			const auto score = double(box.weight) * (range + 1);
			if (best < 0 || score > bestScore) {
				best = i;
				bestScore = score;
			}
		}
		if (best < 0) {
			break;
		}
		auto &box = boxes[best];
		auto channel = 0;
		for (auto i = 1; i != 3; ++i) {
			if (box.high[i] - box.low[i]
				> box.high[channel] - box.low[channel]) {
				channel = i;
			}
		}
		ranges::sort(box.bins, ranges::less(), [&](int bin) {
			return BinChannel(bin, channel);
		});
		auto accumulated = uint64(0);
		auto split = 1;
		for (; split < int(box.bins.size()) - 1; ++split) {
			accumulated += histogram.count[box.bins[split - 1]];
			if (accumulated * 2 >= box.weight) {
				break;
			}
		}
		auto second = ColorBox();
		second.bins.assign(box.bins.begin() + split, box.bins.end());
		box.bins.resize(split);
		MeasureBox(box, histogram);
		MeasureBox(second, histogram);
		boxes.push_back(std::move(second));
	}
	auto result = std::vector<std::array<uchar, 3>>();
	result.reserve(boxes.size());
	for (const auto &box : boxes) {
		auto red = uint64(0);
		auto green = uint64(0);
		auto blue = uint64(0);
		for (const auto bin : box.bins) {
			red += histogram.red[bin];
			green += histogram.green[bin];
			blue += histogram.blue[bin];
		}
		const auto weight = std::max(box.weight, uint64(1));
		result.push_back({
			uchar((red + weight / 2) / weight),
			uchar((green + weight / 2) / weight),
			uchar((blue + weight / 2) / weight),
		});
	}
	if (result.empty()) {
		result.push_back({ 0, 0, 0 });
	}
	return result;
}

class ColorMapper final {
public:
	explicit ColorMapper(std::vector<std::array<uchar, 3>> palette)
	: _palette(std::move(palette))
	, _lookup(kBins, -1) {
	}

	[[nodiscard]] uchar map(uint32 premultiplied, int x, int y) {
		const auto pixel = Straight(premultiplied);
		static constexpr auto kBayer = std::array<int, 64>{
			0, 32, 8, 40, 2, 34, 10, 42,
			48, 16, 56, 24, 50, 18, 58, 26,
			12, 44, 4, 36, 14, 46, 6, 38,
			60, 28, 52, 20, 62, 30, 54, 22,
			3, 35, 11, 43, 1, 33, 9, 41,
			51, 19, 59, 27, 49, 17, 57, 25,
			15, 47, 7, 39, 13, 45, 5, 37,
			63, 31, 55, 23, 61, 29, 53, 21,
		};
		const auto shift = kBayer[((y & 7) << 3) | (x & 7)] / 8 - 4;
		const auto r = std::clamp(int((pixel >> 16) & 0xFF) + shift, 0, 255);
		const auto g = std::clamp(int((pixel >> 8) & 0xFF) + shift, 0, 255);
		const auto b = std::clamp(int(pixel & 0xFF) + shift, 0, 255);
		const auto bin = Bin(r, g, b);
		auto &cached = _lookup[bin];
		if (cached < 0) {
			cached = nearest(bin);
		}
		return uchar(cached);
	}

	[[nodiscard]] const std::vector<std::array<uchar, 3>> &palette() const {
		return _palette;
	}

private:
	[[nodiscard]] int nearest(int bin) const {
		const auto r = (BinChannel(bin, 0) << 3) | 4;
		const auto g = (BinChannel(bin, 1) << 3) | 4;
		const auto b = (BinChannel(bin, 2) << 3) | 4;
		auto result = 0;
		auto distance = std::numeric_limits<int>::max();
		for (auto i = 0; i != int(_palette.size()); ++i) {
			const auto &color = _palette[i];
			const auto dr = r - color[0];
			const auto dg = g - color[1];
			const auto db = b - color[2];
			const auto current = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
			if (current < distance) {
				distance = current;
				result = i;
			}
		}
		return result;
	}

	std::vector<std::array<uchar, 3>> _palette;
	std::vector<int16> _lookup;

};

void AppendShort(QByteArray &out, int value) {
	out.append(char(value & 0xFF));
	out.append(char((value >> 8) & 0xFF));
}

void AppendLzw(QByteArray &out, const uchar *data, int count) {
	constexpr auto kMinCodeSize = 8;
	constexpr auto kMaxBits = 12;
	constexpr auto kMaxCode = 1 << kMaxBits;
	constexpr auto kHashSize = 5003;
	const auto clearCode = 1 << kMinCodeSize;
	const auto endCode = clearCode + 1;

	auto packed = QByteArray();
	packed.reserve(count);
	auto accumulator = uint32(0);
	auto bits = 0;
	auto codeSize = kMinCodeSize + 1;
	auto maxCode = (1 << codeSize) - 1;
	auto freeCode = clearCode + 2;
	auto clearFlag = false;
	auto keys = std::vector<int32>(kHashSize, -1);
	auto codes = std::vector<int32>(kHashSize, 0);
	auto hashShift = 0;
	for (auto size = kHashSize; size < 65536; size *= 2) {
		++hashShift;
	}
	hashShift = 8 - hashShift;

	const auto output = [&](int code) {
		accumulator |= uint32(code) << bits;
		bits += codeSize;
		while (bits >= 8) {
			packed.append(char(accumulator & 0xFF));
			accumulator >>= 8;
			bits -= 8;
		}
		if (freeCode > maxCode || clearFlag) {
			if (clearFlag) {
				codeSize = kMinCodeSize + 1;
				maxCode = (1 << codeSize) - 1;
				clearFlag = false;
			} else {
				++codeSize;
				maxCode = (codeSize == kMaxBits)
					? kMaxCode
					: ((1 << codeSize) - 1);
			}
		}
	};

	output(clearCode);
	if (count > 0) {
		auto prefix = int(data[0]);
		for (auto index = 1; index < count; ++index) {
			const auto symbol = int(data[index]);
			const auto key = (symbol << kMaxBits) + prefix;
			auto slot = (symbol << hashShift) ^ prefix;
			if (keys[slot] == key) {
				prefix = codes[slot];
				continue;
			}
			auto found = false;
			if (keys[slot] >= 0) {
				const auto step = slot ? (kHashSize - slot) : 1;
				do {
					slot -= step;
					if (slot < 0) {
						slot += kHashSize;
					}
					if (keys[slot] == key) {
						found = true;
						break;
					}
				} while (keys[slot] >= 0);
			}
			if (found) {
				prefix = codes[slot];
				continue;
			}
			output(prefix);
			prefix = symbol;
			if (freeCode < kMaxCode) {
				codes[slot] = freeCode++;
				keys[slot] = key;
			} else {
				ranges::fill(keys, -1);
				freeCode = clearCode + 2;
				clearFlag = true;
				output(clearCode);
			}
		}
		output(prefix);
	}
	output(endCode);
	if (bits > 0) {
		packed.append(char(accumulator & 0xFF));
	}

	out.append(char(kMinCodeSize));
	for (auto offset = 0; offset < packed.size(); offset += 255) {
		const auto size = std::min(255, int(packed.size()) - offset);
		out.append(char(size));
		out.append(packed.constData() + offset, size);
	}
	out.append(char(0));
}

void AppendGifHeader(
		QByteArray &out,
		QSize size,
		const std::vector<std::array<uchar, 3>> &palette) {
	out.append("GIF89a");
	AppendShort(out, size.width());
	AppendShort(out, size.height());
	out.append(char(0xF7));
	out.append(char(0));
	out.append(char(0));
	for (auto i = 0; i != 256; ++i) {
		const auto color = (i < int(palette.size()))
			? palette[i]
			: std::array<uchar, 3>{ 0, 0, 0 };
		out.append(char(color[0]));
		out.append(char(color[1]));
		out.append(char(color[2]));
	}
	out.append(char(0x21));
	out.append(char(0xFF));
	out.append(char(0x0B));
	out.append("NETSCAPE2.0");
	out.append(char(0x03));
	out.append(char(0x01));
	AppendShort(out, 0);
	out.append(char(0));
}

void AppendGifFrame(
		QByteArray &out,
		QRect rect,
		const uchar *indices,
		int delay,
		bool transparent) {
	out.append(char(0x21));
	out.append(char(0xF9));
	out.append(char(0x04));
	out.append(char((1 << 2) | (transparent ? 1 : 0)));
	AppendShort(out, delay);
	out.append(char(transparent ? kTransparent : 0));
	out.append(char(0));
	out.append(char(0x2C));
	AppendShort(out, rect.x());
	AppendShort(out, rect.y());
	AppendShort(out, rect.width());
	AppendShort(out, rect.height());
	out.append(char(0));
	AppendLzw(out, indices, rect.width() * rect.height());
}

[[nodiscard]] QByteArray EncodeGifFrames(
		const QImage &base,
		QRect area,
		int count,
		Fn<QImage(int)> frame,
		const std::vector<int> &delays,
		Fn<bool()> alive) {
	const auto size = base.size();
	if (count <= 0
		|| int(delays.size()) != count
		|| size.isEmpty()
		|| area.isEmpty()
		|| !QRect(QPoint(), size).contains(area)) {
		return QByteArray();
	}
	const auto pixels = float64(area.width()) * area.height() * count
		+ float64(size.width()) * size.height();
	const auto stride = std::max(
		int(std::sqrt(pixels / kHistogramPixels)),
		1);
	auto histogram = Histogram();
	Accumulate(
		histogram,
		base,
		base,
		QPoint(),
		QRect(QPoint(), size),
		area,
		stride,
		uint64(count));
	for (auto index = 0; index != count; ++index) {
		const auto image = frame(index);
		if (image.size() != area.size()
			|| (alive && !alive())) {
			return QByteArray();
		}
		Accumulate(
			histogram,
			base,
			image,
			area.topLeft(),
			area,
			QRect(),
			stride,
			1);
	}
	auto mapper = ColorMapper(MedianCut(histogram));

	auto hidden = false;
	auto canvas = std::vector<uchar>(size.width() * size.height());
	for (auto y = 0; y != size.height(); ++y) {
		const auto line = reinterpret_cast<const uint32*>(
			base.constScanLine(y));
		for (auto x = 0; x != size.width(); ++x) {
			const auto transparent = ((line[x] >> 24) < 0x80);
			hidden |= transparent;
			canvas[y * size.width() + x] = transparent
				? uchar(kTransparent)
				: mapper.map(line[x], x, y);
		}
	}
	auto result = QByteArray();
	AppendGifHeader(result, size, mapper.palette());
	auto changed = std::vector<uchar>(area.width() * area.height());
	for (auto index = 0; index != count; ++index) {
		const auto image = frame(index);
		if (image.size() != area.size()) {
			return QByteArray();
		}
		auto left = area.width();
		auto top = area.height();
		auto right = -1;
		auto bottom = -1;
		for (auto y = 0; y != area.height(); ++y) {
			const auto line = reinterpret_cast<const uint32*>(
				image.constScanLine(y));
			for (auto x = 0; x != area.width(); ++x) {
				const auto cx = area.x() + x;
				const auto cy = area.y() + y;
				const auto value = Hidden(base, cx, cy)
					? uchar(kTransparent)
					: mapper.map(line[x], cx, cy);
				const auto offset = y * area.width() + x;
				auto &old = canvas[cy * size.width() + cx];
				if (index && old == value) {
					changed[offset] = kTransparent;
				} else {
					changed[offset] = value;
					left = std::min(left, x);
					top = std::min(top, y);
					right = std::max(right, x);
					bottom = std::max(bottom, y);
				}
				old = value;
			}
		}
		const auto delay = delays[index];
		if (!index) {
			AppendGifFrame(
				result,
				QRect(QPoint(), size),
				canvas.data(),
				delay,
				hidden);
		} else if (right < 0) {
			const auto pixel = uchar(kTransparent);
			AppendGifFrame(result, QRect(0, 0, 1, 1), &pixel, delay, true);
		} else {
			const auto rect = QRect(
				left,
				top,
				right - left + 1,
				bottom - top + 1);
			auto cropped = std::vector<uchar>(rect.width() * rect.height());
			for (auto y = 0; y != rect.height(); ++y) {
				memcpy(
					cropped.data() + y * rect.width(),
					changed.data() + (rect.y() + y) * area.width() + rect.x(),
					rect.width());
			}
			AppendGifFrame(
				result,
				rect.translated(area.topLeft()),
				cropped.data(),
				delay,
				true);
		}
		if (alive && !alive()) {
			return QByteArray();
		}
	}
	result.append(char(0x3B));
	return result;
}


struct TgsPoint {
	double x = 0.;
	double y = 0.;
	double side = 0.;
	double opacity = 1.;
};

struct TgsShape {
	QPainterPath path;
	QColor color;
};

struct TgsTiming {
	double scale = 1.;
	double from = 0.;
	double length = 0.;
	double pivot = 0.;
	bool retime = false;
	bool pingPong = false;
};

struct TgsGeometry {
	double width = 512.;
	double height = 512.;
	QPointF modelCenter;
	double modelSide = 0.;
	bool background = true;
	bool linear = false;
	QColor first;
	QColor second;
	QPointF gradientCenter;
	double gradientRadius = 0.;
	QPointF gradientFrom;
	QPointF gradientTill;
	QRectF content;
	double radius = 0.;
	double rate = 0.;
	int frames = 0;
	TgsTiming timing;
	int decimals = -1;
	int textDecimals = 1;
	std::vector<TgsPoint> points;
	std::vector<TgsShape> overlay;
};

[[nodiscard]] Json JsonColor(const QColor &color) {
	return JsonNumbers({ color.redF(), color.greenF(), color.blueF(), 1. });
}

[[nodiscard]] Json JsonTransform(
		QPointF position,
		QPointF anchor,
		double scale,
		double opacity) {
	return JsonObject({
		{ "o", JsonStatic(JsonNumber(opacity * 100.)) },
		{ "r", JsonStatic(JsonNumber(0.)) },
		{ "p", JsonStatic(JsonNumbers({ position.x(), position.y(), 0. })) },
		{ "a", JsonStatic(JsonNumbers({ anchor.x(), anchor.y(), 0. })) },
		{ "s", JsonStatic(JsonNumbers({ scale * 100., scale * 100., 100. })) },
	});
}

[[nodiscard]] Json PrecompLayer(
		int index,
		const QByteArray &name,
		const QByteArray &ref,
		QSizeF size,
		Json transform,
		double in,
		double out,
		double start) {
	return JsonObject({
		{ "ddd", JsonNumber(0.) },
		{ "ind", JsonNumber(index) },
		{ "ty", JsonNumber(0.) },
		{ "nm", JsonString(name) },
		{ "refId", JsonString(ref) },
		{ "ks", std::move(transform) },
		{ "w", JsonNumber(size.width()) },
		{ "h", JsonNumber(size.height()) },
		{ "ip", JsonNumber(in) },
		{ "op", JsonNumber(out) },
		{ "st", JsonNumber(start) },
		{ "sr", JsonNumber(1.) },
		{ "ao", JsonNumber(0.) },
		{ "bm", JsonNumber(0.) },
	});
}

[[nodiscard]] Json GroupTransform() {
	return JsonObject({
		{ "ty", JsonString("tr") },
		{ "p", JsonStatic(JsonNumbers({ 0., 0. })) },
		{ "a", JsonStatic(JsonNumbers({ 0., 0. })) },
		{ "s", JsonStatic(JsonNumbers({ 100., 100. })) },
		{ "r", JsonStatic(JsonNumber(0.)) },
		{ "o", JsonStatic(JsonNumber(100.)) },
		{ "sk", JsonStatic(JsonNumber(0.)) },
		{ "sa", JsonStatic(JsonNumber(0.)) },
	});
}

[[nodiscard]] Json ShapeGroup(std::vector<Json> items) {
	items.push_back(GroupTransform());
	return JsonObject({
		{ "ty", JsonString("gr") },
		{ "it", JsonArray(std::move(items)) },
	});
}

[[nodiscard]] Json ShapeLayer(
		int index,
		const QByteArray &name,
		std::vector<Json> groups,
		double in,
		double out) {
	return JsonObject({
		{ "ddd", JsonNumber(0.) },
		{ "ind", JsonNumber(index) },
		{ "ty", JsonNumber(4.) },
		{ "nm", JsonString(name) },
		{ "ks", JsonTransform({}, {}, 1., 1.) },
		{ "ip", JsonNumber(in) },
		{ "op", JsonNumber(out) },
		{ "st", JsonNumber(0.) },
		{ "sr", JsonNumber(1.) },
		{ "ao", JsonNumber(0.) },
		{ "bm", JsonNumber(0.) },
		{ "shapes", JsonArray(std::move(groups)) },
	});
}

[[nodiscard]] Json RectShape(QRectF rect, double radius) {
	const auto center = rect.center();
	return JsonObject({
		{ "ty", JsonString("rc") },
		{ "d", JsonNumber(1.) },
		{ "s", JsonStatic(JsonNumbers({ rect.width(), rect.height() })) },
		{ "p", JsonStatic(JsonNumbers({ center.x(), center.y() })) },
		{ "r", JsonStatic(JsonNumber(radius)) },
	});
}

[[nodiscard]] Json FillShape(const QColor &color) {
	return JsonObject({
		{ "ty", JsonString("fl") },
		{ "c", JsonStatic(JsonColor(color)) },
		{ "o", JsonStatic(JsonNumber(color.alphaF() * 100.)) },
		{ "r", JsonNumber(1.) },
	});
}

[[nodiscard]] Json BackdropLayer(
		int index,
		const TgsGeometry &geometry,
		double in,
		double out) {
	const auto &first = geometry.first;
	const auto &second = geometry.second;
	const auto stops = JsonNumbers({
		0.,
		first.redF(),
		first.greenF(),
		first.blueF(),
		1.,
		second.redF(),
		second.greenF(),
		second.blueF(),
	});
	const auto from = geometry.linear
		? geometry.gradientFrom
		: geometry.gradientCenter;
	const auto till = geometry.linear
		? geometry.gradientTill
		: (geometry.gradientCenter
			+ QPointF(geometry.gradientRadius, 0.));
	const auto gradient = JsonObject({
		{ "ty", JsonString("gf") },
		{ "o", JsonStatic(JsonNumber(100.)) },
		{ "r", JsonNumber(1.) },
		{ "t", JsonNumber(geometry.linear ? 1. : 2.) },
		{ "s", JsonStatic(JsonNumbers({ from.x(), from.y() })) },
		{ "e", JsonStatic(JsonNumbers({ till.x(), till.y() })) },
		{ "h", JsonStatic(JsonNumber(0.)) },
		{ "a", JsonStatic(JsonNumber(0.)) },
		{ "g", JsonObject({
			{ "p", JsonNumber(2.) },
			{ "k", JsonStatic(stops) },
		}) },
	});
	return ShapeLayer(
		index,
		"backdrop",
		{ ShapeGroup({
			RectShape(geometry.content, geometry.radius),
			gradient,
		}) },
		in,
		out);
}

[[nodiscard]] Json JsonBool(bool value) {
	auto result = Json();
	result.raw = value ? "true" : "false";
	return result;
}

[[nodiscard]] Json RoundedNumber(double value, int decimals) {
	const auto factor = std::pow(10., std::max(decimals, 0));
	return JsonNumber(std::round(value * factor) / factor);
}

[[nodiscard]] Json PointsArray(
		const std::vector<QPointF> &points,
		int decimals) {
	auto items = std::vector<Json>();
	items.reserve(points.size());
	for (const auto &point : points) {
		items.push_back(JsonArray({
			RoundedNumber(point.x(), decimals),
			RoundedNumber(point.y(), decimals),
		}));
	}
	return JsonArray(std::move(items));
}

void AppendPathShapes(
		std::vector<Json> &to,
		const QPainterPath &path,
		int decimals) {
	auto vertices = std::vector<QPointF>();
	auto ins = std::vector<QPointF>();
	auto outs = std::vector<QPointF>();
	const auto flush = [&] {
		const auto close = 0.01;
		if (vertices.size() > 1) {
			const auto delta = vertices.back() - vertices.front();
			if (std::abs(delta.x()) < close && std::abs(delta.y()) < close) {
				ins.front() = ins.back();
				vertices.pop_back();
				ins.pop_back();
				outs.pop_back();
			}
		}
		if (vertices.size() > 2) {
			to.push_back(JsonObject({
				{ "ty", JsonString("sh") },
				{ "ks", JsonStatic(JsonObject({
					{ "i", PointsArray(ins, decimals) },
					{ "o", PointsArray(outs, decimals) },
					{ "v", PointsArray(vertices, decimals) },
					{ "c", JsonBool(true) },
				})) },
			}));
		}
		vertices.clear();
		ins.clear();
		outs.clear();
	};
	const auto count = path.elementCount();
	for (auto i = 0; i < count; ++i) {
		const auto element = path.elementAt(i);
		const auto point = QPointF(element.x, element.y);
		if (element.isMoveTo()) {
			flush();
			vertices.push_back(point);
			ins.push_back({});
			outs.push_back({});
		} else if (element.isLineTo()) {
			vertices.push_back(point);
			ins.push_back({});
			outs.push_back({});
		} else if (element.isCurveTo() && i + 2 < count) {
			const auto second = path.elementAt(i + 1);
			const auto end = path.elementAt(i + 2);
			const auto target = QPointF(end.x, end.y);
			if (vertices.empty()) {
				vertices.push_back(point);
				ins.push_back({});
				outs.push_back({});
			}
			outs.back() = point - vertices.back();
			vertices.push_back(target);
			ins.push_back(QPointF(second.x, second.y) - target);
			outs.push_back({});
			i += 2;
		}
	}
	flush();
}

[[nodiscard]] Json OverlayLayer(
		int index,
		const TgsGeometry &geometry,
		double in,
		double out) {
	auto groups = std::vector<Json>();
	for (const auto &shape : geometry.overlay) {
		auto items = std::vector<Json>();
		AppendPathShapes(items, shape.path, geometry.textDecimals);
		if (items.empty()) {
			continue;
		}
		items.push_back(FillShape(shape.color));
		groups.push_back(ShapeGroup(std::move(items)));
	}
	std::reverse(begin(groups), end(groups));
	return ShapeLayer(index, "text", std::move(groups), in, out);
}

void ScaleTimes(Json &node, double scale, int depth = 0) {
	if (depth > kMaxDepth) {
		return;
	}
	if (node.type == Json::Type::Object) {
		if (const auto layers = node.find("layers")) {
			for (auto &layer : layers->items) {
				for (const auto key : { "ip", "op", "st" }) {
					if (const auto value = layer.find(key)) {
						*value = JsonNumber(value->number(0.) * scale);
					}
				}
			}
		}
		if (const auto keys = node.find("k")
			; keys && keys->type == Json::Type::Array) {
			for (auto &key : keys->items) {
				if (key.type == Json::Type::Object) {
					if (const auto time = key.find("t")) {
						*time = JsonNumber(time->number(0.) * scale);
					}
				}
			}
		}
		for (auto &[name, value] : node.fields) {
			ScaleTimes(value, scale, depth + 1);
		}
	} else if (node.type == Json::Type::Array) {
		for (auto &item : node.items) {
			ScaleTimes(item, scale, depth + 1);
		}
	}
}

[[nodiscard]] Json Flipped(const Json &easing) {
	auto result = easing;
	const auto flip = [](Json &value) {
		if (value.type == Json::Type::Scalar) {
			value = JsonNumber(1. - value.number(0.));
		} else {
			for (auto &item : value.items) {
				item = JsonNumber(1. - item.number(0.));
			}
		}
	};
	for (const auto key : { "x", "y" }) {
		if (const auto value = result.find(key)) {
			flip(*value);
		}
	}
	return result;
}

[[nodiscard]] bool IsKeyframes(const Json &keys) {
	return (keys.type == Json::Type::Array)
		&& !keys.items.empty()
		&& ranges::all_of(keys.items, [](const Json &key) {
			return (key.type == Json::Type::Object) && key.find("t");
		});
}

void ReverseKeyframes(Json &keys, double pivot) {
	const auto &old = keys.items;
	const auto n = int(old.size()) - 1;
	const auto value = [&](int index) -> std::optional<Json> {
		if (const auto start = old[index].find("s")) {
			return *start;
		} else if (index > 0) {
			if (const auto end = old[index - 1].find("e")) {
				return *end;
			}
		}
		return std::nullopt;
	};
	auto result = std::vector<Json>();
	result.reserve(old.size());
	for (auto j = 0; j <= n; ++j) {
		const auto m = n - j;
		auto key = JsonObject({
			{ "t", JsonNumber(pivot - old[m].find("t")->number(0.)) },
		});
		if (m > 0) {
			const auto &segment = old[m - 1];
			const auto hold = segment.find("h")
				&& segment.find("h")->number(0.) != 0.;
			const auto start = value(hold ? (m - 1) : m);
			if (start) {
				key.set("s", *start);
			}
			if (hold) {
				key.set("h", JsonNumber(1.));
			} else {
				if (const auto in = segment.find("i")) {
					key.set("o", Flipped(*in));
				}
				if (const auto out = segment.find("o")) {
					key.set("i", Flipped(*out));
				}
				if (const auto ti = segment.find("ti")) {
					key.set("to", *ti);
				}
				if (const auto to = segment.find("to")) {
					key.set("ti", *to);
				}
			}
		} else if (const auto start = value(0)) {
			key.set("s", *start);
		}
		result.push_back(std::move(key));
	}
	keys.items = std::move(result);
}

void ReverseProperties(Json &node, double pivot, int depth = 0) {
	if (depth > kMaxDepth) {
		return;
	}
	if (node.type == Json::Type::Object) {
		if (const auto keys = node.find("k"); keys && IsKeyframes(*keys)) {
			ReverseKeyframes(*keys, pivot);
		}
		for (auto &[name, value] : node.fields) {
			if (name != "k") {
				ReverseProperties(value, pivot, depth + 1);
			}
		}
	} else if (node.type == Json::Type::Array) {
		for (auto &item : node.items) {
			ReverseProperties(item, pivot, depth + 1);
		}
	}
}

void ReverseLayers(
		Json &layers,
		double pivot,
		std::vector<Json> &assets,
		int &counter,
		int depth = 0) {
	if (depth > kMaxDepth) {
		return;
	}
	for (auto &layer : layers.items) {
		const auto number = [&](const char *key, double fallback) {
			const auto found = layer.find(key);
			return found ? found->number(fallback) : fallback;
		};
		const auto start = number("st", 0.);
		const auto in = number("ip", 0.);
		const auto out = number("op", 0.);
		const auto local = pivot - start;
		layer.set("ip", JsonNumber(pivot - std::ceil(out) + 1.));
		layer.set("op", JsonNumber(pivot - std::ceil(in) + 1.));
		layer.set("st", JsonNumber(0.));
		for (auto &[name, value] : layer.fields) {
			ReverseProperties(value, pivot);
		}
		const auto ref = layer.find("refId");
		if (!ref || number("ty", -1.) != 0.) {
			continue;
		}
		const auto id = ref->text();
		const auto i = ranges::find_if(assets, [&](const Json &asset) {
			const auto found = asset.find("id");
			return found && found->text() == id;
		});
		if (i == end(assets)) {
			continue;
		}
		auto copy = *i;
		const auto copyId = id + "_r" + QByteArray::number(++counter);
		copy.set("id", JsonString(copyId));
		if (const auto inner = copy.find("layers")) {
			ReverseLayers(*inner, local, assets, counter, depth + 1);
		}
		assets.push_back(std::move(copy));
		*layer.find("refId") = JsonString(copyId);
	}
}

void Freeze(Json &node, int depth = 0) {
	if (depth > kMaxDepth) {
		return;
	}
	if (node.type == Json::Type::Object) {
		if (const auto keys = node.find("k"); keys && IsKeyframes(*keys)) {
			auto first = keys->items.front().find("s")
				? *keys->items.front().find("s")
				: JsonNumber(0.);
			if (first.type == Json::Type::Array && first.items.size() == 1) {
				first = Json(first.items.front());
			}
			*keys = std::move(first);
			node.set("a", JsonNumber(0.));
		}
		for (auto &[name, value] : node.fields) {
			Freeze(value, depth + 1);
		}
	} else if (node.type == Json::Type::Array) {
		for (auto &item : node.items) {
			Freeze(item, depth + 1);
		}
	}
}

void SpanLayers(Json &node, double out, int depth = 0) {
	if (depth > kMaxDepth) {
		return;
	}
	if (node.type == Json::Type::Object) {
		if (const auto layers = node.find("layers")) {
			for (auto &layer : layers->items) {
				layer.set("ip", JsonNumber(0.));
				layer.set("op", JsonNumber(out));
				layer.set("st", JsonNumber(0.));
			}
		}
		for (auto &[name, value] : node.fields) {
			SpanLayers(value, out, depth + 1);
		}
	} else if (node.type == Json::Type::Array) {
		for (auto &item : node.items) {
			SpanLayers(item, out, depth + 1);
		}
	}
}

constexpr auto kMarkTagBits = 32;
constexpr auto kMarkVersionBits = 4;
constexpr auto kMarkBits = kMarkTagBits + kMarkVersionBits;
constexpr auto kMarkCopies = 3;
constexpr auto kMarkVertices = (kMarkBits * kMarkCopies) / 6;

[[nodiscard]] const std::vector<int> &MarkBits() {
	static const auto result = [] {
		const auto hash = QCryptographicHash::hash(
			QByteArrayLiteral("tele-gift-studio"),
			QCryptographicHash::Sha256);
		auto tag = quint32(0);
		for (auto i = 0; i != 4; ++i) {
			tag = (tag << 8) | uchar(hash[i]);
		}
		const auto version = quint32(1);
		auto bits = std::vector<int>();
		bits.reserve(kMarkBits);
		for (auto i = kMarkTagBits - 1; i >= 0; --i) {
			bits.push_back(int((tag >> i) & 1));
		}
		for (auto i = kMarkVersionBits - 1; i >= 0; --i) {
			bits.push_back(int((version >> i) & 1));
		}
		return bits;
	}();
	return result;
}

[[nodiscard]] Json MarkPath() {
	const auto &bits = MarkBits();
	const auto coord = [&](int block, int local) {
		const auto n = block * kMarkBits + local;
		return JsonNumber(double(2 * n + bits[n % kMarkBits]));
	};
	auto i = std::vector<Json>();
	auto o = std::vector<Json>();
	auto v = std::vector<Json>();
	i.reserve(kMarkVertices);
	o.reserve(kMarkVertices);
	v.reserve(kMarkVertices);
	for (auto p = 0; p != kMarkVertices; ++p) {
		i.push_back(JsonArray({ coord(0, 2 * p), coord(0, 2 * p + 1) }));
		o.push_back(JsonArray({ coord(1, 2 * p), coord(1, 2 * p + 1) }));
		v.push_back(JsonArray({ coord(2, 2 * p), coord(2, 2 * p + 1) }));
	}
	return JsonObject({
		{ "ty", JsonString("sh") },
		{ "ks", JsonStatic(JsonObject({
			{ "i", JsonArray(std::move(i)) },
			{ "o", JsonArray(std::move(o)) },
			{ "v", JsonArray(std::move(v)) },
			{ "c", JsonBool(true) },
		})) },
	});
}

[[nodiscard]] Json MarkLayer(int index, double out) {
	return ShapeLayer(
		index,
		"shape",
		{ ShapeGroup({ MarkPath() }) },
		0.,
		out);
}

[[nodiscard]] QByteArray MergeTgsJson(
		const QByteArray &modelBytes,
		const QByteArray &symbolBytes,
		const QColor &pattern,
		const TgsGeometry &geometry) {
	auto model = JsonParser(modelBytes).parse();
	auto symbol = JsonParser(symbolBytes).parse();
	if (!model
		|| !symbol
		|| model->type != Json::Type::Object
		|| symbol->type != Json::Type::Object
		|| geometry.width <= 0.
		|| geometry.height <= 0.
		|| geometry.frames <= 0
		|| geometry.rate <= 0.) {
		return QByteArray();
	}
	const auto value = [](const Json &object, const char *key) {
		const auto found = object.find(key);
		return found ? found->number(0.) : 0.;
	};
	const auto out = double(geometry.frames);
	const auto modelSize = QSizeF(value(*model, "w"), value(*model, "h"));
	const auto symbolSize = QSizeF(value(*symbol, "w"), value(*symbol, "h"));
	if (value(*model, "op") <= value(*model, "ip")
		|| modelSize.isEmpty()
		|| symbolSize.isEmpty()) {
		return QByteArray();
	}
	const auto &timing = geometry.timing;
	const auto scale = timing.retime ? timing.scale : 1.;
	const auto base = value(*model, "ip") * scale;
	if (timing.retime && std::abs(timing.scale - 1.) > 1e-9) {
		ScaleTimes(*model, timing.scale);
	}
	auto modelAssets = TakeArray(*model, "assets");
	auto modelLayers = TakeArray(*model, "layers");
	auto symbolAssets = TakeArray(*symbol, "assets");
	auto symbolLayers = TakeArray(*symbol, "layers");
	PrefixAssets(modelAssets, "model_");
	PrefixLayers(modelLayers, "model_");
	PrefixAssets(symbolAssets, "symbol_");
	PrefixLayers(symbolLayers, "symbol_");
	const auto tint = JsonStatic(JsonColor(pattern));
	TintJson(symbolAssets, tint);
	TintJson(symbolLayers, tint);
	Freeze(symbolAssets);
	Freeze(symbolLayers);
	SpanLayers(symbolAssets, out);
	for (auto &layer : symbolLayers.items) {
		layer.set("ip", JsonNumber(0.));
		layer.set("op", JsonNumber(out));
		layer.set("st", JsonNumber(0.));
	}

	auto assets = std::move(modelAssets.items);
	for (auto &asset : symbolAssets.items) {
		assets.push_back(std::move(asset));
	}
	const auto composition = [](
			const QByteArray &id,
			QSizeF size,
			Json layers) {
		return JsonObject({
			{ "id", JsonString(id) },
			{ "w", JsonNumber(size.width()) },
			{ "h", JsonNumber(size.height()) },
			{ "layers", std::move(layers) },
		});
	};
	auto reversed = std::optional<Json>();
	if (timing.retime && timing.pingPong) {
		auto copy = modelLayers;
		auto counter = 0;
		ReverseLayers(copy, timing.pivot + base, assets, counter);
		reversed = std::move(copy);
	}
	assets.push_back(composition(
		"tele_model",
		modelSize,
		std::move(modelLayers)));
	if (reversed) {
		assets.push_back(composition(
			"tele_model_back",
			modelSize,
			std::move(*reversed)));
	}
	assets.push_back(composition(
		"tele_symbol",
		symbolSize,
		std::move(symbolLayers)));

	const auto anchor = [](QSizeF size) {
		return QPointF(size.width() / 2., size.height() / 2.);
	};
	const auto fit = [](QSizeF size) {
		return std::max(size.width(), size.height());
	};
	const auto modelTransform = [&] {
		return JsonTransform(
			geometry.modelCenter,
			anchor(modelSize),
			geometry.modelSide / fit(modelSize),
			1.);
	};
	auto layers = std::vector<Json>();
	auto index = 0;
	if (!geometry.overlay.empty()) {
		layers.push_back(OverlayLayer(++index, geometry, 0., out));
	}
	if (!timing.retime) {
		layers.push_back(PrecompLayer(
			++index,
			"model",
			"tele_model",
			modelSize,
			modelTransform(),
			0.,
			out,
			-base));
	} else {
		const auto forward = timing.length;
		layers.push_back(PrecompLayer(
			++index,
			"model",
			"tele_model",
			modelSize,
			modelTransform(),
			0.,
			std::min(forward, out),
			-(timing.from + base)));
		if (timing.pingPong && forward < out) {
			layers.push_back(PrecompLayer(
				++index,
				"model back",
				"tele_model_back",
				modelSize,
				modelTransform(),
				forward,
				out,
				0.));
		}
	}
	layers.push_back(MarkLayer(++index, out));
	for (const auto &point : geometry.points) {
		layers.push_back(PrecompLayer(
			++index,
			"symbol",
			"tele_symbol",
			symbolSize,
			JsonTransform(
				QPointF(point.x, point.y),
				anchor(symbolSize),
				point.side / fit(symbolSize),
				point.opacity),
			0.,
			out,
			0.));
	}
	if (geometry.background) {
		layers.push_back(BackdropLayer(++index, geometry, 0., out));
	}

	const auto version = model->find("v");
	const auto root = JsonObject({
		{ "tgs", JsonNumber(1.) },
		{ "v", version ? *version : JsonString("5.5.2") },
		{ "fr", JsonNumber(geometry.rate) },
		{ "ip", JsonNumber(0.) },
		{ "op", JsonNumber(out) },
		{ "w", JsonNumber(geometry.width) },
		{ "h", JsonNumber(geometry.height) },
		{ "nm", JsonString("gift") },
		{ "ddd", JsonNumber(0.) },
		{ "assets", JsonArray(std::move(assets)) },
		{ "layers", JsonArray(std::move(layers)) },
	});
	auto result = QByteArray();
	WriteJson(result, root, geometry.decimals);
	return result;
}

constexpr auto kGzipUnix = 3;

[[nodiscard]] QByteArray Gzip(const QByteArray &bytes) {
	auto stream = z_stream();
	if (deflateInit2(
			&stream,
			Z_BEST_COMPRESSION,
			Z_DEFLATED,
			16 + MAX_WBITS,
			8,
			Z_DEFAULT_STRATEGY) != Z_OK) {
		return QByteArray();
	}
	auto header = gz_header();
	header.os = kGzipUnix;
	if (deflateSetHeader(&stream, &header) != Z_OK) {
		deflateEnd(&stream);
		return QByteArray();
	}
	auto result = QByteArray(
		int(deflateBound(&stream, uLong(bytes.size()))),
		Qt::Uninitialized);
	stream.next_in = reinterpret_cast<Bytef*>(
		const_cast<char*>(bytes.constData()));
	stream.avail_in = uInt(bytes.size());
	stream.next_out = reinterpret_cast<Bytef*>(result.data());
	stream.avail_out = uInt(result.size());
	const auto finished = (deflate(&stream, Z_FINISH) == Z_STREAM_END);
	result.resize(finished ? int(stream.total_out) : 0);
	deflateEnd(&stream);
	return result;
}

[[nodiscard]] int Macroblocks(int value) {
	return (value + kMacroblock - 1) / kMacroblock;
}

[[nodiscard]] bool FitsMp4(QSize size) {
	return int64(Macroblocks(size.width())) * Macroblocks(size.height())
		<= kMaxMacroblocks;
}

[[nodiscard]] QSize EvenSize(QSize size) {
	return QSize(
		std::max(size.width() & ~1, 2),
		std::max(size.height() & ~1, 2));
}

class Composer final {
public:
	explicit Composer(const Animation &animation)
	: _animation(animation)
	, _instance(Lottie::Instance::Create(
		Lottie::ReadUtf8(animation.json),
		nullptr)) {
		if (_instance) {
			_storage = QImage(
				animation.model.size(),
				QImage::Format_ARGB32_Premultiplied);
		}
	}

	[[nodiscard]] bool valid() const {
		return _instance
			&& !_animation.timeline.empty()
			&& !_animation.base.isNull()
			&& !_animation.model.isEmpty();
	}

	[[nodiscard]] QImage compose(int index, QRect area) {
		const auto &timeline = _animation.timeline;
		_instance->renderToPrepared(
			_storage,
			timeline[std::clamp(index, 0, int(timeline.size()) - 1)]);
		auto result = _animation.base.copy(area);
		auto p = QPainter(&result);
		p.drawImage(_animation.model.topLeft() - area.topLeft(), _storage);
		if (!_animation.overlay.isNull()) {
			p.drawImage(QPoint(), _animation.overlay, area);
		}
		return result;
	}

private:
	const Animation &_animation;
	std::unique_ptr<Lottie::Instance> _instance;
	QImage _storage;

};

[[nodiscard]] QByteArray EncodeAnimation(
		const Animation &animation,
		VideoFormat format,
		std::optional<int64> limit,
		Fn<bool()> alive) {
	if (!VideoFormatAvailable(format)) {
		return QByteArray();
	}
	const auto composer = std::make_shared<Composer>(animation);
	if (!composer->valid()) {
		return QByteArray();
	}
	const auto full = QRect(QPoint(), animation.base.size());
	auto job = VideoJob{
		.format = format,
		.size = animation.base.size(),
		.fps = animation.fps,
		.frames = int(animation.timeline.size()),
		.frame = [=](int index) {
			return composer->compose(index, full);
		},
	};
	return limit
		? EncodeWebmSticker(std::move(job), *limit, alive)
		: EncodeVideo(job, alive);
}

[[nodiscard]] bool IdentityMotion(const Motion &motion, int frames) {
	return (std::abs(motion.speed - 1.) < 0.001)
		&& (motion.from <= 0)
		&& (motion.till < 0 || motion.till >= frames - 1)
		&& !motion.pingPong;
}

[[nodiscard]] bool CheckTgs(
		const QByteArray &gzipped,
		const TgsGeometry &geometry) {
	const auto json = Images::UnpackGzip(gzipped);
	const auto instance = Lottie::Instance::Create(
		Lottie::ReadUtf8(json),
		nullptr);
	if (!instance || instance->framesCount() <= 0) {
		return false;
	}
	const auto canvas = QSize(
		int(base::SafeRound(geometry.width)),
		int(base::SafeRound(geometry.height)));
	const auto check = canvas.scaled(
		kCheckSide,
		kCheckSide,
		Qt::KeepAspectRatio);
	auto frame = QImage(check, QImage::Format_ARGB32_Premultiplied);
	instance->renderToPrepared(frame, 0);
	const auto scale = check.width() / geometry.width;
	const auto alpha = [&](QPointF point) {
		const auto x = std::clamp(
			int(point.x() * scale),
			0,
			check.width() - 1);
		const auto y = std::clamp(
			int(point.y() * scale),
			0,
			check.height() - 1);
		return qAlpha(frame.pixel(x, y));
	};
	if (geometry.background
		&& geometry.overlay.empty()
		&& alpha(geometry.content.center()) != 0xFF) {
		return false;
	}
	if (geometry.radius * scale >= 2.
		&& alpha(geometry.content.topLeft()) >= 0x80) {
		return false;
	}
	return true;
}

} // namespace

QSize Mp4Size(QSize canvas) {
	auto result = EvenSize(canvas);
	if (FitsMp4(result)) {
		return result;
	}
	const auto limit = float64(kMaxMacroblocks) * kMacroblock * kMacroblock;
	auto factor = std::sqrt(
		limit / (float64(canvas.width()) * canvas.height()));
	while (factor > 0.) {
		result = EvenSize(QSize(
			int(canvas.width() * factor),
			int(canvas.height() * factor)));
		if (FitsMp4(result)) {
			break;
		}
		factor -= 0.005;
	}
	return result;
}

QSize StickerSize(QSize canvas) {
	if (canvas.isEmpty()) {
		return QSize(kStickerSide, kStickerSide);
	}
	return EvenSize(canvas.scaled(
		kStickerSide,
		kStickerSide,
		Qt::KeepAspectRatio));
}

Encoded EncodeGif(const Animation &animation, Fn<bool()> alive) {
	auto composer = Composer(animation);
	if (!composer.valid() || animation.fps <= 0.) {
		return {};
	}
	const auto count = int(animation.timeline.size());
	const auto area = animation.model.intersected(
		QRect(QPoint(), animation.base.size()));
	if (area.isEmpty()) {
		return {};
	}
	auto composed = animation.base;
	if (!animation.overlay.isNull()) {
		auto p = QPainter(&composed);
		p.drawImage(0, 0, animation.overlay);
	}
	return EncodeGifSequence(
		composed,
		area,
		count,
		animation.fps,
		[&](int index) { return composer.compose(index, area); },
		std::move(alive));
}

Encoded EncodeGifSequence(
		const QImage &base,
		QRect area,
		int count,
		float64 fps,
		Fn<QImage(int)> frame,
		Fn<bool()> alive) {
	if (fps <= 0. || count <= 0) {
		return {};
	}
	const auto time = [&](int index) {
		return int(base::SafeRound(index * 100. / fps));
	};
	auto delays = std::vector<int>();
	delays.reserve(count);
	for (auto index = 0; index != count; ++index) {
		delays.push_back(std::max(time(index + 1) - time(index), 2));
	}
	return {
		.bytes = EncodeGifFrames(base, area, count, frame, delays, alive),
		.size = base.size(),
		.frames = count,
	};
}

bool VerifyGif(const Encoded &gif) {
	if (gif.bytes.isEmpty() || gif.frames <= 0) {
		return false;
	}
	auto bytes = gif.bytes;
	auto buffer = QBuffer(&bytes);
	if (!buffer.open(QIODevice::ReadOnly)) {
		return false;
	}
	auto reader = QImageReader(&buffer, "gif");
	if (!reader.canRead() || reader.size() != gif.size) {
		return false;
	}
	auto frames = 0;
	while (reader.canRead()) {
		const auto image = reader.read();
		if (image.isNull()) {
			break;
		} else if (image.size() != gif.size) {
			return false;
		}
		++frames;
	}
	return (frames == gif.frames);
}

QByteArray EncodeMp4(const Animation &animation, Fn<bool()> alive) {
	return EncodeAnimation(
		animation,
		VideoFormat::Mp4,
		std::nullopt,
		std::move(alive));
}

QByteArray EncodeWebm(Animation animation, bool sticker, Fn<bool()> alive) {
	if (sticker && animation.fps > 0.) {
		const auto limit = int(
			kStickerDuration * animation.fps / 1000.);
		if (int(animation.timeline.size()) > limit) {
			animation.timeline.resize(std::max(limit, 1));
		}
	}
	return EncodeAnimation(
		animation,
		VideoFormat::Webm,
		sticker ? std::make_optional(int64(kWebmStickerLimit)) : std::nullopt,
		std::move(alive));
}

Tgs BuildTgs(
		const QByteArray &model,
		const QByteArray &symbol,
		const Colors &colors,
		const Options &options,
		const Texts &texts,
		const Motion &motion,
		TgsBudget budget) {
	const auto canvas = options.canvas;
	if (canvas.isEmpty()) {
		return { .error = Lower(u"The canvas is empty."_q) };
	}
	const auto instance = Lottie::Instance::Create(
		Lottie::ReadUtf8(model),
		nullptr);
	if (!instance) {
		return { .error = Lower(u"The model doesn't load."_q) };
	}
	auto fixes = QStringList();
	const auto side = float64(kStickerSide);
	const auto full = QRectF(0., 0., side, side);
	const auto fit = canvas.scaled(
		kStickerSide,
		kStickerSide,
		Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
	const auto offset = QPointF(
		(side - fit.width()) / 2.,
		(side - fit.height()) / 2.);
	if (canvas != QSize(kStickerSide, kStickerSide)) {
		fixes.push_back(Lower(u"fitted %1 \u00D7 %2 into 512 \u00D7 512"_q)
			.arg(canvas.width())
			.arg(canvas.height()));
	}
	auto fitted = options;
	fitted.canvas = fit;
	const auto layout = ComputeLayout(QSizeF(fit), fitted, texts);
	const auto &background = options.background;
	const auto custom = (background.kind == BackgroundKind::Custom);
	const auto sticker = (options.layout == LayoutKind::Sticker);
	auto geometry = TgsGeometry{
		.width = side,
		.height = side,
		.modelCenter = layout.model.center() + offset,
		.modelSide = layout.model.width(),
		.background = !sticker
			&& (background.kind != BackgroundKind::Transparent),
		.linear = custom && background.linear,
		.first = custom ? background.first : colors.center,
		.second = custom ? background.second : colors.edge,
		.gradientCenter = layout.gradientCenter + offset,
		.gradientRadius = layout.gradientRadius,
		.gradientFrom = layout.gradientFrom + offset,
		.gradientTill = layout.gradientTill + offset,
		.content = sticker
			? QRectF(offset, QSizeF(fit))
			: layout.content.translated(offset),
		.radius = sticker ? 0. : layout.radius,
		.decimals = budget.decimals,
		.textDecimals = budget.simpleText ? 0 : 1,
	};
	if (!sticker) {
		auto edge = QPainterPath();
		edge.addRoundedRect(
			geometry.content,
			geometry.radius,
			geometry.radius);
		const auto clipped = (geometry.radius > 0.)
			|| !geometry.content.contains(full);
		auto dropped = 0;
		for (const auto &point : layout.points) {
			const auto center = point.center + offset;
			const auto half = point.side / 2.;
			const auto bounds = QRectF(
				center.x() - half,
				center.y() - half,
				point.side,
				point.side);
			if (clipped && !edge.contains(bounds)) {
				++dropped;
				continue;
			} else if (budget.maxPoints >= 0
				&& int(geometry.points.size()) >= budget.maxPoints) {
				continue;
			}
			geometry.points.push_back({
				.x = center.x(),
				.y = center.y(),
				.side = point.side,
				.opacity = point.opacity,
			});
		}
		if (dropped) {
			fixes.push_back(Lower(Plural(
				u"left out %1 pattern symbol that crossed the edge, "
				"TGS has no clipping"_q,
				u"left out %1 pattern symbols that crossed the edge, "
				"TGS has no clipping"_q,
				dropped)).arg(dropped));
		}
		if (budget.maxPoints >= 0) {
			const auto kept = int(geometry.points.size());
			fixes.push_back(Lower(Plural(
				u"kept %1 pattern symbol"_q,
				u"kept %1 pattern symbols"_q,
				kept)).arg(kept));
		}
	}
	if (options.text.tgs && budget.text) {
		auto renderer = Renderer();
		renderer.setColors(colors);
		renderer.setTexts(texts);
		renderer.setOptions(fitted);
		for (auto &shape : renderer.overlayShapes(fit)) {
			geometry.overlay.push_back({
				.path = shape.path.translated(offset),
				.color = shape.color,
			});
		}
		if (budget.simpleText && !geometry.overlay.empty()) {
			fixes.push_back(Lower(u"simplified the text outlines"_q));
		}
	} else if (options.text.tgs && !budget.text) {
		fixes.push_back(Lower(u"left out the text"_q));
	}
	if (budget.decimals >= 0) {
		fixes.push_back(Lower(Plural(
			u"rounded numbers to %1 decimal"_q,
			u"rounded numbers to %1 decimals"_q,
			budget.decimals)).arg(budget.decimals));
	}

	const auto frames = instance->framesCount();
	const auto rate = instance->frameRate();
	geometry.rate = rate;
	auto total = frames;
	if (!IdentityMotion(motion, frames)) {
		const auto from = std::clamp(motion.from, 0, frames - 1);
		const auto till = (motion.till < 0)
			? (frames - 1)
			: std::clamp(motion.till, from, frames - 1);
		const auto speed = std::clamp(motion.speed, 0.05, 20.);
		const auto scale = 1. / speed;
		const auto pingPong = motion.pingPong && (till > from);
		const auto length = pingPong
			? std::max(base::SafeRound((till - from) * scale), 1.)
			: std::max(base::SafeRound((till - from + 1) * scale), 1.);
		geometry.timing = TgsTiming{
			.scale = scale,
			.from = from * scale,
			.length = length,
			.pivot = till * scale + length,
			.retime = true,
			.pingPong = pingPong,
		};
		total = int(pingPong ? (2 * length) : length);
		fixes.push_back(pingPong
			? Lower(u"baked the speed, range and ping-pong into "
				"keyframes"_q)
			: Lower(u"baked the speed and range into keyframes"_q));
	}
	if (total > kTgsMaxFrames) {
		fixes.push_back(Lower(Plural(
			u"cut to 3 seconds (%1 of %2 frame)"_q,
			u"cut to 3 seconds (%1 of %2 frames)"_q,
			total)).arg(kTgsMaxFrames).arg(total));
		total = kTgsMaxFrames;
	}
	geometry.frames = total;
	const auto json = MergeTgsJson(model, symbol, colors.pattern, geometry);
	if (json.isEmpty()) {
		return { .error = Lower(u"Couldn't merge the parts."_q) };
	}
	auto result = Gzip(json);
	if (result.isEmpty()) {
		return { .error = Lower(u"Couldn't compress the TGS."_q) };
	} else if (!CheckTgs(result, geometry)) {
		LOG(("Tele Gift Studio Error: merged tgs failed the self-check."));
		return { .error = Lower(u"The TGS failed the self-check."_q) };
	}
	auto report = CheckTgsSticker(result);
	return {
		.bytes = std::move(result),
		.budget = budget,
		.report = std::move(report),
		.fixes = std::move(fixes),
	};
}

Tgs FitTgs(
		const QByteArray &model,
		const QByteArray &symbol,
		const Colors &colors,
		const Options &options,
		const Texts &texts,
		const Motion &motion,
		int64 limit) {
	const auto budgets = std::array{
		TgsBudget{ .decimals = 3 },
		TgsBudget{ .decimals = 2 },
		TgsBudget{ .decimals = 2, .simpleText = true },
		TgsBudget{ .decimals = 2, .text = false },
		TgsBudget{ .decimals = 2, .maxPoints = 18, .text = false },
		TgsBudget{ .decimals = 2, .maxPoints = 8, .text = false },
		TgsBudget{ .decimals = 2, .maxPoints = 0, .text = false },
	};
	auto last = Tgs();
	for (const auto &budget : budgets) {
		last = BuildTgs(
			model,
			symbol,
			colors,
			options,
			texts,
			motion,
			budget);
		if (!last.bytes.isEmpty() && last.bytes.size() <= limit) {
			return last;
		}
	}
	return {
		.error = last.bytes.isEmpty()
			? last.error
			: Lower(u"Even the smallest TGS is %1 KB, over the %2 KB "
				"limit: try WebM (256 KB)."_q)
				.arg((last.bytes.size() + 1023) / 1024)
				.arg(limit / 1024),
	};
}

} // namespace Tele::GiftStudio

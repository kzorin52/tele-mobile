#include "tele/tele_edit_diff.h"

#include <QtCore/QTextBoundaryFinder>

namespace Tele {
namespace {

constexpr auto kMaxCells = 6'000'000;
constexpr auto kAddedColor = 9;
constexpr auto kRemovedColor = 10;

enum class TokenKind {
	Word,
	Space,
	Other,
};

struct Token {
	int offset = 0;
	int length = 0;
};

[[nodiscard]] TokenKind KindOf(QStringView grapheme) {
	const auto first = grapheme.isEmpty()
		? char32_t(0)
		: QStringView(grapheme).front().isHighSurrogate()
		? QChar::surrogateToUcs4(grapheme[0], grapheme.size() > 1
			? grapheme[1]
			: QChar())
		: char32_t(grapheme[0].unicode());
	if (QChar::isSpace(first)) {
		return TokenKind::Space;
	}
	const auto category = QChar::category(first);
	if (first == '_'
		|| category == QChar::Letter_Uppercase
		|| category == QChar::Letter_Lowercase
		|| category == QChar::Letter_Titlecase
		|| category == QChar::Letter_Modifier
		|| category == QChar::Letter_Other
		|| category == QChar::Number_DecimalDigit
		|| category == QChar::Number_Letter
		|| category == QChar::Number_Other) {
		return TokenKind::Word;
	}
	return TokenKind::Other;
}

[[nodiscard]] std::vector<Token> Tokenize(const QString &text) {
	auto result = std::vector<Token>();
	if (text.isEmpty()) {
		return result;
	}
	auto finder = QTextBoundaryFinder(
		QTextBoundaryFinder::Grapheme,
		text);
	auto previous = TokenKind::Other;
	auto previousMerges = false;
	auto start = 0;
	while (start < text.size()) {
		auto end = finder.toNextBoundary();
		if (end < 0 || end > text.size()) {
			end = text.size();
		}
		const auto kind = KindOf(QStringView(text).mid(start, end - start));
		const auto merges = (kind != TokenKind::Other);
		if (!result.empty() && merges && previousMerges && kind == previous) {
			result.back().length += int(end - start);
		} else {
			result.push_back({ start, int(end - start) });
		}
		previous = kind;
		previousMerges = merges;
		start = end;
	}
	return result;
}

enum class Op {
	Equal,
	Removed,
	Added,
};

struct Step {
	Op op = Op::Equal;
	int index = 0;
};

[[nodiscard]] bool SameToken(
		const QString &a,
		const Token &x,
		const QString &b,
		const Token &y) {
	return (x.length == y.length)
		&& (QStringView(a).mid(x.offset, x.length)
			== QStringView(b).mid(y.offset, y.length));
}

[[nodiscard]] std::optional<std::vector<Step>> Align(
		const QString &before,
		const std::vector<Token> &a,
		const QString &after,
		const std::vector<Token> &b) {
	const auto n = int(a.size());
	const auto m = int(b.size());
	auto head = 0;
	while (head < n && head < m && SameToken(before, a[head], after, b[head])) {
		++head;
	}
	auto tail = 0;
	while (tail < n - head
		&& tail < m - head
		&& SameToken(before, a[n - 1 - tail], after, b[m - 1 - tail])) {
		++tail;
	}
	const auto rows = n - head - tail;
	const auto columns = m - head - tail;
	if (int64(rows + 1) * int64(columns + 1) > kMaxCells) {
		return std::nullopt;
	}
	auto steps = std::vector<Step>();
	steps.reserve(n + m);
	for (auto i = 0; i != head; ++i) {
		steps.push_back({ Op::Equal, i });
	}
	const auto width = columns + 1;
	auto table = std::vector<uint16>(size_t(rows + 1) * width, 0);
	const auto at = [&](int i, int j) -> uint16& {
		return table[size_t(i) * width + j];
	};
	for (auto i = rows - 1; i >= 0; --i) {
		for (auto j = columns - 1; j >= 0; --j) {
			at(i, j) = SameToken(
				before,
				a[head + i],
				after,
				b[head + j])
				? uint16(at(i + 1, j + 1) + 1)
				: std::max(at(i + 1, j), at(i, j + 1));
		}
	}
	auto i = 0;
	auto j = 0;
	while (i < rows || j < columns) {
		if (i < rows
			&& j < columns
			&& SameToken(before, a[head + i], after, b[head + j])) {
			steps.push_back({ Op::Equal, head + i });
			++i;
			++j;
		} else if (i < rows
			&& (j == columns || at(i + 1, j) >= at(i, j + 1))) {
			steps.push_back({ Op::Removed, head + i });
			++i;
		} else {
			steps.push_back({ Op::Added, head + j });
			++j;
		}
	}
	for (auto k = 0; k != tail; ++k) {
		steps.push_back({ Op::Equal, n - tail + k });
	}
	return steps;
}

} // namespace

std::optional<TextWithEntities> EditDiffText(
		const TextWithEntities &before,
		const TextWithEntities &after) {
	const auto a = Tokenize(before.text);
	const auto b = Tokenize(after.text);
	if (a.size() > kEditDiffMaxTokens || b.size() > kEditDiffMaxTokens) {
		return std::nullopt;
	}
	const auto steps = Align(before.text, a, after.text, b);
	if (!steps) {
		return std::nullopt;
	}

	auto result = TextWithEntities();
	auto mapped = std::vector<int>(after.text.size() + 1, -1);
	auto extra = EntitiesInText();
	auto bIndex = 0;
	for (const auto &step : *steps) {
		switch (step.op) {
		case Op::Equal: {
			const auto &token = b[bIndex++];
			for (auto k = 0; k != token.length; ++k) {
				mapped[token.offset + k] = result.text.size() + k;
			}
			result.text.append(
				QStringView(after.text).mid(token.offset, token.length));
		} break;
		case Op::Removed: {
			const auto &token = a[step.index];
			const auto offset = int(result.text.size());
			result.text.append(
				QStringView(before.text).mid(token.offset, token.length));
			extra.push_back({
				EntityType::StrikeOut,
				offset,
				token.length,
			});
			extra.push_back({
				EntityType::Colorized,
				offset,
				token.length,
				QString(QChar(kRemovedColor)),
			});
		} break;
		case Op::Added: {
			const auto &token = b[bIndex++];
			const auto offset = int(result.text.size());
			for (auto k = 0; k != token.length; ++k) {
				mapped[token.offset + k] = offset + k;
			}
			result.text.append(
				QStringView(after.text).mid(token.offset, token.length));
			extra.push_back({
				EntityType::Underline,
				offset,
				token.length,
			});
			extra.push_back({
				EntityType::Colorized,
				offset,
				token.length,
				QString(QChar(kAddedColor)),
			});
		} break;
		}
	}

	for (const auto &entity : after.entities) {
		const auto from = entity.offset();
		const auto till = from + entity.length();
		if (entity.length() <= 0
			|| from < 0
			|| till > after.text.size()
			|| mapped[from] < 0
			|| mapped[till - 1] < 0) {
			continue;
		}
		const auto start = mapped[from];
		const auto end = mapped[till - 1] + 1;
		result.entities.push_back({
			entity.type(),
			start,
			end - start,
			entity.data(),
		});
	}
	result.entities.append(extra);
	std::stable_sort(
		result.entities.begin(),
		result.entities.end(),
		[](const EntityInText &x, const EntityInText &y) {
			return (x.offset() != y.offset())
				? (x.offset() < y.offset())
				: (x.length() > y.length());
		});
	return result;
}

} // namespace Tele

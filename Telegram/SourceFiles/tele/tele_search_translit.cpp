#include "tele/tele_search_translit.h"

#include "tele/tele_options.h"
#include "ui/text/text_entity.h"

namespace Tele {
namespace {

struct Letter {
	char16_t ch = 0;
	const char *ru = "";
	const char *uk = "";
};

constexpr Letter kLetters[] = {
	{ 0x0430, "a", "a" },
	{ 0x0431, "b", "b" },
	{ 0x0432, "v", "v" },
	{ 0x0433, "g", "h" },
	{ 0x0434, "d", "d" },
	{ 0x0435, "e", "e" },
	{ 0x0436, "zh", "zh" },
	{ 0x0437, "z", "z" },
	{ 0x0438, "i", "y" },
	{ 0x0439, "y", "y" },
	{ 0x043A, "k", "k" },
	{ 0x043B, "l", "l" },
	{ 0x043C, "m", "m" },
	{ 0x043D, "n", "n" },
	{ 0x043E, "o", "o" },
	{ 0x043F, "p", "p" },
	{ 0x0440, "r", "r" },
	{ 0x0441, "s", "s" },
	{ 0x0442, "t", "t" },
	{ 0x0443, "u", "u" },
	{ 0x0444, "f", "f" },
	{ 0x0445, "kh", "kh" },
	{ 0x0446, "ts", "ts" },
	{ 0x0447, "ch", "ch" },
	{ 0x0448, "sh", "sh" },
	{ 0x0449, "sch", "shch" },
	{ 0x044A, "", "" },
	{ 0x044B, "y", "y" },
	{ 0x044C, "", "" },
	{ 0x044D, "e", "e" },
	{ 0x044E, "yu", "yu" },
	{ 0x044F, "ya", "ya" },
	{ 0x0451, "yo", "yo" },
	{ 0x0454, "ye", "ye" },
	{ 0x0456, "i", "i" },
	{ 0x0457, "yi", "yi" },
	{ 0x045E, "w", "w" },
	{ 0x0491, "g", "g" },
	{ 0x02BC, "", "" },
};

[[nodiscard]] const Letter *FindLetter(QChar ch) {
	for (const auto &letter : kLetters) {
		if (letter.ch == ch.unicode()) {
			return &letter;
		}
	}
	return nullptr;
}

[[nodiscard]] bool IsCyrillic(QChar ch) {
	const auto code = ch.unicode();
	return (code >= 0x0400 && code <= 0x04FF);
}

[[nodiscard]] bool HasCyrillic(const QString &text) {
	return ranges::any_of(text, IsCyrillic);
}

[[nodiscard]] bool IsLatin(QChar ch) {
	return (ch >= u'a' && ch <= u'z');
}

[[nodiscard]] bool HasUkrainianLetters(const QString &text) {
	return ranges::any_of(text, [](QChar ch) {
		const auto code = ch.unicode();
		return (code == 0x0454)
			|| (code == 0x0456)
			|| (code == 0x0457)
			|| (code == 0x0491);
	});
}

[[nodiscard]] QString Transliterate(
		const QString &lower,
		bool ukrainian,
		bool eAsA = false) {
	constexpr auto kI = char16_t(0x0438);
	constexpr auto kReverseE = char16_t(0x044D);
	constexpr auto kShortI = char16_t(0x0439);
	constexpr auto kYeru = char16_t(0x044B);
	constexpr auto kYa = char16_t(0x044F);
	constexpr auto kSoft = char16_t(0x044C);
	constexpr auto kE = char16_t(0x0435);

	auto result = QString();
	result.reserve(lower.size() * 2);
	for (auto i = 0, size = int(lower.size()); i != size; ++i) {
		const auto ch = lower[i].unicode();
		const auto next = (i + 1 < size) ? lower[i + 1].unicode() : 0;
		if (!ukrainian) {
			if ((ch == kI || ch == kYeru) && next == kShortI) {
				result += u'y';
				++i;
				continue;
			} else if (ch == kI && next == kYa) {
				result += u"ia"_q;
				++i;
				continue;
			} else if (ch == kSoft && next == kE) {
				result += u"ye"_q;
				++i;
				continue;
			}
		}
		if (eAsA && ch == kReverseE) {
			result += u'a';
		} else if (const auto letter = FindLetter(QChar(ch))) {
			result += QLatin1String(ukrainian ? letter->uk : letter->ru);
		} else {
			result += QChar(ch);
		}
	}
	return result;
}

[[nodiscard]] QString ApplySpecialNames(const QString &lower) {
	static const auto names = std::vector<std::pair<QString, QString>>{
		{ QString::fromUtf8("александр"), u"alexander"_q },
		{ QString::fromUtf8("филипп"), u"philip"_q },
		{ QString::fromUtf8("гай"), u"gai"_q },
		{ QString::fromUtf8("ильин"), u"ilyin"_q },
	};
	auto words = TextUtilities::PrepareSearchWords(lower);
	auto changed = false;
	for (auto &word : words) {
		for (const auto &[from, to] : names) {
			if (word == from) {
				word = to;
				changed = true;
				break;
			}
		}
	}
	return changed ? Transliterate(words.join(u' '), false) : QString();
}

enum class LooseVariant {
	Plain,
	HardCAsTs,
	ChAsK,
};

[[nodiscard]] bool IsLatinConsonant(QChar ch) {
	return IsLatin(ch) && !QStringView(u"aeiouy").contains(ch);
}

[[nodiscard]] QString Loose(
		const QString &latin,
		LooseVariant variant = LooseVariant::Plain) {
	const auto view = QStringView(latin);
	const auto size = int(view.size());
	const auto has = [&](int i, const char *what) {
		return view.mid(i).startsWith(QLatin1String(what));
	};
	auto folded = QString();
	folded.reserve(size + 4);
	for (auto i = 0; i != size;) {
		const auto ch = view[i];
		const auto next = (i + 1 < size) ? view[i + 1] : QChar();
		if (has(i, "shch")) {
			folded += u"sh"_q;
			i += 4;
		} else if (has(i, "sch")) {
			folded += u"sh"_q;
			i += 3;
		} else if (has(i, "kh")) {
			folded += u'h';
			i += 2;
		} else if (has(i, "ph")) {
			folded += u'f';
			i += 2;
		} else if (has(i, "ck")) {
			folded += u'k';
			i += 2;
		} else if (has(i, "ch")) {
			const auto after = (i + 2 < size) ? view[i + 2] : QChar();
			const auto hard = (variant == LooseVariant::ChAsK)
				&& QStringView(u"rlmnt").contains(after);
			folded += hard ? u"k"_q : u"ch"_q;
			i += 2;
		} else if (has(i, "tz")) {
			folded += u"ts"_q;
			i += 2;
		} else if (ch == u'c') {
			const auto soft = (variant == LooseVariant::HardCAsTs)
				|| (next == u'e' || next == u'i' || next == u'y');
			folded += soft ? u"ts"_q : u"k"_q;
			++i;
		} else if (ch == u'q') {
			folded += u'k';
			++i;
		} else if (ch == u'x') {
			folded += u"ks"_q;
			++i;
		} else if (ch == u'w') {
			folded += u'v';
			++i;
		} else if (ch == u'i' || ch == u'j') {
			folded += u'y';
			++i;
		} else {
			folded += ch;
			++i;
		}
	}
	auto result = QString();
	result.reserve(folded.size());
	for (const auto ch : folded) {
		const auto length = int(result.size());
		if (length > 0 && result[length - 1] == ch && IsLatin(ch)) {
			continue;
		} else if (ch == u'e'
			&& length > 0
			&& result[length - 1] == u'y'
			&& (length == 1 || !IsLatin(result[length - 2]))) {
			result[length - 1] = u'e';
			continue;
		} else if (ch == u'o'
			&& length > 1
			&& result[length - 1] == u'y'
			&& IsLatinConsonant(result[length - 2])) {
			result[length - 1] = u'e';
			continue;
		}
		result += ch;
	}
	return result;
}

constexpr LooseVariant kLooseVariants[] = {
	LooseVariant::Plain,
	LooseVariant::HardCAsTs,
	LooseVariant::ChAsK,
};

void AddUnique(QStringList &list, const QString &value) {
	if (!value.isEmpty() && !list.contains(value)) {
		list.push_back(value);
	}
}

} // namespace

QStringList SearchTranslitForms(const QString &text) {
	if (!HasCyrillic(text)) {
		return {};
	}
	const auto lower = text.toLower();
	auto result = QStringList();
	if (HasUkrainianLetters(lower)) {
		AddUnique(result, Transliterate(lower, true));
	}
	AddUnique(result, Transliterate(lower, false));
	if (lower.contains(QChar(0x044D))) {
		AddUnique(result, Transliterate(lower, false, true));
	}
	AddUnique(result, ApplySpecialNames(lower));
	return result;
}

QString SearchLooseKeys(const QStringList &entries) {
	auto result = QStringList();
	for (const auto &entry : entries) {
		for (const auto &word : TextUtilities::PrepareSearchWords(entry)) {
			if (HasCyrillic(word) || !ranges::any_of(word, IsLatin)) {
				continue;
			}
			for (const auto variant : kLooseVariants) {
				const auto loose = Loose(word, variant);
				if (loose != word) {
					AddUnique(result, loose);
				}
			}
		}
	}
	return result.join(u' ');
}

QStringList SearchWordForms(const QString &word) {
	auto result = QStringList{ word };
	const auto loose = (word.size() > 1);
	if (HasCyrillic(word)) {
		for (const auto &form : SearchTranslitForms(word)) {
			AddUnique(result, form);
			if (loose) {
				AddUnique(result, Loose(form));
			}
		}
	} else if (loose && ranges::any_of(word, IsLatin)) {
		for (const auto variant : kLooseVariants) {
			AddUnique(result, Loose(word, variant));
		}
	}
	return result;
}

SearchQuery PrepareSearchQuery(const QStringList &words) {
	auto result = SearchQuery();
	result.reserve(words.size());
	for (const auto &word : words) {
		if (!word.isEmpty()) {
			result.push_back(SearchWordForms(word));
		}
	}
	return result;
}

bool MatchesSearchForms(
		const base::flat_set<QString> &names,
		const QStringList &forms) {
	for (const auto &name : names) {
		for (const auto &form : forms) {
			if (name.startsWith(form)) {
				return true;
			}
		}
	}
	return false;
}

bool MatchesSearchQuery(
		const base::flat_set<QString> &names,
		const SearchQuery &query) {
	return ranges::all_of(query, [&](const QStringList &forms) {
		return MatchesSearchForms(names, forms);
	});
}

base::flat_set<QChar> SearchFirstLetters(const QStringList &forms) {
	auto result = base::flat_set<QChar>();
	for (const auto &form : forms) {
		if (!form.isEmpty()) {
			result.emplace(form[0]);
		}
	}
	return result;
}

QString GlobalSearchTranslit(const QString &query) {
	if (!TranslitGlobalSearch()) {
		return QString();
	}
	const auto forms = SearchTranslitForms(query);
	return forms.isEmpty() ? QString() : forms.front();
}

} // namespace Tele

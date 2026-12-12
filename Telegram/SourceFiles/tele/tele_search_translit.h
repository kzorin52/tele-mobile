#pragma once

namespace Tele {

using SearchQuery = std::vector<QStringList>;

[[nodiscard]] QStringList SearchTranslitForms(const QString &text);
[[nodiscard]] QString SearchLooseKeys(const QStringList &entries);

[[nodiscard]] QStringList SearchWordForms(const QString &word);
[[nodiscard]] SearchQuery PrepareSearchQuery(const QStringList &words);
[[nodiscard]] bool MatchesSearchForms(
	const base::flat_set<QString> &names,
	const QStringList &forms);
[[nodiscard]] bool MatchesSearchQuery(
	const base::flat_set<QString> &names,
	const SearchQuery &query);
[[nodiscard]] base::flat_set<QChar> SearchFirstLetters(
	const QStringList &forms);

[[nodiscard]] QString GlobalSearchTranslit(const QString &query);

} // namespace Tele

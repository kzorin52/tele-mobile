#pragma once

namespace Tele {

struct ChangelogHistoryItem {
	int number = 0;
	QString text;
	QString where;
	QString category;
	QString url;
	std::vector<QString> options;
};

struct ChangelogHistoryRelease {
	int version = 0;
	QString tag;
	QString title;
	QString url;
	std::vector<ChangelogHistoryItem> items;
};

void StartChangelogHistory();
void RefreshChangelogHistory();
void RememberChangelogRelease(const QByteArray &data);

[[nodiscard]] const std::vector<ChangelogHistoryRelease> &ChangelogHistory();
[[nodiscard]] rpl::producer<> ChangelogHistoryChanges();
[[nodiscard]] std::vector<QString> ChangelogItemOptions(const QString &url);

} // namespace Tele

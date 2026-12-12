#pragma once

class History;
class HistoryItem;

namespace Tele {

void DeleteFailed(
	not_null<History*> history,
	const QVector<MTPint> &ids,
	const QString &error,
	bool toast = true);
void ReinsertDeleted(not_null<HistoryItem*> item);

} // namespace Tele

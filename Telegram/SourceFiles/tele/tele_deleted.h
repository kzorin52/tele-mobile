#pragma once

#include <unordered_set>

class History;
class HistoryItem;

namespace HistoryView {
class Element;
} // namespace HistoryView

namespace Ui {
struct ChatPaintContext;
} // namespace Ui

namespace Tele {

void KeepDeleted(std::vector<not_null<HistoryItem*>> &items);
void KeepOwnDeleted(std::vector<not_null<HistoryItem*>> &items);
void KeepRecovered(std::vector<not_null<HistoryItem*>> &items);
void KeepWithChat(std::vector<not_null<HistoryItem*>> &items, bool own);
void MarkKeptWithChat(
	not_null<History*> history,
	const std::vector<MsgId> &ids);
void UnkeepDeleted(not_null<HistoryItem*> item);
[[nodiscard]] bool IsKeptDeleted(not_null<const HistoryItem*> item);
[[nodiscard]] bool KeptWithChat(not_null<const HistoryItem*> item);
[[nodiscard]] bool KeptInferred(not_null<const HistoryItem*> item);
[[nodiscard]] bool LeftOutOfLists(not_null<const HistoryItem*> item);
[[nodiscard]] std::optional<HistoryItem*> LastListedMessage(
	not_null<const History*> history);
[[nodiscard]] bool DeletedIconShown(not_null<const HistoryItem*> item);
[[nodiscard]] int DeletedIconWidth();
int PaintDeletedIcon(QPainter &p, int right, int top);
void PaintDeletedServiceIcon(
	QPainter &p,
	const Ui::ChatPaintContext &context,
	not_null<const HistoryView::Element*> view,
	QRect geometry);

[[nodiscard]] std::vector<not_null<HistoryItem*>> WithKeptDeleted(
	not_null<History*> history,
	std::vector<not_null<HistoryItem*>> items,
	bool older);
void KeepMissingFromSlice(
	not_null<History*> history,
	const QVector<MTPMessage> &slice,
	const std::unordered_set<std::unique_ptr<HistoryItem>> &loaded);
[[nodiscard]] int AddKeptToSlice(
	not_null<History*> history,
	std::vector<FullMsgId> &ids,
	const std::vector<MsgId> &list,
	int windowFrom,
	int windowTill,
	bool loadedFromStart,
	bool loadedTillEnd,
	Fn<bool(not_null<const HistoryItem*>)> belongs);
[[nodiscard]] bool RestoredFromDisk(not_null<const HistoryItem*> item);

[[nodiscard]] bool SparesKeptOnMinId(MsgId was, MsgId now);
void ClearUpTillFromServer(
	not_null<History*> history,
	MsgId availableMinId,
	bool spareKept);
[[nodiscard]] bool SparingKeptInCleanup();
[[nodiscard]] bool SparedFromCleanup(not_null<const HistoryItem*> item);
void ClearKeptHistory(not_null<History*> history);

[[nodiscard]] std::vector<not_null<HistoryItem*>> KeptDeletedItems(
	not_null<History*> history);
[[nodiscard]] int KeptDeletedCount(not_null<History*> history);
[[nodiscard]] std::vector<not_null<HistoryItem*>> ListedDeletedItems(
	not_null<History*> history);
[[nodiscard]] int ListedDeletedCount(not_null<History*> history);
[[nodiscard]] rpl::producer<> KeptDeletedChanges(not_null<History*> history);
void ClearKeptDeleted(not_null<History*> history);
void ClearListedDeleted(not_null<History*> history);
void RefreshKeptWithChat(not_null<History*> history);

struct KeptDeletedEvent {
	std::vector<not_null<HistoryItem*>> items;
	bool own = false;
};
[[nodiscard]] rpl::producer<KeptDeletedEvent> KeptDeletedAdded();

class DeletedFade final {
public:
	DeletedFade(QPainter &p, not_null<const HistoryView::Element*> view);
	DeletedFade(const DeletedFade &) = delete;
	DeletedFade &operator=(const DeletedFade &) = delete;
	~DeletedFade();

private:
	QPainter *_painter = nullptr;
	float64 _opacity = 1.;

};

class DeletedPartFade final {
public:
	DeletedPartFade(QPainter &p, not_null<const HistoryItem*> item);
	DeletedPartFade(const DeletedPartFade &) = delete;
	DeletedPartFade &operator=(const DeletedPartFade &) = delete;
	~DeletedPartFade();

private:
	QPainter *_painter = nullptr;
	float64 _opacity = 1.;

};

void PaintDeletedPartIcon(
	QPainter &p,
	not_null<const HistoryItem*> item,
	QRect geometry);

} // namespace Tele

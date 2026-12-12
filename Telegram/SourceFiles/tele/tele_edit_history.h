#pragma once

#include "data/data_msg_id.h"
#include "ui/text/text_entity.h"

class HistoryItem;

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Window {
class SessionNavigation;
} // namespace Window

namespace Tele {

struct EditContent {
	TextWithEntities text;
	QString media;
	uint64 mediaId = 0;
};

struct EditVersion {
	not_null<HistoryItem*> item;
	EditContent content;
	TimeId date = 0;
	bool original = false;
	bool current = false;
};

class EditCapture final {
public:
	explicit EditCapture(not_null<HistoryItem*> item);
	EditCapture(const EditCapture &) = delete;
	EditCapture &operator=(const EditCapture &) = delete;
	~EditCapture();

private:
	HistoryItem *_item = nullptr;
	EditContent _before;
	FullMsgId _snapshot;
	TimeId _editDate = 0;

};

[[nodiscard]] not_null<HistoryItem*> MakeEditVersionCopy(
	not_null<HistoryItem*> source,
	TimeId date);
[[nodiscard]] std::vector<EditVersion> EditVersions(
	not_null<HistoryItem*> item);
[[nodiscard]] rpl::producer<> EditVersionsChanges(
	not_null<HistoryItem*> item);

void AddEditHistoryAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<Window::SessionNavigation*> navigation,
	HistoryItem *item);

} // namespace Tele

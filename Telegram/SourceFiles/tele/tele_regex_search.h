#pragma once

#include "api/api_messages_search.h"
#include "data/data_msg_id.h"

class History;
class HistoryItem;

namespace Dialogs {
struct SearchState;
} // namespace Dialogs

namespace Ui {
class IconButton;
class InputField;
class RpWidget;
template <typename Widget>
class FadeWrapScaled;
} // namespace Ui

namespace Tele {

struct DialogsRegexDescriptor {
	not_null<Ui::RpWidget*> widget;
	not_null<Ui::InputField*> field;
	not_null<Ui::FadeWrapScaled<Ui::IconButton>*> from;
	not_null<Ui::FadeWrapScaled<Ui::IconButton>*> date;
	Ui::RpWidget *type = nullptr;
	Fn<void(std::vector<not_null<HistoryItem*>>, int)> apply;
	Fn<void()> rerun;
	Fn<void()> relayout;
};

void SetupDialogsRegexSearch(DialogsRegexDescriptor &&descriptor);
void DialogsRegexState(
	not_null<QWidget*> widget,
	const Dialogs::SearchState &state);
[[nodiscard]] bool DialogsRegexSearch(
	not_null<QWidget*> widget,
	const Dialogs::SearchState &state);
[[nodiscard]] bool DialogsRegexSearchMore(not_null<QWidget*> widget);
[[nodiscard]] QWidget *DialogsRegexBottom(not_null<QWidget*> widget);
[[nodiscard]] QString DialogsRegexQuote(
	not_null<QWidget*> widget,
	FullMsgId id,
	const QString &query);

struct ComposeRegexDescriptor {
	not_null<Ui::RpWidget*> bar;
	not_null<Ui::RpWidget*> field;
	not_null<History*> history;
	rpl::producer<Api::MessagesSearch::Request> requests;
	QString query;
	Fn<void(not_null<HistoryItem*>, QString)> activate;
};

class ComposeRegexSearch final {
public:
	explicit ComposeRegexSearch(ComposeRegexDescriptor &&descriptor);
	~ComposeRegexSearch();

	[[nodiscard]] bool active() const;
	void setTopMsgId(MsgId topMsgId);
	void setPinnedOnly(bool pinnedOnly);
	[[nodiscard]] auto serverRequests() const
	-> rpl::producer<Api::MessagesSearch::Request>;

private:
	class Impl;
	const std::unique_ptr<Impl> _impl;

};

} // namespace Tele

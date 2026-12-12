#pragma once

#include "api/api_messages_search.h"
#include "base/unique_qptr.h"
#include "mtproto/sender.h"

class HistoryItem;
class PeerData;

namespace Dialogs {
struct SearchState;
} // namespace Dialogs

namespace Ui {
class RpWidget;
class PopupMenu;
class ElasticScroll;
class ScrollArea;
} // namespace Ui

namespace Tele {

[[nodiscard]] MTPMessagesFilter SearchTypeFilter(Api::SearchFilter filter);
[[nodiscard]] QString SearchTypeToken(Api::SearchFilter filter);
[[nodiscard]] bool MatchesSearchType(
	not_null<HistoryItem*> item,
	Api::SearchFilter filter);
[[nodiscard]] bool SearchTypeCombines(
	PeerData *from,
	Api::SearchFilter filter);
void SearchTypeUserScrolls(
	not_null<Ui::ScrollArea*> scroll,
	Fn<void()> callback);

class SearchTypePages final {
public:
	void start();
	[[nodiscard]] bool take();
	[[nodiscard]] bool received(int matches, bool full);
	[[nodiscard]] bool resume();

private:
	int _pages = 0;
	int _found = 0;
	bool _wanted = false;
	bool _full = false;

};

struct SearchTypeParams {
	not_null<PeerData*> peer;
	QString query;
	PeerData *saved = nullptr;
	std::vector<Data::ReactionId> tags;
	MsgId topMsgId = 0;
};

class SearchTypeCombo final {
public:
	using Done = Fn<void(const MTPmessages_Messages*)>;

	SearchTypeCombo(not_null<PeerData*> from, Api::SearchFilter filter);
	~SearchTypeCombo();

	[[nodiscard]] not_null<PeerData*> from() const;
	[[nodiscard]] bool sendsFrom() const;
	[[nodiscard]] MTPMessagesFilter filter() const;
	[[nodiscard]] int limit() const;
	[[nodiscard]] bool matches(not_null<HistoryItem*> item) const;
	[[nodiscard]] SearchTypePages &pages();

	void probe(SearchTypeParams params, Done done);
	[[nodiscard]] bool hold(const MTPmessages_Messages &result);
	[[nodiscard]] bool holdFailed();
	void cancel();

private:
	void resolve();

	MTP::Sender _api;
	const not_null<PeerData*> _from;
	const Api::SearchFilter _filter;
	SearchTypePages _pages;
	Done _done;
	std::optional<MTPmessages_Messages> _byFrom;
	std::optional<MTPmessages_Messages> _byType;
	mtpRequestId _typeRequest = 0;
	bool _typeOnServer = false;
	bool _probing = false;
	bool _fromDone = false;
	bool _typeDone = false;

};

struct SearchTypeReceived {
	bool defer = false;
	bool more = false;
};

class ComposeSearchType final {
public:
	explicit ComposeSearchType(not_null<Ui::RpWidget*> bar);
	~ComposeSearchType();

	[[nodiscard]] Ui::RpWidget *button() const;
	[[nodiscard]] rpl::producer<bool> shownValue() const;
	[[nodiscard]] Api::SearchFilter filter() const;
	[[nodiscard]] rpl::producer<> changes() const;
	void setAvailable(bool available);

private:
	class Button;

	void showMenu();
	void choose(Api::SearchFilter filter);

	base::unique_qptr<Button> _button;
	base::unique_qptr<Ui::PopupMenu> _menu;
	Api::SearchFilter _filter = Api::SearchFilter::NoFilter;
	rpl::event_stream<> _changes;

};

struct DialogsSearchTypeDescriptor {
	not_null<Ui::RpWidget*> widget;
	not_null<QWidget*> parent;
	Fn<void(bool rerun)> changed;
	Ui::ElasticScroll *scroll = nullptr;
	Fn<void()> more;
	SearchTypeCombo::Done probed;
};

[[nodiscard]] Ui::RpWidget *SetupDialogsSearchType(
	DialogsSearchTypeDescriptor &&descriptor);
void DialogsSearchTypeState(
	not_null<QWidget*> widget,
	const Dialogs::SearchState &state);
void DialogsSearchTypeBlock(not_null<QWidget*> widget, bool blocked);
void DialogsSearchTypeReset(not_null<QWidget*> widget);
[[nodiscard]] bool DialogsSearchTypeChosen(not_null<QWidget*> widget);
[[nodiscard]] bool DialogsSearchTypeChosenAbove(not_null<QWidget*> child);
[[nodiscard]] bool DialogsSearchTypeDirty(not_null<QWidget*> widget);
void DialogsSearchTypeInvalidate(not_null<QWidget*> widget);
[[nodiscard]] bool DialogsSearchTypeCombines(
	not_null<QWidget*> widget,
	PeerData *from);
[[nodiscard]] bool DialogsSearchTypeLocal(not_null<QWidget*> widget);
[[nodiscard]] MTPMessagesFilter DialogsSearchTypeTake(
	not_null<QWidget*> widget,
	PeerData *from);
[[nodiscard]] MTPMessagesFilter DialogsSearchTypeRequested(
	not_null<QWidget*> widget);
[[nodiscard]] bool DialogsSearchTypeSendsFrom(not_null<QWidget*> widget);
[[nodiscard]] int DialogsSearchTypeLimit(
	not_null<QWidget*> widget,
	int limit);
[[nodiscard]] bool DialogsSearchTypeMore(not_null<QWidget*> widget);
void DialogsSearchTypeProbe(
	not_null<QWidget*> widget,
	SearchTypeParams params);
[[nodiscard]] bool DialogsSearchTypeHold(
	not_null<QWidget*> widget,
	const MTPmessages_Messages &result);
[[nodiscard]] bool DialogsSearchTypeHoldFailed(not_null<QWidget*> widget);
void DialogsSearchTypeCancel(not_null<QWidget*> widget);
[[nodiscard]] SearchTypeReceived DialogsSearchTypeReceived(
	not_null<QWidget*> widget,
	std::vector<not_null<HistoryItem*>> &messages,
	HistoryItem *&inject,
	int &count,
	bool migrated,
	bool full);

} // namespace Tele

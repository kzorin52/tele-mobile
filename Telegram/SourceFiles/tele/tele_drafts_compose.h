#pragma once

#include "base/timer.h"
#include "base/unique_qptr.h"
#include "data/data_drafts.h"
#include "tele/tele_drafts.h"

class History;
class SendFilesBox;

namespace style {
struct IconButton;
} // namespace style

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Data {
class Thread;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class InputField;
struct PreparedBundle;
struct PreparedFile;
class PopupMenu;
class RpWidget;
} // namespace Ui

namespace SendMenu {
struct Details;
} // namespace SendMenu

namespace Api {
struct SendOptions;
} // namespace Api

namespace Iv {
struct RichPage;
} // namespace Iv

namespace Tele {

class DraftsButton;
class DraftsBar;
struct DockedDraftMedia;

struct ComposeDraftsDescriptor {
	not_null<Ui::RpWidget*> parent;
	not_null<Ui::InputField*> field;
	std::shared_ptr<ChatHelpers::Show> show;
	not_null<const style::IconButton*> st;
	Fn<Data::Thread*()> thread;
	Fn<bool()> editing;
	Fn<FullReplyTo()> reply;
	Fn<Data::WebPageDraft()> webpage;
	Fn<void()> relayout;
	Fn<void(Api::SendOptions)> send;
	Fn<SendMenu::Details()> sendDetails;
	Fn<void()> barChanged;
	Fn<std::shared_ptr<const Iv::RichPage>()> rich;
	Fn<void()> clearRich;
};

class ComposeDrafts final {
public:
	explicit ComposeDrafts(ComposeDraftsDescriptor &&descriptor);
	~ComposeDrafts();

	[[nodiscard]] bool shows(
		not_null<Main::Session*> session,
		DraftsThread thread) const;
	[[nodiscard]] int shownWidth();
	int moveToRight(int right, int top);
	bool setAllowed(bool allowed);
	void fillMenuDetails(SendMenu::Details &details);

	[[nodiscard]] int barHeight();
	void moveBar(int width, int bottom);
	[[nodiscard]] bool savesDraft() const;
	bool intercept();

private:
	struct Snapshot {
		DraftsThread thread;
		TextWithTags text;
		FullReplyTo reply;
		Data::WebPageDraft webpage;
	};
	struct Pending {
		Snapshot snapshot;
		crl::time when = 0;
	};

	[[nodiscard]] DraftsThread currentThread() const;
	[[nodiscard]] uint64 editingId() const;
	[[nodiscard]] std::shared_ptr<const Iv::RichPage> richShown() const;
	bool refreshBar();
	void barStateChanged();
	void finishEditing();
	void sendThrough(Api::SendOptions options);
	void fieldChanged();
	void takeSnapshot();
	void checkPending();
	bool refresh();
	void refreshAndRelayout();
	void fillMenu(not_null<Ui::PopupMenu*> menu);
	void setupShortcut();
	bool save(bool asNew);
	bool saveMedia(bool asNew, DockedDraftMedia &&media);

	const not_null<Main::Session*> _session;
	const not_null<Ui::InputField*> _field;
	const std::shared_ptr<ChatHelpers::Show> _show;
	const Fn<Data::Thread*()> _thread;
	const Fn<bool()> _editing;
	const Fn<FullReplyTo()> _reply;
	const Fn<Data::WebPageDraft()> _webpage;
	const Fn<void()> _relayout;
	const Fn<void(Api::SendOptions)> _send;
	const Fn<SendMenu::Details()> _sendDetails;
	const Fn<void()> _barChanged;
	const Fn<std::shared_ptr<const Iv::RichPage>()> _rich;
	const Fn<void()> _clearRich;
	const base::unique_qptr<DraftsButton> _button;
	const base::unique_qptr<DraftsBar> _bar;
	bool _barRelayoutQueued = false;
	bool _sendingThrough = false;
	std::optional<Snapshot> _previous;
	std::optional<Snapshot> _snapshot;
	std::vector<Pending> _pending;
	base::Timer _snapshotTimer;
	base::Timer _pendingTimer;
	bool _allowed = true;

};

[[nodiscard]] int ComposeDraftsWidth(ComposeDrafts *drafts);
int ComposeDraftsMove(ComposeDrafts *drafts, int right, int top);
bool ComposeDraftsAllow(ComposeDrafts *drafts, bool allowed);
void ComposeDraftsMenu(ComposeDrafts *drafts, SendMenu::Details &details);
[[nodiscard]] int ComposeDraftsBarHeight(ComposeDrafts *drafts);
void ComposeDraftsMoveBar(ComposeDrafts *drafts, int width, int bottom);
[[nodiscard]] bool ComposeDraftsSaves(const ComposeDrafts *drafts);
bool ComposeDraftsIntercept(ComposeDrafts *drafts);

[[nodiscard]] std::optional<DraftFileSource> DraftSourceFromFile(
	const Ui::PreparedFile &file,
	const DraftsStore &store);

struct MediaDraft {
	DraftsThread thread;
	TextWithTags text;
	FullReplyTo reply;
	int32 way = 0;
	uint64 price = 0;
	bool invert = false;
	uint64 editingId = 0;
	bool finishEditing = false;
	bool toast = true;
	bool discarded = false;
	Fn<void()> done;
};

void ImportMediaDraft(
	std::shared_ptr<ChatHelpers::Show> show,
	std::vector<DraftFileSource> sources,
	MediaDraft draft);

void SendFilesDraftMenu(
	not_null<SendFilesBox*> box,
	SendMenu::Details &details);
void AddSendFilesDraftButton(not_null<SendFilesBox*> box);
bool SendFilesDraftIntercept(not_null<SendFilesBox*> box);
void SetSendFilesBoxSavesDraft(not_null<SendFilesBox*> box);
void NoteSendFilesThread(
	not_null<SendFilesBox*> box,
	const FullReplyTo &replyTo);
bool SaveBundleAsDraft(
	std::shared_ptr<ChatHelpers::Show> show,
	DraftsThread thread,
	std::shared_ptr<Ui::PreparedBundle> bundle,
	bool invertCaption,
	uint64 price);

void StartDraftEditing(
	not_null<Main::Session*> session,
	DraftsThread thread,
	uint64 id);
void FinishDraftEditing(
	not_null<Main::Session*> session,
	DraftsThread thread);
[[nodiscard]] std::optional<bool> SaveEditedRichDraft(
	not_null<History*> history,
	MsgId topicRootId,
	PeerId monoforumPeerId,
	const Iv::RichPage &page);

void NoteLocalDraftReplace(
	not_null<History*> history,
	MsgId topicRootId,
	PeerId monoforumPeerId,
	const TextWithTags *replacement);
void NoteCloudDraftReplace(
	not_null<History*> history,
	MsgId topicRootId,
	PeerId monoforumPeerId);

} // namespace Tele

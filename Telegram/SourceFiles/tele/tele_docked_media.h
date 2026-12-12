#pragma once

#include "base/unique_qptr.h"
#include "tele/tele_drafts.h"

class DocumentData;

namespace Api {
struct SendOptions;
} // namespace Api

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Data {
class Thread;
struct Draft;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace SendMenu {
struct Details;
struct Action;
} // namespace SendMenu

namespace Ui {
struct PreparedFile;
class InputField;
class PopupMenu;
class RpWidget;
struct PreparedBundle;
struct PreparedList;
} // namespace Ui

namespace Tele {

class DockedTray;

struct DockedDraftMedia {
	std::vector<DraftFileSource> sources;
	std::vector<uint64> ids;
	int32 way = 0;
	uint64 price = 0;
	bool invert = false;
	bool failed = false;
};

struct ComposeDockedDescriptor {
	not_null<Ui::RpWidget*> parent;
	not_null<Ui::InputField*> field;
	std::shared_ptr<ChatHelpers::Show> show;
	Fn<Data::Thread*()> thread;
	Fn<bool()> editing;
	Fn<void()> changed;
	Fn<void()> attach;
	Fn<void(std::shared_ptr<Ui::PreparedBundle>, Api::SendOptions)> send;
	Fn<void(
		not_null<DocumentData*>,
		Api::SendOptions,
		TextWithTags)> sendSticker;
	Fn<SendMenu::Details()> sendMenuDetails;
	bool scheduled = false;
};

class ComposeDocked final {
public:
	explicit ComposeDocked(ComposeDockedDescriptor &&descriptor);
	~ComposeDocked();

	bool add(Ui::PreparedList &list);
	bool addSticker(not_null<DocumentData*> document);
	bool send(Api::SendOptions options);
	bool sendCommand(
		const QString &command,
		bool replying,
		Fn<void()> submit);
	[[nodiscard]] bool hasFiles() const;
	[[nodiscard]] int height();
	void move(int width, int bottom);

private:
	[[nodiscard]] DockedKey currentKey() const;
	[[nodiscard]] bool shown() const;
	bool refresh();
	void refreshAndNotify();
	void refreshOverflow();
	void setupTray();
	void edit(uint64 id);
	void editCover(uint64 id);
	void showMenu(uint64 id, QPoint position);
	void editCaption(uint64 id);
	void replace(uint64 id);
	void rename(uint64 id);
	void changePrice();

public:
	void fillMenuDetails(SendMenu::Details &details) const;
	bool menuAction(const SendMenu::Action &action);

private:

	const not_null<Main::Session*> _session;
	const not_null<Ui::InputField*> _field;
	const std::shared_ptr<ChatHelpers::Show> _show;
	const Fn<Data::Thread*()> _thread;
	const Fn<bool()> _editing;
	const Fn<void()> _changed;
	const Fn<void()> _attach;
	const Fn<void(
		std::shared_ptr<Ui::PreparedBundle>,
		Api::SendOptions)> _send;
	const Fn<void(
		not_null<DocumentData*>,
		Api::SendOptions,
		TextWithTags)> _sendSticker;
	const Fn<SendMenu::Details()> _sendMenuDetails;
	const bool _scheduled = false;
	const base::unique_qptr<DockedTray> _tray;
	base::unique_qptr<Ui::PopupMenu> _menu;
	DockedKey _contentKey;
	bool _dirty = true;
	bool _relayoutQueued = false;

};

[[nodiscard]] QByteArray DockedVideoState(const Ui::PreparedFile &file);
struct DockedVideoPreview {
	QImage preview;
	QSize dimensions;
	crl::time duration = 0;
};
[[nodiscard]] DockedVideoPreview DockedVideoView(
	const QString &path,
	const QString &coverPath,
	const QByteArray &state,
	int sideLimit);
void ApplyDraftFileState(
	std::shared_ptr<ChatHelpers::Show> show,
	Ui::PreparedFile &file);
void ApplyDraftFileState(
	std::shared_ptr<ChatHelpers::Show> show,
	Ui::PreparedList &list);
void DockedApplyVideoState(
	Ui::PreparedFile &file,
	const QByteArray &state,
	const QString &coverPath,
	int sideLimit);

[[nodiscard]] const Data::Draft *DockedListDraft(
	not_null<Data::Thread*> thread);
[[nodiscard]] std::optional<DockedDraftMedia> DockedDraftFiles(
	not_null<Main::Session*> session,
	DraftsThread thread);
void DockedForgetFiles(
	not_null<Main::Session*> session,
	DraftsThread thread,
	const std::vector<uint64> &ids);
bool DockedLoadDraft(
	not_null<Main::Session*> session,
	const SavedDraft &draft);
bool DockedRestoreDraft(
	not_null<Main::Session*> session,
	const SavedDraft &draft);
[[nodiscard]] bool DockedKeepsDraftLocal(not_null<Data::Thread*> thread);
[[nodiscard]] bool DockedHasFiles(
	not_null<Main::Session*> session,
	DraftsThread thread);
void DockedAfterSend(
	not_null<Main::Session*> session,
	DraftsThread thread,
	Fn<void()> callback);
bool DockedAdd(
	not_null<Data::Thread*> thread,
	std::shared_ptr<ChatHelpers::Show> show,
	Ui::PreparedList &list);

bool ComposeDockedAdd(ComposeDocked *docked, Ui::PreparedList &list);
bool ComposeDockedAddSticker(
	ComposeDocked *docked,
	not_null<DocumentData*> document);
[[nodiscard]] SendMenu::Details DockedAttachMenu(
	SendMenu::Details details,
	Fn<void()> attach);
bool ComposeDockedSend(ComposeDocked *docked, Api::SendOptions options);
[[nodiscard]] bool ComposeDockedHasFiles(const ComposeDocked *docked);
[[nodiscard]] int ComposeDockedHeight(ComposeDocked *docked);
void ComposeDockedMove(ComposeDocked *docked, int width, int bottom);
void ComposeDockedMenu(
	const ComposeDocked *docked,
	SendMenu::Details &details);
bool ComposeDockedMenuAction(
	ComposeDocked *docked,
	const SendMenu::Action &action);

} // namespace Tele

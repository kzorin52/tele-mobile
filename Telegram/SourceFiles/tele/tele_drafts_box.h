#pragma once

namespace ChatHelpers {
class Show;
} // namespace ChatHelpers

namespace Main {
class Session;
} // namespace Main

namespace Window {
class SessionController;
} // namespace Window

namespace Tele {

struct DraftsThread;
struct SavedDraft;

void ShowAllDraftsBox(not_null<Window::SessionController*> controller);
void ShowDraftSavedToast(
	std::shared_ptr<ChatHelpers::Show> show,
	DraftsThread thread,
	bool updated);
bool LoadDraftIntoField(
	not_null<Window::SessionController*> controller,
	const SavedDraft &draft,
	bool noteReplaced);

void EditDraft(not_null<Window::SessionController*> controller, uint64 id);
void RestoreDraft(
	not_null<Window::SessionController*> controller,
	uint64 id);
void KeepDraft(not_null<Main::Session*> session, uint64 id);
void ShowSendDraftsBox(
	not_null<Window::SessionController*> controller,
	std::vector<uint64> ids,
	DraftsThread target,
	Fn<void()> done = nullptr);
void ShowSendDraftElsewhere(
	not_null<Window::SessionController*> controller,
	uint64 id);
void ShowRenameDraftBox(
	not_null<Window::SessionController*> controller,
	uint64 id);
void ConfirmDeleteDrafts(
	not_null<Window::SessionController*> controller,
	std::vector<uint64> ids,
	Fn<void()> done = nullptr);

} // namespace Tele

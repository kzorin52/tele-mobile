#pragma once

#include "mtproto/sender.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/menu/menu_add_action_callback_factory.h"

class DocumentData;
class PeerData;
class HistoryItem;

namespace Data {
class SavedStarGiftId;
class Story;
struct UniqueGift;
} // namespace Data

namespace Dialogs {
struct EntryState;
} // namespace Dialogs

namespace Main {
class Session;
class SessionShow;
} // namespace Main

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Tele {

template <typename Value>
[[nodiscard]] QByteArray SerializeTl(const Value &value) {
	auto buffer = mtpBuffer();
	value.write(buffer);
	return QByteArray(
		reinterpret_cast<const char*>(buffer.constData()),
		buffer.size() * sizeof(buffer.front()));
}

void OpenTl(not_null<Main::Session*> session, const QByteArray &bytes);

[[nodiscard]] MTP::Sender &TlSender(
	const std::shared_ptr<Main::SessionShow> &show);
void OpenTlResult(
	const std::shared_ptr<Main::SessionShow> &show,
	const QByteArray &bytes);
void ShowTlError(
	const std::shared_ptr<Main::SessionShow> &show,
	const MTP::Error &error);

template <typename Request, typename Extract>
void RequestTl(
		std::shared_ptr<Main::SessionShow> show,
		Request request,
		Extract extract) {
	using Result = typename Request::ResponseType;
	TlSender(show).request(
		std::move(request)
	).done([=](const Result &result) {
		OpenTlResult(show, extract(result));
	}).fail([=](const MTP::Error &error) {
		ShowTlError(show, error);
	}).send();
}

template <typename Request>
void RequestTl(std::shared_ptr<Main::SessionShow> show, Request request) {
	RequestTl(std::move(show), std::move(request), [](const auto &result) {
		return SerializeTl(result);
	});
}

[[nodiscard]] QString ViewTlText();
void ViewMessageTl(
	std::shared_ptr<Main::SessionShow> show,
	not_null<PeerData*> peer,
	MsgId id);

void AddViewTlAction(
	const Ui::Menu::MenuCallback &addAction,
	std::shared_ptr<Main::SessionShow> show,
	const Dialogs::EntryState &request);
void AddViewTlAction(
	const Ui::Menu::MenuCallback &addAction,
	std::shared_ptr<Main::SessionShow> show,
	not_null<PeerData*> peer);
void AddViewTlAction(
	const Ui::Menu::MenuCallback &addAction,
	std::shared_ptr<Main::SessionShow> show,
	DocumentData *document);
void AddViewTlAction(
	const Ui::Menu::MenuCallback &addAction,
	std::shared_ptr<Main::SessionShow> show,
	const StickerSetIdentifier &set);
void AddViewTlAction(
	const Ui::Menu::MenuCallback &addAction,
	std::shared_ptr<Main::SessionShow> show,
	Data::Story *story,
	HistoryItem *item);
void AddViewTlAction(
	const Ui::Menu::MenuCallback &addAction,
	std::shared_ptr<Main::SessionShow> show,
	const std::shared_ptr<Data::UniqueGift> &unique,
	const Data::SavedStarGiftId &savedId);
void AddViewFolderTlAction(
	const Ui::Menu::MenuCallback &addAction,
	std::shared_ptr<Main::SessionShow> show,
	FilterId id);

template <typename ...Args>
void AddViewTlAction(not_null<Ui::PopupMenu*> menu, Args &&...args) {
	AddViewTlAction(
		Ui::Menu::CreateAddActionCallback(menu),
		std::forward<Args>(args)...);
}

} // namespace Tele

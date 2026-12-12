#pragma once

namespace Data {
class ChatFilter;
class Session;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class VerticalLayout;
} // namespace Ui

namespace Tele {

[[nodiscard]] bool IsLocalFolder(FilterId id);
[[nodiscard]] int LocalFolderTabs(not_null<Main::Session*> session);
[[nodiscard]] int FolderCountLimit(int serverLimit);
[[nodiscard]] int FolderChatsLimit(int serverLimit);
[[nodiscard]] rpl::producer<int> FolderChatsLimitValue(
	rpl::producer<int> serverLimit);
[[nodiscard]] QString FolderChatsCount(int count, int limit);
[[nodiscard]] FilterId NewFolderId(
	not_null<Main::Session*> session,
	int rows = 0);
bool SaveLocalFolder(
	not_null<Main::Session*> session,
	const Data::ChatFilter &filter);
[[nodiscard]] QString FolderStatus(
	not_null<Main::Session*> session,
	const Data::ChatFilter &filter,
	QString status);
[[nodiscard]] not_null<Ui::VerticalLayout*> FolderLinksContainer(
	not_null<Ui::VerticalLayout*> content,
	FilterId id);

[[nodiscard]] Data::ChatFilter ServerFolder(const Data::ChatFilter &filter);
[[nodiscard]] std::optional<Data::ChatFilter> ServerFolderPart(
	const Data::ChatFilter &filter,
	FilterId replaceId);
[[nodiscard]] MTPVector<MTPint> ServerFolderOrder(
	const MTPVector<MTPint> &order);

[[nodiscard]] std::vector<Data::ChatFilter> WithLocalFolders(
	not_null<Data::Session*> owner,
	const QVector<MTPDialogFilter> &list);
[[nodiscard]] Data::ChatFilter WithLocalPart(
	not_null<Data::Session*> owner,
	Data::ChatFilter filter);
[[nodiscard]] QVector<MTPint> WithLocalOrder(
	not_null<Data::Session*> owner,
	const QVector<MTPint> &order);
void KeepFolder(
	not_null<Data::Session*> owner,
	const Data::ChatFilter &filter);
void ForgetFolder(not_null<Data::Session*> owner, FilterId id);

} // namespace Tele

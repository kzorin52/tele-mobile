#pragma once

class DocumentData;
class PhotoData;

namespace Data {
struct FileOrigin;
} // namespace Data

namespace Main {
class Session;
} // namespace Main

namespace Tele {

class FileNameItem final {
public:
	explicit FileNameItem(FullMsgId item);
	explicit FileNameItem(const Data::FileOrigin &origin);
	FileNameItem(const FileNameItem &) = delete;
	FileNameItem &operator=(const FileNameItem &) = delete;
	~FileNameItem();

private:
	FullMsgId _was;

};

class FileNameSubject final {
public:
	explicit FileNameSubject(not_null<DocumentData*> document);
	FileNameSubject(const FileNameSubject &) = delete;
	FileNameSubject &operator=(const FileNameSubject &) = delete;
	~FileNameSubject();

private:
	DocumentData *_was = nullptr;

};

[[nodiscard]] FullMsgId CurrentFileNameItem();

[[nodiscard]] QString TemplatedFileName(
	not_null<Main::Session*> session,
	const QString &name,
	const QString &prefix);
[[nodiscard]] QString TemplatedPhotoPath(
	not_null<PhotoData*> photo,
	FullMsgId item,
	const QString &extension,
	const QString &directory);
[[nodiscard]] QString TemplatedPhotoDialogPath(
	not_null<PhotoData*> photo,
	FullMsgId item,
	const QString &extension);
[[nodiscard]] QString FileDialogDirectory();
[[nodiscard]] QString PreviewFileName(const QString &source, bool photo);

} // namespace Tele

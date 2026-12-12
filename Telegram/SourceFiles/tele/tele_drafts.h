#pragma once

#include "base/weak_ptr.h"
#include "data/data_drafts.h"
#include "data/data_msg_id.h"

#include <QtGui/QImage>

namespace Main {
class Session;
} // namespace Main

namespace Iv {
struct RichPage;
} // namespace Iv

namespace Data {
class Thread;
} // namespace Data

class History;
class DocumentData;

namespace Tele {

struct DraftsThread {
	PeerId peer = 0;
	MsgId topicRootId = 0;
	PeerId monoforumPeerId = 0;

	[[nodiscard]] static DraftsThread From(not_null<Data::Thread*> thread);

	explicit operator bool() const {
		return peer != 0;
	}
	friend inline auto operator<=>(
		const DraftsThread &,
		const DraftsThread &) = default;
	friend inline bool operator==(
		const DraftsThread &,
		const DraftsThread &) = default;
};

struct SavedDraftFile {
	QString name;
	QString stored;
	int64 size = 0;
	QByteArray thumbnail;
	bool spoiler = false;
	TextWithTags caption;
	int32 ttl = 0;
	int32 type = 0;
	QByteArray modifications;
	QString cover;
};

struct SavedDockedFile {
	SavedDraftFile file;
	QString path;
	int32 type = 0;
	SavedDraftFile cover;
	QByteArray modifications;
};

struct SavedDocked {
	std::vector<SavedDockedFile> files;
	int32 way = 0;
	int64 price = 0;
	bool collapsed = false;
	bool invert = false;
};

struct DockedKey {
	DraftsThread thread;
	bool scheduled = false;
	bool stashed = false;

	explicit operator bool() const {
		return bool(thread);
	}
	friend inline auto operator<=>(
		const DockedKey &,
		const DockedKey &) = default;
	friend inline bool operator==(
		const DockedKey &,
		const DockedKey &) = default;
};

struct DraftFileSource {
	QString path;
	QByteArray bytes;
	QImage image;
	QString name;
	QString reuse;
	int64 size = 0;
	QImage thumbnail;
	bool spoiler = false;
	TextWithTags caption;
	int32 ttl = 0;
	int32 type = 0;
	QByteArray modifications;
	std::shared_ptr<DraftFileSource> cover;
};

struct SavedDraft {
	uint64 id = 0;
	DraftsThread thread;
	QString name;
	TextWithTags text;
	FullReplyTo reply;
	Data::WebPageDraft webpage;
	std::vector<SavedDraftFile> files;
	std::shared_ptr<const Iv::RichPage> rich;
	QByteArray richData;
	int32 filesWay = 0;
	uint64 price = 0;
	bool invertCaption = false;
	bool discarded = false;
	TimeId created = 0;
	TimeId edited = 0;
};

class DraftsStore final : public base::has_weak_ptr {
public:
	explicit DraftsStore(not_null<Main::Session*> session);
	~DraftsStore();

	[[nodiscard]] not_null<Main::Session*> session() const;
	[[nodiscard]] const std::vector<SavedDraft> &list() const;
	[[nodiscard]] std::vector<SavedDraft> saved(DraftsThread thread) const;
	[[nodiscard]] int discardedCount(DraftsThread thread) const;
	[[nodiscard]] int savedCount(DraftsThread thread) const;
	[[nodiscard]] int savedCount() const;
	[[nodiscard]] const SavedDraft *find(uint64 id) const;
	[[nodiscard]] rpl::producer<> changes() const;

	uint64 add(SavedDraft draft);
	void update(SavedDraft draft);
	void remove(uint64 id);
	uint64 duplicate(uint64 id);

	void startEditing(
		DraftsThread thread,
		uint64 id,
		std::shared_ptr<Data::Draft> before,
		std::shared_ptr<Data::Draft> beforeRich);
	void stopEditing(DraftsThread thread);
	[[nodiscard]] uint64 editing(DraftsThread thread) const;
	[[nodiscard]] auto editingList() const
		-> std::vector<std::pair<DraftsThread, uint64>>;
	[[nodiscard]] std::shared_ptr<Data::Draft> editingBefore(
		DraftsThread thread) const;
	[[nodiscard]] std::shared_ptr<Data::Draft> editingBeforeRich(
		DraftsThread thread) const;
	[[nodiscard]] rpl::producer<> editingChanges() const;

	void addDiscarded(
		DraftsThread thread,
		TextWithTags text,
		FullReplyTo reply,
		Data::WebPageDraft webpage);
	void noteSent(PeerId peer);
	[[nodiscard]] bool sentSince(PeerId peer, crl::time when) const;
	void trackScheduled(not_null<History*> history);

	void importFiles(
		std::vector<DraftFileSource> sources,
		Fn<void(std::optional<std::vector<SavedDraftFile>>)> done);
	void exportFiles(
		std::vector<SavedDraftFile> files,
		Fn<void(QStringList)> done);
	[[nodiscard]] QString storedForExported(const QString &path) const;
	void rememberExportedEdits(
		const QString &path,
		const SavedDraftFile &file,
		const QString &coverPath);
	[[nodiscard]] std::optional<std::pair<SavedDraftFile, QString>>
		exportedEdits(const QString &path) const;
	void prepareView(std::vector<SavedDraftFile> files, Fn<void()> done);
	[[nodiscard]] QString viewPath(const QString &stored) const;
	[[nodiscard]] QImage viewPreview(const QString &key) const;
	[[nodiscard]] crl::time viewDuration(const QString &key) const;
	[[nodiscard]] QSize viewDimensions(const QString &key) const;
	[[nodiscard]] static QString ViewKey(const SavedDraftFile &file);
	[[nodiscard]] static bool ViewEdited(const SavedDraftFile &file);
	[[nodiscard]] bool fileMissing(const SavedDraftFile &file) const;
	[[nodiscard]] bool broken(const SavedDraft &draft) const;

	[[nodiscard]] const base::flat_map<DockedKey, SavedDocked> &docked() const;
	void setDocked(DockedKey key, SavedDocked docked);

private:
	[[nodiscard]] QString folder() const;
	[[nodiscard]] QString tempFolder() const;
	[[nodiscard]] QString generateStoredName() const;
	[[nodiscard]] uint64 generateId() const;
	void read();
	void write();
	void readDocked();
	void writeDocked();
	void wipe();
	void changed();
	void collectGarbage();
	bool prune();

	const not_null<Main::Session*> _session;
	std::vector<SavedDraft> _list;
	struct Editing {
		uint64 id = 0;
		std::shared_ptr<Data::Draft> before;
		std::shared_ptr<Data::Draft> beforeRich;
	};

	base::flat_map<DraftsThread, Editing> _editing;
	rpl::event_stream<> _editingChanges;
	base::flat_set<QString> _importing;
	base::flat_map<QString, QString> _exported;
	base::flat_map<QString, std::pair<SavedDraftFile, QString>> _edits;
	base::flat_map<QString, QString> _viewPaths;
	base::flat_map<QString, QImage> _viewPreviews;
	base::flat_map<QString, crl::time> _viewDurations;
	base::flat_map<QString, QSize> _viewDimensions;
	base::flat_set<QString> _viewPreparing;
	base::flat_map<PeerId, crl::time> _sent;
	base::flat_map<not_null<History*>, int> _scheduled;
	base::flat_map<DockedKey, SavedDocked> _docked;
	rpl::event_stream<> _changes;
	rpl::lifetime _lifetime;

};

[[nodiscard]] DraftsStore &Drafts(not_null<Main::Session*> session);
[[nodiscard]] QByteArray DraftThumbnail(const QImage &image);
void MarkDraftVideoStill(not_null<DocumentData*> document);
[[nodiscard]] bool DraftVideoStill(not_null<const DocumentData*> document);
void AppendDraftVideoStatus(
	not_null<const DocumentData*> document,
	QString &text);
[[nodiscard]] Data::Thread *ResolveDraftsThread(
	not_null<Main::Session*> session,
	DraftsThread thread);
[[nodiscard]] QString DraftsThreadName(
	not_null<Main::Session*> session,
	DraftsThread thread);
bool AssignRichDraft(
	not_null<Main::Session*> session,
	SavedDraft &draft,
	std::shared_ptr<const Iv::RichPage> page);
[[nodiscard]] FullReplyTo NormalizeDraftReply(
	FullReplyTo reply,
	DraftsThread thread);

} // namespace Tele

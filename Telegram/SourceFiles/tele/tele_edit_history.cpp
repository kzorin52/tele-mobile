#include "tele/tele_edit_history.h"

#include "base/unixtime.h"
#include "data/data_document.h"
#include "data/data_groups.h"
#include "data/data_media_types.h"
#include "data/data_photo.h"
#include "data/data_poll.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "main/main_session.h"
#include "tele/tele_edit_history_section.h"
#include "tele/tele_kept_store.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_menu_icons.h"

namespace Tele {
namespace {

struct Version {
	EditContent content;
	FullMsgId snapshot;
	TimeId date = 0;
	bool original = false;
};

struct Record {
	std::vector<Version> versions;
	TimeId since = 0;
	bool original = false;
};

struct SessionState {
	base::flat_map<not_null<const HistoryItem*>, Record> records;
	rpl::event_stream<not_null<const HistoryItem*>> changes;
	rpl::lifetime lifetime;
};

struct State {
	State();

	base::flat_map<
		not_null<Main::Session*>,
		std::unique_ptr<SessionState>> sessions;
	rpl::lifetime lifetime;
};

[[nodiscard]] State &Get() {
	static State state;
	return state;
}

void DestroySnapshots(
		not_null<Main::Session*> session,
		const std::vector<FullMsgId> &ids) {
	for (const auto &id : ids) {
		if (const auto item = session->data().message(id)) {
			item->destroy();
		}
	}
}

void DestroySnapshotsLater(
		not_null<Main::Session*> session,
		std::vector<FullMsgId> ids) {
	if (ids.empty()) {
		return;
	}
	crl::on_main(session.get(), [=] {
		DestroySnapshots(session, ids);
	});
}

[[nodiscard]] std::vector<FullMsgId> SnapshotIds(const Record &record) {
	auto result = std::vector<FullMsgId>();
	result.reserve(record.versions.size());
	for (const auto &version : record.versions) {
		result.push_back(version.snapshot);
	}
	return result;
}

State::State() {
	EditHistoryValue(
	) | rpl::on_next([=](bool enabled) {
		if (enabled) {
			return;
		}
		auto taken = base::take(sessions);
		for (const auto &[session, state] : taken) {
			auto ids = std::vector<FullMsgId>();
			for (const auto &[item, record] : state->records) {
				const auto list = SnapshotIds(record);
				ids.insert(end(ids), begin(list), end(list));
			}
			DestroySnapshots(session, ids);
		}
	}, lifetime);
}

[[nodiscard]] SessionState &Sessions(not_null<Main::Session*> session) {
	auto &sessions = Get().sessions;
	const auto i = sessions.find(session);
	if (i != end(sessions)) {
		return *i->second;
	}
	const auto state = sessions.emplace(
		session,
		std::make_unique<SessionState>()).first->second.get();
	session->data().itemRemoved(
	) | rpl::on_next([=](not_null<const HistoryItem*> item) {
		const auto i = state->records.find(item);
		if (i == end(state->records)) {
			return;
		}
		auto ids = SnapshotIds(i->second);
		state->records.erase(i);
		ForgetEditVersions(item);
		DestroySnapshotsLater(session, std::move(ids));
	}, state->lifetime);
	session->lifetime().add([=] {
		Get().sessions.remove(session);
	});
	return *state;
}

[[nodiscard]] Record *FindRecord(not_null<const HistoryItem*> item) {
	auto &sessions = Get().sessions;
	const auto session = not_null<Main::Session*>(
		&item->history()->session());
	const auto i = sessions.find(session);
	if (i == end(sessions)) {
		return nullptr;
	}
	auto &records = i->second->records;
	const auto j = records.find(item);
	return (j != end(records)) ? &j->second : nullptr;
}

[[nodiscard]] QString DocumentDescription(not_null<DocumentData*> document) {
	if (document->isVideoMessage()) {
		return u"video message"_q;
	} else if (document->isVoiceMessage()) {
		return u"voice message"_q;
	} else if (document->sticker()) {
		return u"sticker"_q;
	} else if (document->isAnimation()) {
		return u"GIF"_q;
	} else if (document->isVideoFile()) {
		return u"video"_q;
	}
	const auto name = document->filename();
	return !name.isEmpty()
		? name
		: document->isAudioFile()
		? u"audio"_q
		: u"file"_q;
}

[[nodiscard]] EditContent Read(not_null<const HistoryItem*> item) {
	auto result = EditContent{ .text = item->originalText() };
	const auto media = item->media();
	if (!media || media->webpage()) {
		return result;
	} else if (const auto photo = media->photo()) {
		result.media = u"photo"_q;
		result.mediaId = photo->id;
	} else if (const auto document = media->document()) {
		result.media = DocumentDescription(document);
		result.mediaId = document->id;
	} else if (const auto poll = media->poll()) {
		result.media = u"poll"_q;
		result.mediaId = poll->id;
	} else if (media->location()) {
		result.media = u"location"_q;
	} else if (media->sharedContact()) {
		result.media = u"contact"_q;
	} else if (media->todolist()) {
		result.media = u"checklist"_q;
	} else {
		result.media = u"media"_q;
	}
	return result;
}

void Persist(not_null<const HistoryItem*> item, const Record &record) {
	auto &owner = item->history()->owner();
	auto result = KeptEditRecord{
		.since = record.since,
		.original = record.original,
	};
	for (const auto &version : record.versions) {
		if (const auto snapshot = owner.message(version.snapshot)) {
			result.versions.push_back({
				.item = snapshot,
				.date = version.date,
				.original = version.original,
			});
		}
	}
	StoreEditVersions(item, result);
}

[[nodiscard]] Record *FindOrRestore(not_null<const HistoryItem*> item) {
	if (const auto record = FindRecord(item)) {
		return record;
	}
	const auto restored = RestoreEditVersions(item);
	if (!restored) {
		return nullptr;
	}
	auto record = Record{
		.since = restored->since,
		.original = restored->original,
	};
	for (const auto &version : restored->versions) {
		record.versions.push_back({
			.content = Read(version.item),
			.snapshot = version.item->fullId(),
			.date = version.date,
			.original = version.original,
		});
	}
	auto &records = Sessions(&item->history()->session()).records;
	return &records.emplace(item, std::move(record)).first->second;
}

[[nodiscard]] bool Same(const EditContent &a, const EditContent &b) {
	return (a.media == b.media)
		&& (a.mediaId == b.mediaId)
		&& (a.text == b.text);
}

[[nodiscard]] TimeId EditDate(not_null<const HistoryItem*> item) {
	const auto edited = item->Get<HistoryMessageEdited>();
	return edited ? edited->date : TimeId();
}

[[nodiscard]] bool Capturable(not_null<const HistoryItem*> item) {
	return !item->isService()
		&& (item->isHistoryEntry() || item->isScheduled());
}

[[nodiscard]] Record *Versions(not_null<const HistoryItem*> item) {
	if (!EditHistory()) {
		return nullptr;
	}
	const auto record = FindOrRestore(item);
	if (!record) {
		return nullptr;
	}
	const auto current = Read(item);
	auto &versions = record->versions;
	auto dropped = std::vector<FullMsgId>();
	while (!versions.empty() && Same(versions.back().content, current)) {
		record->since = versions.back().date;
		record->original = versions.back().original;
		dropped.push_back(versions.back().snapshot);
		versions.pop_back();
	}
	if (!dropped.empty()) {
		const auto session = &item->history()->session();
		DestroySnapshotsLater(session, std::move(dropped));
		Persist(item, *record);
		Sessions(session).changes.fire_copy(item);
	}
	return versions.empty() ? nullptr : record;
}

[[nodiscard]] HistoryItem *FindTarget(not_null<HistoryItem*> item) {
	if (Versions(item)) {
		return item;
	}
	const auto group = item->history()->owner().groups().find(item);
	if (group) {
		for (const auto &part : group->items) {
			if (Versions(part)) {
				return part;
			}
		}
	}
	return nullptr;
}

} // namespace

EditCapture::EditCapture(not_null<HistoryItem*> item) {
	if (!EditHistory() || !Capturable(item) || item->isEditingMedia()) {
		return;
	}
	_item = item;
	_before = Read(item);
	_editDate = EditDate(item);
	const auto record = FindOrRestore(item);
	const auto date = record
		? record->since
		: _editDate
		? _editDate
		: item->date();
	_snapshot = MakeEditVersionCopy(item, date)->fullId();
}

EditCapture::~EditCapture() {
	if (!_item) {
		return;
	}
	const auto item = not_null<HistoryItem*>(_item);
	const auto session = &item->history()->session();
	if (!EditHistory() || !Capturable(item) || Same(_before, Read(item))) {
		DestroySnapshotsLater(session, { _snapshot });
		return;
	}
	auto &state = Sessions(session);
	auto &records = state.records;
	auto i = records.find(item);
	if (i == end(records)) {
		i = records.emplace(item, Record{
			.since = _editDate ? _editDate : item->date(),
			.original = !_editDate,
		}).first;
	}
	auto &record = i->second;
	record.versions.push_back({
		.content = std::move(_before),
		.snapshot = _snapshot,
		.date = record.since,
		.original = record.original,
	});
	const auto editDate = EditDate(item);
	record.since = (editDate > 0 && editDate != _editDate)
		? editDate
		: base::unixtime::now();
	record.original = false;
	Persist(item, record);
	state.changes.fire_copy(item);
}

not_null<HistoryItem*> MakeEditVersionCopy(
		not_null<HistoryItem*> source,
		TimeId date) {
	const auto history = source->history();
	const auto from = source->from();
	auto flags = MessageFlags(MessageFlag::FakeHistoryItem);
	if (source->out()) {
		flags |= MessageFlag::Outgoing;
	}
	if (source->isPost()) {
		flags |= MessageFlag::Post;
	}
	if (from != history->peer) {
		flags |= MessageFlag::HasFromId;
	}
	const auto result = history->makeMessage({
		.id = history->nextNonHistoryEntryId(),
		.flags = flags,
		.from = from->id,
		.date = date,
		.ignoreForwardFrom = true,
	}, source);
	const auto &text = source->originalText();
	if (!source->richPage()
		&& !text.empty()
		&& result->originalText() != text) {
		result->setText(text);
	}
	return result;
}

std::vector<EditVersion> EditVersions(not_null<HistoryItem*> item) {
	const auto record = Versions(item);
	if (!record) {
		return {};
	}
	auto &owner = item->history()->owner();
	auto result = std::vector<EditVersion>();
	result.reserve(record->versions.size() + 1);
	for (const auto &version : record->versions) {
		if (const auto snapshot = owner.message(version.snapshot)) {
			result.push_back({
				.item = snapshot,
				.content = version.content,
				.date = version.date,
				.original = version.original,
			});
		}
	}
	if (result.empty()) {
		return {};
	}
	result.push_back({
		.item = item,
		.content = Read(item),
		.date = record->since,
		.original = record->original,
		.current = true,
	});
	return result;
}

rpl::producer<> EditVersionsChanges(not_null<HistoryItem*> item) {
	const auto raw = item.get();
	return Sessions(
		&item->history()->session()
	).changes.events(
	) | rpl::filter([=](not_null<const HistoryItem*> changed) {
		return (changed.get() == raw);
	}) | rpl::to_empty;
}

void AddEditHistoryAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionNavigation*> navigation,
		HistoryItem *item) {
	const auto target = item ? FindTarget(item) : nullptr;
	if (!target) {
		return;
	}
	const auto history = target->history();
	const auto itemId = target->fullId();
	const auto controller = navigation->parentController();
	menu->addAction(Lower(u"Edit history"_q), [=] {
		controller->showSection(
			std::make_shared<EditHistoryMemento>(history, itemId));
	}, &st::menuIconGroupLog);
}

} // namespace Tele

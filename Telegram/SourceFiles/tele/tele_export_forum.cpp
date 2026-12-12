#include "tele/tele_export_forum.h"

#include "apiwrap.h"
#include "base/call_delayed.h"
#include "core/application.h"
#include "data/data_channel.h"
#include "data/data_forum.h"
#include "data/data_forum_topic.h"
#include "export/export_manager.h"
#include "export/export_settings.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "tele/tele_kept_chats.h"
#include "tele/tele_lowercase.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "window/window_session_controller.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

namespace Tele {
namespace {

constexpr auto kTopicsPerPage = 100;
constexpr auto kFolderNameLimit = 64;

struct TopicsLoader {
	base::weak_ptr<Data::Forum> forum;
	base::weak_ptr<Window::SessionController> controller;
	Data::ForumOffsets offsets;
	base::flat_set<int32> seen;
	std::vector<ExportForumTopic> topics;
};

[[nodiscard]] bool CanExportForum(not_null<ChannelData*> channel) {
	if (!channel->allowsForwarding() || IsKeptChat(channel)) {
		return false;
	} else if (!channel->amIn() && channel->invitePeekExpires()) {
		return false;
	}
	return true;
}

[[nodiscard]] bool ReservedFolderName(const QString &name) {
	const auto upper = name.toUpper();
	static const auto kReserved = std::array{
		u"CON"_q, u"PRN"_q, u"AUX"_q, u"NUL"_q,
	};
	if (ranges::contains(kReserved, upper)) {
		return true;
	} else if (upper.size() == 4
		&& (upper.startsWith(u"COM"_q) || upper.startsWith(u"LPT"_q))
		&& upper[3] >= '1'
		&& upper[3] <= '9') {
		return true;
	}
	return false;
}

[[nodiscard]] QString FolderName(const QString &title, int32 rootId) {
	static const auto kForbidden = u"<>:\"/\\|?*#%&."_q;
	auto result = QString();
	result.reserve(title.size());
	for (const auto ch : title) {
		const auto code = ch.unicode();
		result.append((code < 0x20 || code == 0x7F || kForbidden.contains(ch))
			? QChar('_')
			: ch);
	}
	result = result.simplified();
	if (result.size() > kFolderNameLimit) {
		result.truncate(kFolderNameLimit);
		if (result.back().isHighSurrogate()) {
			result.chop(1);
		}
		result = result.trimmed();
	}
	if (result.isEmpty()) {
		result = u"Topic %1"_q.arg(rootId);
	} else if (ReservedFolderName(result)) {
		result.append('_');
	}
	return result;
}

void AssignFolders(std::vector<ExportForumTopic> &topics) {
	auto used = base::flat_set<QString>();
	for (auto &topic : topics) {
		const auto name = FolderName(topic.title, topic.rootId);
		auto unique = name;
		for (auto index = 2; used.contains(unique.toLower()); ++index) {
			unique = name + u" (%1)"_q.arg(index);
		}
		used.emplace(unique.toLower());
		topic.relativePath = u"topics/"_q + unique + '/';
	}
}

void Finish(const std::shared_ptr<TopicsLoader> &loader) {
	const auto forum = loader->forum.get();
	if (!forum) {
		return;
	}
	auto topics = std::move(loader->topics);
	if (topics.empty()) {
		return;
	}
	const auto name = forum->peer()->name();
	topics.push_back({
		.rootId = kExportForumMigratedRootId,
		.title = u"%1 (before topics)"_q.arg(name),
		.shownTitle = Lower(u"%1 (before topics)"_q).arg(name),
	});
	ranges::sort(topics, ranges::less(), &ExportForumTopic::rootId);
	AssignFolders(topics);
	Core::App().exportManager().startForum(forum->peer(), std::move(topics));
}

void RequestPage(std::shared_ptr<TopicsLoader> loader) {
	const auto forum = loader->forum.get();
	if (!forum) {
		return;
	}
	forum->session().api().request(MTPmessages_GetForumTopics(
		MTP_flags(0),
		forum->peer()->input(),
		MTPstring(),
		MTPlong(),
		MTPBool(),
		MTP_int(loader->offsets.date),
		MTP_int(loader->offsets.id),
		MTP_int(loader->offsets.topicId),
		MTP_int(kTopicsPerPage)
	)).done([=](const MTPmessages_ForumTopics &result) {
		const auto forum = loader->forum.get();
		if (!forum) {
			return;
		}
		const auto previous = loader->offsets;
		const auto applied = forum->applyReceivedTopics(result, [&](
				not_null<Data::ForumTopic*> topic) {
			if (const auto last = topic->lastServerMessage()) {
				loader->offsets.date = last->date();
				loader->offsets.id = last->id;
			}
			loader->offsets.topicId = topic->rootId();
			const auto rootId = int32(topic->rootId().bare);
			if (topic->creating()
				|| IsKeptThread(topic)
				|| !loader->seen.emplace(rootId).second) {
				return;
			}
			loader->topics.push_back({
				.rootId = rootId,
				.title = topic->title(),
				.shownTitle = topic->title(),
			});
		});
		if (!applied) {
			return;
		}
		const auto &data = result.data();
		if (data.vtopics().v.isEmpty()
			|| int(loader->seen.size()) >= data.vcount().v
			|| loader->offsets == previous) {
			Finish(loader);
		} else {
			RequestPage(loader);
		}
	}).fail([=](const MTP::Error &error) {
		if (const auto strong = loader->controller.get()) {
			strong->showToast(LowerOnly(error.type()));
		}
	}).send();
}

void StartForumExport(
		not_null<Window::SessionController*> controller,
		not_null<Data::Forum*> forum) {
	if (Core::App().exportManager().inProgress()) {
		Core::App().exportManager().start(forum->peer());
		return;
	}
	const auto loader = std::make_shared<TopicsLoader>();
	loader->forum = base::make_weak(forum);
	loader->controller = base::make_weak(controller);
	RequestPage(loader);
}

} // namespace

bool AddExportForumAction(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		const Ui::Menu::MenuCallback &addAction) {
	const auto channel = peer->asChannel();
	if (!channel || !channel->isForum()) {
		return false;
	} else if (!CanExportForum(channel)) {
		return true;
	}
	const auto weak = base::make_weak(controller);
	addAction(tr::lng_profile_export_chat(tr::now), [=] {
		base::call_delayed(st::defaultPopupMenu.showDuration, [=] {
			if (const auto strong = weak.get()) {
				if (const auto forum = channel->forum()) {
					StartForumExport(strong, forum);
				}
			}
		});
	}, &st::menuIconExport);
	return true;
}

Export::Settings ExportForumWriterSettings(
		const Export::Settings &settings) {
	auto result = base::duplicate(settings);
	result.singlePeer = MTP_inputPeerEmpty();
	return result;
}

} // namespace Tele

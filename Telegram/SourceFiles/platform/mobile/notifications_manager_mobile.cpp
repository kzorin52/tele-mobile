/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/mobile/notifications_manager_mobile.h"

#include "api/api_updates.h"
#include "base/qt_signal_producer.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_forum_topic.h"
#include "data/data_histories.h"
#include "data/data_peer.h"
#include "data/data_saved_sublist.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "mtproto/facade.h"
#include "platform/mobile/push_mobile.h"
#include "platform/mobile/push_payload_mobile.h"
#include "platform/mobile/pushed_calls_mobile.h"
#include "platform/mobile/unsent_reply_mobile.h"
#include "platform/platform_lifecycle.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/tele_demo.h"
#include "tele/tele_lowercase.h"
#include "window/notifications_manager_default.h"
#include "window/notifications_utilities.h"

#include <QtGui/QGuiApplication>

namespace Platform::Notifications {
namespace {

constexpr auto kAskDelay = 3 * crl::time(1000);
constexpr auto kWaitStep = crl::time(200);
constexpr auto kWaitChecks = 75;
constexpr auto kUserpicSize = 192;
constexpr auto kKeepRunning = 20 * crl::time(1000);

using MobileNotifications::NotificationId;
using MobileNotifications::Permission;
using ResponseType = MobileNotifications::Response::Type;

[[nodiscard]] bool Foreground() {
	return QGuiApplication::applicationState() == Qt::ApplicationActive;
}

[[nodiscard]] QImage PrepareUserpic(
		not_null<PeerData*> peer,
		Ui::PeerUserpicView &view) {
	return (peer->isSelf() || peer->isRepliesChat())
		? Window::Notifications::GenerateUserpic(peer, view)
		: PeerData::GenerateUserpicImage(peer, view, kUserpicSize, 0);
}

[[nodiscard]] bool SameSession(
		const NotificationId &id,
		not_null<Main::Session*> session) {
	const auto value = id.contextId.sessionId;
	return !value
		|| (value == session->uniqueId())
		|| (value == session->userId().bare);
}

[[nodiscard]] Main::Session *ResolveSession(const NotificationId &id) {
	if (const auto exact = PushSession(id.contextId.sessionId)) {
		return exact;
	} else if (id.contextId.sessionId) {
		return nullptr;
	}
	const auto &domain = Core::App().domain();
	const auto active = domain.started()
		? domain.active().maybeSession()
		: nullptr;
	const auto known = [&](Main::Session *session) {
		return session
			&& session->data().peerLoaded(id.contextId.peerId);
	};
	if (!known(active)) {
		for (const auto &[index, account] : domain.accounts()) {
			if (known(account->maybeSession())) {
				return account->maybeSession();
			}
		}
	}
	return active;
}

void ApplyCallUpdates(
		not_null<Main::Session*> session,
		const QByteArray &bytes) {
	auto from = reinterpret_cast<const mtpPrime*>(bytes.constData());
	const auto end = from + (bytes.size() / sizeof(mtpPrime));
	auto updates = MTPUpdates();
	if (updates.read(from, end)) {
		session->updates().applyUpdates(updates);
	} else {
		LOG(("Push Error: Could not read the updates of a call."));
	}
}

} // namespace

bool SkipToastForCustom() {
	return false;
}

void MaybePlaySoundForCustom(Fn<void()> playSound) {
	playSound();
}

void MaybeFlashBounceForCustom(Fn<void()> flashBounce) {
}

bool WaitForInputForCustom() {
	return false;
}

bool Supported() {
	return true;
}

bool Enforced() {
	return true;
}

bool ByDefault() {
	return true;
}

bool VolumeSupported() {
	return true;
}

void Create(Window::Notifications::System *system) {
	system->setManager([=] { return std::make_unique<Manager>(system); });
}

Manager::Manager(not_null<Window::Notifications::System*> system)
: NativeManager(system)
, _banners(std::make_unique<Window::Notifications::Default::Manager>(system))
, _push(std::make_unique<Push>())
, _waitTimer([=] { checkWaiting(); })
, _askTimer([=] { askPermission(); }) {
	Core::App().unreadBadgeChanges(
	) | rpl::on_next([=] {
		MobileNotifications::SetBadge(Core::App().unreadBadge());
	}, _lifetime);

	Core::App().passcodeLockChanges(
	) | rpl::filter(!rpl::mappers::_1) | rpl::on_next([=] {
		checkWaiting();
	}, _lifetime);

	base::qt_signal_producer(
		qGuiApp,
		&QGuiApplication::applicationStateChanged
	) | rpl::filter(
		rpl::mappers::_1 == Qt::ApplicationSuspended
	) | rpl::on_next([=] {
		keepRunning();
	}, _lifetime);

	rpl::merge(
		Core::App().domain().activeSessionChanges() | rpl::to_empty,
		MobileNotifications::PermissionValue() | rpl::to_empty,
		base::qt_signal_producer(
			qGuiApp,
			&QGuiApplication::applicationStateChanged
		) | rpl::to_empty
	) | rpl::on_next([=] {
		_askTimer.callOnce(kAskDelay);
	}, _lifetime);

	MobileNotifications::SetResponseHandler(crl::guard(this, [=](
			Response &&response) {
		handle(std::move(response));
	}));
	MobilePush::SetPayloadHandler(crl::guard(this, [=](
			MobilePush::Payload &&payload) {
		handlePush(ParsePushPayload(payload.data));
		WakeInBackground(std::move(payload.done));
	}));
}

Manager::~Manager() {
	MobileNotifications::SetResponseHandler(nullptr);
	MobilePush::SetPayloadHandler(nullptr);
}

void Manager::keepRunning() {
	if (!Core::App().settings().desktopNotify()) {
		return;
	}
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		const auto session = account->maybeSession();
		if (session && !_push->deliversFor(session->uniqueId())) {
			crl::on_main(this, [] {
				WakeInBackground(nullptr, kKeepRunning);
			});
			return;
		}
	}
}

void Manager::askPermission() {
	const auto &domain = Core::App().domain();
	if (Tele::Demo::Active()
		|| !Foreground()
		|| !domain.started()
		|| !domain.active().sessionExists()
		|| Core::App().passcodeLocked()) {
		return;
	}
	MobileNotifications::PermissionValue(
	) | rpl::take(1) | rpl::on_next([](Permission permission) {
		if (permission == Permission::Unknown) {
			MobileNotifications::RequestPermission();
		}
	}, _lifetime);
}

void Manager::doShowNotification(NotificationFields &&fields) {
	if (Foreground()) {
		_banners->clearAll();
		_banners->showNotification(std::move(fields));
		return;
	}
	const auto session = &fields.item->history()->session();
	if (!_push->deliversFor(session->uniqueId())) {
		NativeManager::doShowNotification(std::move(fields));
	}
}

void Manager::doShowNativeNotification(
		NotificationInfo &&info,
		Ui::PeerUserpicView &userpicView) {
	const auto peer = info.peer;
	MobileNotifications::Show({
		.id = {
			.contextId = {
				.sessionId = peer->session().uniqueId(),
				.peerId = peer->id,
				.topicRootId = info.topicRootId,
				.monoforumPeerId = info.monoforumPeerId,
			},
			.msgId = info.itemId,
		},
		.title = info.title,
		.subtitle = info.subtitle,
		.text = info.message,
		.userpic = (info.options.hideNameAndPhoto
			? QImage()
			: PrepareUserpic(peer, userpicView)),
		.sound = info.sound ? info.sound() : Media::Audio::LocalSound(),
		.reply = !info.options.hideReplyButton,
		.markAsRead = !info.options.hideMarkAsRead,
	});
}

void Manager::doUpdateAll() {
	_banners->updateAll();
}

void Manager::doClearAll() {
	_banners->clearAll();
	MobileNotifications::Remove([](const NotificationId &) { return true; });
}

void Manager::doClearAllFast() {
	_banners->clearAllFast();
	if (!Core::Quitting()) {
		MobileNotifications::Remove([](const NotificationId &) {
			return true;
		});
	}
}

void Manager::doClearFromItem(not_null<HistoryItem*> item) {
	_banners->clearFromItem(item);
	const auto user = item->history()->session().userId().bare;
	MobileNotifications::Remove([
		=,
		session = item->history()->session().uniqueId(),
		peer = item->history()->peer->id,
		msgId = item->id
	](const NotificationId &id) {
		const auto from = id.contextId.sessionId;
		return (!from || from == session || from == user)
			&& (id.contextId.peerId == peer)
			&& (id.msgId == msgId);
	});
}

void Manager::doClearFromTopic(not_null<Data::ForumTopic*> topic) {
	_banners->clearFromTopic(topic);
	const auto session = &topic->session();
	MobileNotifications::Remove([
		weak = base::make_weak(session),
		peer = topic->history()->peer->id,
		rootId = topic->rootId()
	](const NotificationId &id) {
		const auto strong = weak.get();
		return strong
			&& SameSession(id, strong)
			&& (id.contextId.peerId == peer)
			&& (id.contextId.topicRootId == rootId);
	});
}

void Manager::doClearFromSublist(not_null<Data::SavedSublist*> sublist) {
	_banners->clearFromSublist(sublist);
	MobileNotifications::Remove([
		context = SublistContextId(sublist)
	](const NotificationId &id) {
		return (id.contextId.sessionId == context.sessionId)
			&& (id.contextId.peerId == context.peerId)
			&& (id.contextId.monoforumPeerId == context.monoforumPeerId);
	});
}

void Manager::doClearFromHistory(not_null<History*> history) {
	_banners->clearFromHistory(history);
	MobileNotifications::Remove([
		weak = base::make_weak(&history->session()),
		peer = history->peer->id
	](const NotificationId &id) {
		const auto strong = weak.get();
		return strong
			&& SameSession(id, strong)
			&& (id.contextId.peerId == peer);
	});
}

void Manager::doClearFromSession(not_null<Main::Session*> session) {
	_banners->clearFromSession(session);
	MobileNotifications::Remove([
		unique = session->uniqueId(),
		user = session->userId().bare
	](const NotificationId &id) {
		return (id.contextId.sessionId == unique)
			|| (id.contextId.sessionId == user);
	});
}

bool Manager::doSkipToast() const {
	return false;
}

void Manager::doMaybePlaySound(Fn<void()> playSound) {
	if (Foreground()) {
		playSound();
	}
}

void Manager::doMaybeFlashBounce(Fn<void()> flashBounce) {
}

void Manager::handle(Response &&response) {
	if (response.type != ResponseType::Open) {
		WakeInBackground(base::take(response.done));
	} else if (const auto done = base::take(response.done)) {
		done();
	}
	if (response.type == ResponseType::Open && !response.tag.isEmpty()) {
		_waiting.erase(ranges::remove_if(_waiting, [&](const Waiting &entry) {
			return (entry.response.type == ResponseType::Open)
				&& (entry.response.tag == response.tag);
		}), end(_waiting));
	}
	_waiting.push_back({ std::move(response) });
	checkWaiting();
}

void Manager::checkWaiting() {
	const auto now = crl::now();
	const auto offline = [](const Response &response) {
		const auto session = ResolveSession(response.id);
		return session
			&& (session->mtp().dcstate() != MTP::ConnectedState);
	};
	auto list = base::take(_waiting);
	for (auto &entry : list) {
		if (Core::App().passcodeLocked() || offline(entry.response)) {
			entry.checks = 0;
		} else {
			++entry.checks;
		}
		if (!apply(entry.response, entry.checks > kWaitChecks)) {
			_waiting.push_back(std::move(entry));
		}
	}
	for (auto &call : base::take(_waitingCalls)) {
		if (const auto session = ResolveSession(call.id)) {
			ApplyCallUpdates(session, call.updates);
		} else if (now < call.till) {
			_waitingCalls.push_back(std::move(call));
		}
	}
	if ((_waiting.empty() && _waitingCalls.empty())
		|| Core::App().passcodeLocked()) {
		_waitTimer.cancel();
	} else if (!_waitTimer.isActive()) {
		_waitTimer.callEach(kWaitStep);
	}
}

bool Manager::apply(const Response &response, bool lastChance) {
	if (Core::App().passcodeLocked()) {
		return false;
	}
	const auto session = ResolveSession(response.id);
	const auto peerId = response.id.contextId.peerId;
	if (!session || !peerId || !session->data().peerLoaded(peerId)) {
		if (lastChance) {
			LOG(("Notification Error: No chat for a notification response."));
			if (!response.text.isEmpty() && !stillSending(response.tag)) {
				WarnReplyNotSent(response);
			}
		}
		return lastChance;
	}
	auto id = response.id;
	id.contextId.sessionId = session->uniqueId();
	switch (response.type) {
	case ResponseType::Open:
		if (response.text.isEmpty() || stillSending(response.tag)) {
			notificationActivated(id);
			if (_sent.contains(response.tag)) {
				MobileNotifications::Cancel(response.tag);
			}
		} else {
			notificationActivated(id, { .draft = { response.text } });
			MobileNotifications::Cancel(response.tag);
		}
		break;
	case ResponseType::Reply:
		sendReply(session, id, response);
		break;
	case ResponseType::MarkAsRead:
		session->data().histories().readInboxTill(
			session->data().history(peerId),
			id.msgId);
		break;
	}
	return true;
}

void Manager::sendReply(
		not_null<Main::Session*> session,
		const NotificationId &id,
		const Response &response) {
	const auto data = &session->data();
	const auto history = data->history(id.contextId.peerId);
	auto ids = std::vector<FullMsgId>();
	auto adding = rpl::lifetime();
	data->newItemAdded(
	) | rpl::on_next([&](not_null<HistoryItem*> item) {
		if (item->history() == history && item->isSending()) {
			ids.push_back(item->fullId());
		}
	}, adding);
	notificationReplied(id, { response.text, {} });
	adding.destroy();
	const auto weak = base::make_weak(session);
	const auto held = [=, peerId = history->peer->id] {
		const auto strong = weak.get();
		return strong && Tele::Scripting::ScriptsHoldSend(strong, peerId);
	};
	if (ids.empty() && !held()) {
		WarnReplyNotSent(response);
		return;
	}
	const auto tag = response.tag;
	const auto finished = [=](FullMsgId itemId) {
		crl::on_main(this, [=] { replySent(tag, itemId); });
	};
	auto &entry = _sending[tag];
	entry.ids = std::move(ids);
	entry.held = held;
	if (entry.ids.empty()) {
		data->newItemAdded(
		) | rpl::filter([=](not_null<HistoryItem*> item) {
			return item->history() == history && item->isSending();
		}) | rpl::take(1) | rpl::on_next([=](not_null<HistoryItem*> item) {
			if (const auto i = _sending.find(tag); i != end(_sending)) {
				i->second.ids.push_back(item->fullId());
			}
		}, entry.lifetime);
	}
	data->itemIdChanged(
	) | rpl::on_next([=](const Data::Session::IdChange &change) {
		finished({ change.newId.peer, change.oldId });
	}, entry.lifetime);
	data->itemRemoved(
	) | rpl::on_next([=](not_null<const HistoryItem*> item) {
		finished(item->fullId());
	}, entry.lifetime);
}

void Manager::replySent(const QString &tag, FullMsgId itemId) {
	const auto i = _sending.find(tag);
	if (i == end(_sending)) {
		return;
	}
	auto &ids = i->second.ids;
	const auto sent = ranges::remove(ids, itemId);
	if (sent == end(ids)) {
		return;
	}
	ids.erase(sent, end(ids));
	if (ids.empty()) {
		_sending.erase(i);
		_sent.emplace(tag);
		MobileNotifications::Cancel(tag);
	}
}

bool Manager::stillSending(const QString &tag) const {
	const auto i = _sending.find(tag);
	return _sent.contains(tag)
		|| (i != end(_sending)
			&& (!i->second.ids.empty() || i->second.held()))
		|| ranges::any_of(_waiting, [&](const Waiting &entry) {
			return (entry.response.type == ResponseType::Reply)
				&& (entry.response.tag == tag);
		});
}

void Manager::handlePush(const PushPayload &payload) {
	const auto session = ResolveSession(payload.id);
	if (!session) {
		if (!payload.call.updates.isEmpty()) {
			_waitingCalls.push_back({
				.id = payload.id,
				.updates = payload.call.updates,
				.till = crl::now() + kPushedCallLimit,
			});
			checkWaiting();
		}
		return;
	}
	const auto peer = payload.id.contextId.peerId;
	const auto weak = base::make_weak(session);
	const auto remove = [&](Fn<bool(MsgId)> filter) {
		MobileNotifications::Remove([=](const NotificationId &id) {
			const auto strong = weak.get();
			return strong
				&& SameSession(id, strong)
				&& (id.contextId.peerId == peer)
				&& filter(id.msgId);
		});
	};
	if (payload.type == u"READ_HISTORY"_q) {
		remove([till = payload.readTill](MsgId id) { return id <= till; });
	} else if (payload.type == u"MESSAGE_DELETED"_q) {
		remove([list = payload.messages](MsgId id) {
			return ranges::contains(list, id);
		});
	} else if (!payload.call.updates.isEmpty()) {
		ApplyCallUpdates(session, payload.call.updates);
	}
}

} // namespace Platform::Notifications

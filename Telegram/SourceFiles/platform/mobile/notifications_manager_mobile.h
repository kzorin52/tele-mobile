/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/timer.h"
#include "base/weak_ptr.h"
#include "platform/platform_mobile_notifications.h"
#include "platform/platform_notifications_manager.h"

namespace Window::Notifications::Default {
class Manager;
} // namespace Window::Notifications::Default

namespace Platform {

class Push;
struct PushPayload;

namespace Notifications {

class Manager final
	: public Window::Notifications::NativeManager
	, public base::has_weak_ptr {
public:
	explicit Manager(not_null<Window::Notifications::System*> system);
	~Manager();

protected:
	void doShowNotification(NotificationFields &&fields) override;
	void doShowNativeNotification(
		NotificationInfo &&info,
		Ui::PeerUserpicView &userpicView) override;
	void doUpdateAll() override;
	void doClearAll() override;
	void doClearAllFast() override;
	void doClearFromItem(not_null<HistoryItem*> item) override;
	void doClearFromTopic(not_null<Data::ForumTopic*> topic) override;
	void doClearFromSublist(not_null<Data::SavedSublist*> sublist) override;
	void doClearFromHistory(not_null<History*> history) override;
	void doClearFromSession(not_null<Main::Session*> session) override;
	bool doSkipToast() const override;
	void doMaybePlaySound(Fn<void()> playSound) override;
	void doMaybeFlashBounce(Fn<void()> flashBounce) override;

private:
	using Response = MobileNotifications::Response;
	struct Waiting {
		Response response;
		int checks = 0;
	};

	struct WaitingCall {
		MobileNotifications::NotificationId id;
		QByteArray updates;
		crl::time till = 0;
	};

	struct SendingReply {
		std::vector<FullMsgId> ids;
		Fn<bool()> held;
		rpl::lifetime lifetime;
	};

	void keepRunning();
	void askPermission();
	void handle(Response &&response);
	void checkWaiting();
	[[nodiscard]] bool apply(const Response &response, bool lastChance);
	void sendReply(
		not_null<Main::Session*> session,
		const MobileNotifications::NotificationId &id,
		const Response &response);
	void replySent(const QString &tag, FullMsgId itemId);
	[[nodiscard]] bool stillSending(const QString &tag) const;
	void handlePush(const PushPayload &payload);

	const std::unique_ptr<Window::Notifications::Default::Manager> _banners;
	const std::unique_ptr<Push> _push;
	std::vector<Waiting> _waiting;
	std::vector<WaitingCall> _waitingCalls;
	base::flat_map<QString, SendingReply> _sending;
	base::flat_set<QString> _sent;
	base::Timer _waitTimer;
	base::Timer _askTimer;
	rpl::lifetime _lifetime;

};

} // namespace Notifications
} // namespace Platform

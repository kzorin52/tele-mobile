#include "tele/tele_phones.h"

#include "core/application.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "tele/tele_options.h"

namespace Tele {
namespace {

void Refresh(not_null<UserData*> user) {
	const auto phone = user->nameOrPhone;
	if (phone.isEmpty()) {
		return;
	}
	const auto username = user->editableUsername();
	user->setName(user->firstName, user->lastName, QString(), username);
	user->setName(user->firstName, user->lastName, phone, username);
}

void Track() {
	static auto tracked = false;
	if (tracked) {
		return;
	}
	tracked = true;
	static auto lifetime = rpl::lifetime();
	NoPhoneInHeaderValue(
	) | rpl::skip(1) | rpl::on_next([] {
		if (!Core::IsAppLaunched()) {
			return;
		}
		for (const auto &[index, account] : Core::App().domain().accounts()) {
			if (const auto session = account->maybeSession()) {
				session->data().enumerateUsers(Refresh);
			}
		}
	}, lifetime);
}

} // namespace

QString TopBarNameText(not_null<PeerData*> peer) {
	Track();
	const auto user = peer->asUser();
	return (user && !user->isSelf() && NoPhoneInHeader())
		? user->name()
		: peer->topBarNameText();
}

rpl::producer<TextWithEntities> ProfilePhoneValue(
		rpl::producer<TextWithEntities> phone) {
	return rpl::combine(
		std::move(phone),
		HidePhoneInProfileValue()
	) | rpl::map([](TextWithEntities phone, bool hidden) {
		return hidden ? TextWithEntities() : phone;
	});
}

} // namespace Tele

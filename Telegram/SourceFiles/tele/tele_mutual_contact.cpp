#include "tele/tele_mutual_contact.h"

#include "data/data_changes.h"
#include "data/data_peer.h"
#include "data/data_user.h"
#include "main/main_session.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"

namespace Tele {

rpl::producer<TextWithEntities> MutualContactTextValue(
		not_null<PeerData*> peer) {
	const auto user = peer->asUser();
	if (!user) {
		return rpl::single(TextWithEntities());
	}
	return rpl::combine(
		MutualContactMarkValue(),
		rpl::single(
			rpl::empty
		) | rpl::then(
			user->session().changes().peerUpdates(
				user,
				Data::PeerUpdate::Flag::IsContact
			) | rpl::to_empty
		)
	) | rpl::map([=](bool shown, auto) {
		return (shown && (user->flags() & UserDataFlag::MutualContact))
			? TextWithEntities{ Lower(u"Mutual contact"_q) }
			: TextWithEntities();
	});
}

} // namespace Tele

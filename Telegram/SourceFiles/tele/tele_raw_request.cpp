#include "tele/tele_raw_request.h"

#include "apiwrap.h"
#include "main/main_session.h"

namespace Tele {

bool ApplyRawUpdates(
		not_null<Main::Session*> session,
		const QByteArray &bytes) {
	if (bytes.size() < int(sizeof(mtpPrime))) {
		return false;
	}
	auto from = reinterpret_cast<const mtpPrime*>(bytes.constData());
	const auto end = from + (bytes.size() / sizeof(mtpPrime));
	switch (mtpTypeId(*from)) {
	case mtpc_updatesTooLong:
	case mtpc_updateShortMessage:
	case mtpc_updateShortChatMessage:
	case mtpc_updateShort:
	case mtpc_updatesCombined:
	case mtpc_updates:
	case mtpc_updateShortSentMessage: {
		auto updates = MTPUpdates();
		if (!updates.read(from, end)) {
			return false;
		}
		session->api().applyUpdates(updates);
		return true;
	}
	case mtpc_payments_paymentResult: {
		auto result = MTPpayments_PaymentResult();
		if (!result.read(from, end)) {
			return false;
		}
		session->api().applyUpdates(
			result.c_payments_paymentResult().vupdates());
		return true;
	}
	}
	return false;
}

} // namespace Tele

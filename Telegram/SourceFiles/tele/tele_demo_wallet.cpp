#include "tele/tele_demo_wallet.h"

#include "base/random.h"
#include "base/unixtime.h"
#include "wallet/wallet_phrase_shares.h"

#include <wallet_engine.hpp>

#include <QtCore/QCryptographicHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>

namespace Tele::Demo {
namespace {

namespace engine = wallet_engine;

constexpr auto kNano = int64(1'000'000'000);
constexpr auto kFeeNano = int64(1'133'331);
constexpr auto kEmptyCell = "te6cckEBAQEAAgAAAEysuc0=";
constexpr auto kChallengeLifetime = 300;
constexpr auto kHolders = 2;

template <typename Boxed>
[[nodiscard]] mtpBuffer Serialize(const Boxed &value) {
	auto result = mtpBuffer();
	value.write(result);
	return result;
}

[[nodiscard]] mtpBuffer Error(const QString &type) {
	return Serialize(MTPRpcError(MTP_rpc_error(
		MTP_int(400),
		MTP_string(type))));
}

[[nodiscard]] int64 Nano(const QJsonValue &value) {
	return int64(base::SafeRound(value.toDouble() * kNano));
}

[[nodiscard]] QString Hash(const QString &seed) {
	return QString::fromLatin1(QCryptographicHash::hash(
		seed.toUtf8(),
		QCryptographicHash::Sha256).toBase64());
}

class MemoryHost final : public engine::WalletPlatformHost {
public:
	std::vector<uint8_t> read_protected_secret(
			const engine::ProtectedSecretRead &request) override {
		return _secrets[request.secret_ref.value];
	}
	void store_protected_secret(
			const engine::ProtectedSecretStore &request) override {
		_secrets[request.secret_ref.value] = request.bytes;
	}
	void delete_protected_secret(
			const engine::ProtectedSecretRef &reference) override {
		_secrets.remove(reference.value);
	}
	std::optional<engine::JournalRecord> load_journal(
			const engine::JournalKey &key) override {
		return std::nullopt;
	}
	engine::JournalCompareExchangeResult compare_exchange_journal(
			const engine::JournalCompareExchange &mutation) override {
		return { .applied = true, .current = mutation.replacement };
	}

private:
	base::flat_map<std::string, std::vector<uint8_t>> _secrets;

};

} // namespace

struct WalletResponder::Keys {
	QString phrase;
	QString address;
	QString raw;
	QByteArray publicKey;
};

struct WalletResponder::Transfer {
	QString comment;
	QString address;
	uint64 userId = 0;
	int64 amount = 0;
	TimeId date = 0;
	bool incoming = false;
};

WalletResponder::WalletResponder(
	const QJsonObject &settings,
	Fn<uint64(const QString &)> userId)
: _balance(Nano(settings.value(u"balance"_q)))
, _staked(Nano(settings.value(u"staked"_q)))
, _backup(settings.value(u"backup"_q).toBool(true))
, _loseSend(settings.value(u"loseSend"_q).toBool())
, _sendDelay(settings.value(u"sendDelay"_q).toInt()) {
	if (auto keys = Derive(settings.value(u"phrase"_q).toString())) {
		_current = std::make_unique<Keys>(std::move(*keys));
	}
	for (const auto &phrase : settings.value(u"known"_q).toArray()) {
		if (auto keys = Derive(phrase.toString())) {
			_known.push_back(std::move(*keys));
		}
	}
	const auto users = settings.value(u"users"_q).toObject();
	for (auto i = users.begin(); i != users.end(); ++i) {
		if (auto keys = Derive(i.value().toString())) {
			_users.emplace_back(userId(i.key()), std::move(*keys));
		}
	}
	for (const auto &name : settings.value(u"collectibles"_q).toArray()) {
		_collectibles.push_back(name.toString());
	}
	const auto now = base::unixtime::now();
	for (const auto &value : settings.value(u"transactions"_q).toArray()) {
		const auto object = value.toObject();
		_transfers.push_back({
			.comment = object.value(u"comment"_q).toString(),
			.address = object.value(u"address"_q).toString(),
			.userId = userId(object.value(u"user"_q).toString()),
			.amount = Nano(object.value(u"amount"_q)),
			.date = now - object.value(u"minutes"_q).toInt() * 60,
			.incoming = object.value(u"incoming"_q).toBool(),
		});
	}
}

WalletResponder::~WalletResponder() = default;

auto WalletResponder::Derive(const QString &phrase) -> std::optional<Keys> {
	const auto words = phrase.split(' ', Qt::SkipEmptyParts);
	if (words.isEmpty()) {
		return std::nullopt;
	}
	auto request = engine::ImportWalletRequest{
		.record_id = "demo",
		.network = engine::Network::kMainnet,
	};
	for (const auto &word : words) {
		request.recovery_words.push_back(word.toStdString());
	}
	try {
		const auto lifecycle = engine::WalletLifecycle::init(
			std::make_shared<MemoryHost>());
		const auto wallet = lifecycle->import_wallet(request);
		return Keys{
			.phrase = phrase,
			.address = QString::fromStdString(wallet.address),
			.raw = QString::fromStdString(engine::convert_ton_address(
				wallet.address,
				engine::TonAddressFormat::kRaw{})).toUpper(),
			.publicKey = QByteArray(
				reinterpret_cast<const char*>(wallet.public_key.data()),
				wallet.public_key.size()),
		};
	} catch (const std::exception &) {
		LOG(("Tele Demo: a wallet phrase in the scenario is not valid."));
		return std::nullopt;
	}
}

mtpBuffer WalletResponder::state() const {
	if (!_current) {
		return Serialize(MTPWalletState(MTP_walletStateEmpty(MTP_flags(0))));
	}
	using Flag = MTPDwalletState::Flag;
	const auto exportable = !_current->phrase.isEmpty();
	return Serialize(MTPWalletState(MTP_walletState(
		MTP_flags((_backup ? Flag::f_backup_enabled : Flag::f_can_enable_backup)
			| ((_backup && exportable) ? Flag::f_can_export_phrase : Flag())),
		MTP_string(_current->address),
		MTP_bytes(_current->publicKey),
		MTP_long(_balance))));
}

mtpBuffer WalletResponder::replace(const MTPInputWalletReplacement &wallet) {
	const auto next = wallet.match([&](const MTPDinputWalletNew &) {
		const auto i = ranges::find_if(_known, [&](const Keys &keys) {
			return !_current || (keys.publicKey != _current->publicKey);
		});
		_backup = true;
		return i;
	}, [&](const MTPDinputWalletImported &data) {
		_backup = false;
		return ranges::find(
			_known,
			data.vpublic_key().v,
			&Keys::publicKey);
	});
	if (next == end(_known)) {
		return Error(u"WALLET_UNKNOWN"_q);
	}
	_current = std::make_unique<Keys>(*next);
	_shares.clear();
	return state();
}

mtpBuffer WalletResponder::phrasePart(const QByteArray &publicKey) {
	if (!_current) {
		return Error(u"WALLET_EMPTY"_q);
	}
	if (_shares.empty()) {
		const auto words = _current->phrase.split(' ');
		_shares = Wallet::PhraseShares::SplitSeed(
			Wallet::PhraseShares::SeedFromWords({ words.begin(), words.end() }),
			kHolders);
	}
	const auto share = std::move(_shares.back());
	_shares.pop_back();
	const auto part = Wallet::PhraseShares::EncryptShare(publicKey, share);
	return part
		? Serialize(MTPwallet_EncryptedSecretPhrasePart(
			MTP_wallet_encryptedSecretPhrasePart(MTP_bytes(*part))))
		: Error(u"PUBLIC_KEY_INVALID"_q);
}

mtpBuffer WalletResponder::transactions() const {
	using Flag = MTPDwalletTransaction::Flag;
	using UserFlag = MTPDwalletTransactionPeerUser::Flag;
	using AddressFlag = MTPDwalletTransactionPeerAddress::Flag;
	auto list = QVector<MTPWalletTransaction>();
	for (const auto &transfer : _transfers) {
		const auto id = Hash(QString::number(list.size()));
		const auto i = ranges::find(
			_users,
			transfer.userId,
			&std::pair<uint64, Keys>::first);
		list.push_back(MTP_walletTransaction(
			MTP_flags((transfer.incoming ? Flag::f_incoming : Flag())
				| (transfer.comment.isEmpty() ? Flag() : Flag::f_comment)
				| Flag::f_tx_hash),
			MTP_string(id),
			MTP_long(transfer.amount),
			MTP_long(kFeeNano),
			MTP_int(transfer.date),
			(i != end(_users)
				? MTP_walletTransactionPeerUser(
					MTP_flags(UserFlag()),
					MTP_long(transfer.userId),
					MTP_string(i->second.address),
					MTPstring())
				: MTP_walletTransactionPeerAddress(
					MTP_flags(AddressFlag()),
					MTP_string(transfer.address),
					MTPstring())),
			MTP_string(transfer.comment),
			MTP_string(id),
			MTPwallet_NftItem()));
	}
	return Serialize(MTPwallet_Transactions(MTP_wallet_transactions(
		MTP_flags(0),
		MTP_long(_balance),
		MTP_vector<MTPWalletTransaction>(std::move(list)),
		MTPstring(),
		MTP_vector<MTPChat>(),
		MTP_vector<MTPUser>())));
}

mtpBuffer WalletResponder::collectibles() const {
	using Flag = MTPDwallet_nftItem::Flag;
	auto list = QVector<MTPwallet_NftItem>();
	for (auto i = 0; i != int(_known.size()); ++i) {
		if (i >= _collectibles.size()) {
			break;
		}
		list.push_back(MTP_wallet_nftItem(
			MTP_flags(Flag::f_name),
			MTPstring(),
			MTP_string(_known[i].address),
			MTP_string(_current ? _current->address : QString()),
			MTP_string(QString::number(i)),
			MTP_string(_collectibles[i]),
			MTPstring(),
			MTPWebDocument(),
			MTPWebDocument(),
			MTPWebDocument(),
			MTPWebDocument(),
			MTPVector<MTPwallet_NftAttribute>(),
			MTPDataJSON(),
			MTPStarGift()));
	}
	return Serialize(MTPwallet_NftItems(MTP_wallet_nftItems(
		MTP_flags(0),
		MTP_vector<MTPwallet_NftItem>(std::move(list)),
		MTPstring())));
}

mtpBuffer WalletResponder::userAddresses(
		const QVector<MTPInputUser> &users,
		const QVector<MTPstring> &addresses) const {
	auto list = QVector<MTPWalletUserAddress>();
	for (const auto &[id, keys] : _users) {
		const auto requested = ranges::any_of(users, [&](const auto &user) {
			return (user.type() == mtpc_inputUser)
				&& (uint64(user.c_inputUser().vuser_id().v) == id);
		}) || ranges::any_of(addresses, [&](const auto &address) {
			const auto value = qs(address);
			return !value.compare(keys.address, Qt::CaseSensitive)
				|| !value.compare(keys.raw, Qt::CaseInsensitive);
		});
		if (requested) {
			list.push_back(MTP_walletUserAddress(
				MTP_flags(MTPDwalletUserAddress::Flag::f_user_id),
				MTP_long(id),
				MTP_string(keys.address),
				MTP_bytes(keys.publicKey)));
		}
	}
	return Serialize(MTPwallet_UserAddresses(MTP_wallet_userAddresses(
		MTP_vector<MTPWalletUserAddress>(std::move(list)),
		MTP_vector<MTPUser>())));
}

QJsonObject WalletResponder::emulation() const {
	const auto own = _current->raw;
	const auto other = _users.empty() ? own : _users.front().second.raw;
	const auto now = base::unixtime::now();
	const auto state = [](int64 balance) {
		return QJsonObject{
			{ u"hash"_q, Hash(u"state"_q) },
			{ u"balance"_q, QString::number(balance) },
			{ u"extra_currencies"_q, QJsonObject() },
			{ u"account_status"_q, u"active"_q },
			{ u"frozen_hash"_q, QJsonValue() },
			{ u"data_hash"_q, QJsonValue() },
			{ u"code_hash"_q, QJsonValue() },
		};
	};
	const auto message = [&](const QString &id, bool internal) {
		const auto when = internal
			? QJsonValue(QString::number(now))
			: QJsonValue();
		return QJsonObject{
			{ u"hash"_q, Hash(id) },
			{ u"hash_norm"_q, QJsonValue() },
			{ u"source"_q, internal ? QJsonValue(own) : QJsonValue() },
			{ u"destination"_q, internal ? other : own },
			{ u"value"_q, internal
				? QJsonValue(QString::number(kNano))
				: QJsonValue() },
			{ u"value_extra_currencies"_q, QJsonObject() },
			{ u"fwd_fee"_q, internal
				? QJsonValue(u"266669"_q)
				: QJsonValue() },
			{ u"ihr_fee"_q, internal ? QJsonValue(u"0"_q) : QJsonValue() },
			{ u"created_lt"_q, internal
				? QJsonValue(u"1001"_q)
				: QJsonValue() },
			{ u"created_at"_q, when },
			{ u"opcode"_q, QJsonValue() },
			{ u"decoded_opcode"_q, QJsonValue() },
			{ u"ihr_disabled"_q, internal ? QJsonValue(true) : QJsonValue() },
			{ u"bounce"_q, internal ? QJsonValue(false) : QJsonValue() },
			{ u"bounced"_q, internal ? QJsonValue(false) : QJsonValue() },
			{ u"import_fee"_q, internal ? QJsonValue() : QJsonValue(u"0"_q) },
			{ u"message_content"_q, QJsonObject{
				{ u"hash"_q, Hash(u"body"_q) },
				{ u"body"_q, QString::fromLatin1(kEmptyCell) },
				{ u"decoded"_q, QJsonValue() },
			} },
			{ u"init_state"_q, QJsonValue() },
		};
	};
	const auto transaction = [&](
			const QString &id,
			const QString &account,
			const QJsonObject &incoming,
			const QJsonArray &outgoing,
			int64 fees,
			int64 before,
			int64 after) {
		const auto actions = outgoing.size();
		return QJsonObject{
			{ u"account"_q, account },
			{ u"hash"_q, Hash(id) },
			{ u"lt"_q, u"1010"_q },
			{ u"now"_q, now },
			{ u"mc_block_seqno"_q, 100 },
			{ u"trace_external_hash"_q, Hash(u"external"_q) },
			{ u"prev_trans_hash"_q, Hash(u"previous"_q) },
			{ u"prev_trans_lt"_q, u"0"_q },
			{ u"orig_status"_q, u"active"_q },
			{ u"end_status"_q, u"active"_q },
			{ u"total_fees"_q, QString::number(fees) },
			{ u"total_fees_extra_currencies"_q, QJsonObject() },
			{ u"description"_q, QJsonObject{
				{ u"type"_q, u"ord"_q },
				{ u"aborted"_q, false },
				{ u"destroyed"_q, false },
				{ u"credit_first"_q, false },
				{ u"is_tock"_q, false },
				{ u"installed"_q, false },
				{ u"storage_ph"_q, QJsonObject{
					{ u"storage_fees_collected"_q, u"0"_q },
					{ u"status_change"_q, u"unchanged"_q },
				} },
				{ u"compute_ph"_q, QJsonObject{
					{ u"skipped"_q, false },
					{ u"success"_q, true },
					{ u"msg_state_used"_q, false },
					{ u"account_activated"_q, false },
					{ u"gas_fees"_q, u"1000000"_q },
					{ u"gas_used"_q, u"2500"_q },
					{ u"gas_limit"_q, u"0"_q },
					{ u"mode"_q, 0 },
					{ u"exit_code"_q, 0 },
					{ u"vm_steps"_q, 60 },
					{ u"vm_init_state_hash"_q, Hash(u"before"_q) },
					{ u"vm_final_state_hash"_q, Hash(u"after"_q) },
				} },
				{ u"action"_q, QJsonObject{
					{ u"success"_q, true },
					{ u"valid"_q, true },
					{ u"no_funds"_q, false },
					{ u"status_change"_q, u"unchanged"_q },
					{ u"total_fwd_fees"_q, u"400000"_q },
					{ u"total_action_fees"_q, u"133331"_q },
					{ u"result_code"_q, 0 },
					{ u"tot_actions"_q, actions },
					{ u"spec_actions"_q, 0 },
					{ u"skipped_actions"_q, 0 },
					{ u"msgs_created"_q, actions },
					{ u"action_list_hash"_q, Hash(u"actions"_q) },
					{ u"tot_msg_size"_q, QJsonObject{
						{ u"cells"_q, u"1"_q },
						{ u"bits"_q, u"705"_q },
					} },
				} },
			} },
			{ u"block_ref"_q, QJsonObject{
				{ u"workchain"_q, 0 },
				{ u"shard"_q, u"8000000000000000"_q },
				{ u"seqno"_q, 100 },
			} },
			{ u"in_msg"_q, incoming },
			{ u"out_msgs"_q, outgoing },
			{ u"account_state_before"_q, state(before) },
			{ u"account_state_after"_q, state(after) },
			{ u"emulated"_q, true },
		};
	};
	const auto sent = message(u"sent"_q, true);
	const auto root = Hash(u"root"_q);
	const auto child = Hash(u"child"_q);
	return QJsonObject{
		{ u"mc_block_seqno"_q, 100 },
		{ u"trace"_q, QJsonObject{
			{ u"tx_hash"_q, root },
			{ u"in_msg_hash"_q, Hash(u"request"_q) },
			{ u"children"_q, QJsonArray{ QJsonObject{
				{ u"tx_hash"_q, child },
				{ u"in_msg_hash"_q, Hash(u"sent"_q) },
				{ u"children"_q, QJsonArray() },
			} } },
		} },
		{ u"transactions"_q, QJsonObject{
			{ root, transaction(
				u"root"_q,
				own,
				message(u"request"_q, false),
				QJsonArray{ sent },
				kFeeNano,
				_balance,
				_balance - kNano - kFeeNano) },
			{ child, transaction(
				u"child"_q,
				other,
				sent,
				QJsonArray(),
				0,
				0,
				kNano) },
		} },
		{ u"actions"_q, QJsonArray() },
		{ u"code_cells"_q, QJsonObject() },
		{ u"data_cells"_q, QJsonObject() },
		{ u"address_book"_q, QJsonObject() },
		{ u"metadata"_q, QJsonObject() },
		{ u"rand_seed"_q, Hash(u"seed"_q) },
		{ u"is_incomplete"_q, false },
	};
}

mtpBuffer WalletResponder::provider(
		const QString &endpoint,
		const QString &payload) const {
	const auto json = [&](const QJsonObject &object) {
		return Serialize(MTPtoncenter_ApiResponse(
			MTP_toncenter_apiResponse(MTP_dataJSON(MTP_bytes(
				QJsonDocument(object).toJson(QJsonDocument::Compact))))));
	};
	const auto result = [&](const QJsonValue &value) {
		return json({ { u"ok"_q, true }, { u"result"_q, value } });
	};
	if (!_current) {
		return Error(u"WALLET_EMPTY"_q);
	} else if (endpoint.endsWith(u"/getAddressInformation"_q)) {
		const auto zero = QString::fromLatin1(QByteArray(32, '\0').toBase64());
		return result(QJsonObject{
			{ u"@type"_q, u"raw.fullAccountState"_q },
			{ u"balance"_q, QString::number(_balance) },
			{ u"code"_q, QString() },
			{ u"data"_q, QString() },
			{ u"last_transaction_id"_q, QJsonObject{
				{ u"@type"_q, u"internal.transactionId"_q },
				{ u"lt"_q, u"0"_q },
				{ u"hash"_q, zero },
			} },
			{ u"block_id"_q, QJsonObject{
				{ u"@type"_q, u"ton.blockIdExt"_q },
				{ u"workchain"_q, -1 },
				{ u"shard"_q, u"-9223372036854775808"_q },
				{ u"seqno"_q, 100 },
				{ u"root_hash"_q, zero },
				{ u"file_hash"_q, zero },
			} },
			{ u"frozen_hash"_q, QString() },
			{ u"sync_utime"_q, base::unixtime::now() },
			{ u"state"_q, u"uninitialized"_q },
		});
	} else if (endpoint.endsWith(u"/getTransactions"_q)) {
		return result(QJsonArray());
	} else if (endpoint.endsWith(u"/emulateTrace"_q)) {
		return json(emulation());
	} else if (endpoint.endsWith(u"/pendingTransactions"_q)
		|| endpoint.endsWith(u"/transactionsByMessage"_q)) {
		return json({ { u"transactions"_q, QJsonArray() } });
	} else if (endpoint.endsWith(u"/walletStates"_q)) {
		return json({ { u"wallets"_q, QJsonArray{ QJsonObject{
			{ u"address"_q, _current->raw },
			{ u"is_wallet"_q, true },
			{ u"seqno"_q, 0 },
			{ u"balance"_q, QString::number(_balance) },
			{ u"extra_currencies"_q, QJsonObject() },
			{ u"status"_q, u"uninit"_q },
			{ u"last_transaction_lt"_q, u"0"_q },
		} } } });
	} else if (payload.contains(u"sendBoc"_q)) {
		return result(QJsonObject{ { u"@type"_q, u"ok"_q } });
	}
	LOG(("Tele Demo: unhandled provider request %1.").arg(endpoint));
	return Error(u"DEMO_UNSUPPORTED"_q);
}

std::optional<mtpBuffer> WalletResponder::answer(
		mtpTypeId type,
		const mtpPrime *from,
		const mtpPrime *end,
		crl::time &delay) {
	const auto now = base::unixtime::now();
	const auto update = [&](const MTPUpdate &value) {
		return Serialize(MTPUpdates(MTP_updates(
			MTP_vector<MTPUpdate>(1, value),
			MTP_vector<MTPUser>(),
			MTP_vector<MTPChat>(),
			MTP_int(now),
			MTP_int(0))));
	};
	auto bad = false;
	const auto read = [&]<typename Type>(Type value) {
		bad = bad || !value.read(from, end);
		return value;
	};
	switch (type) {
	case mtpc_account_getPassword:
		return Serialize(MTPaccount_Password(MTP_account_password(
			MTP_flags(0),
			MTPPasswordKdfAlgo(),
			MTPbytes(),
			MTPlong(),
			MTPstring(),
			MTPstring(),
			MTP_passwordKdfAlgoUnknown(),
			MTP_securePasswordKdfAlgoUnknown(),
			MTP_bytes(QByteArray(32, '\0')),
			MTPint(),
			MTPstring())));
	case mtpc_wallet_getState: return state();
	case mtpc_wallet_replaceWallet: {
		read(MTPint());
		const auto wallet = read(MTPInputWalletReplacement());
		return bad ? Error(u"DEMO_BAD_REQUEST"_q) : replace(wallet);
	}
	case mtpc_wallet_exportSecretPhrase: {
		_shares.clear();
		auto dcs = QVector<MTPint>();
		for (auto i = 0; i != kHolders; ++i) {
			dcs.push_back(MTP_int(i + 1));
		}
		return Serialize(MTPwallet_SecretPhraseParts(
			MTP_wallet_secretPhraseParts(
				MTP_string("demo"),
				MTP_vector<MTPint>(std::move(dcs)))));
	}
	case mtpc_wallet_fetchEncryptedSecretPhrasePart: {
		read(MTPstring());
		const auto key = read(MTPbytes());
		return bad ? Error(u"DEMO_BAD_REQUEST"_q) : phrasePart(key.v);
	}
	case mtpc_wallet_disableBackup: _backup = false; return state();
	case mtpc_wallet_getProofChallenge:
		return Serialize(MTPwallet_ProofChallenge(MTP_wallet_proofChallenge(
			MTP_string(Hash(QString::number(base::RandomValue<uint64>()))),
			MTP_int(now + kChallengeLifetime),
			MTP_string("demo.invalid"))));
	case mtpc_wallet_getTransactions: return transactions();
	case mtpc_wallet_getTransactionsByIDs:
	case mtpc_wallet_getTransactionsByMsgHash:
		return Serialize(MTPwallet_Transactions(MTP_wallet_transactions(
			MTP_flags(0),
			MTP_long(_balance),
			MTP_vector<MTPWalletTransaction>(),
			MTPstring(),
			MTP_vector<MTPChat>(),
			MTP_vector<MTPUser>())));
	case mtpc_wallet_getNfts: return collectibles();
	case mtpc_wallet_getUserAddresses: {
		read(MTPint());
		const auto users = read(MTPVector<MTPInputUser>());
		const auto addresses = read(MTPVector<MTPstring>());
		return bad
			? Error(u"DEMO_BAD_REQUEST"_q)
			: userAddresses(users.v, addresses.v);
	}
	case mtpc_wallet_getExistingWaltBalance:
		return Serialize(MTPwallet_ExistingBalance(
			MTP_wallet_existingBalance(MTP_flags(0), MTP_string())));
	case mtpc_wallet_getGaslessInfo:
		return update(MTP_updateWalletGaslessInfo(
			MTP_flags(0),
			MTP_int(0),
			MTP_int(now + 3600),
			MTP_long(kNano),
			MTP_string()));
	case mtpc_wallet_getStakingInfo:
		return Serialize(MTPwallet_StakingInfo(MTP_walletStakingInfo(
			MTP_flags(0),
			MTP_double(0.0412),
			MTP_long(_staked),
			MTP_long(_staked),
			MTP_long(0),
			MTP_int(now + 36000))));
	case mtpc_wallet_stake:
	case mtpc_wallet_unstake: {
		read(MTPint());
		const auto amount = read(MTPlong());
		if (bad || _users.empty()) {
			return Error(u"DEMO_BAD_REQUEST"_q);
		}
		return Serialize(MTPwallet_StakingPrepared(MTP_walletStakingPrepared(
			MTP_string(_users.front().second.address),
			(type == mtpc_wallet_stake) ? amount : MTP_long(kNano / 5),
			MTP_bytes(QByteArray::fromBase64(kEmptyCell)))));
	}
	case mtpc_wallet_tonConnectGetSessions:
		return Serialize(MTPwallet_TonConnectSessions(
			MTP_wallet_tonConnectSessions(
				MTP_vector<MTPTonConnectSession>())));
	case mtpc_wallet_tonConnectCreateSession: {
		using Flag = MTPDtonConnectSession::Flag;
		const auto client = read(MTPstring());
		return bad
			? Error(u"DEMO_BAD_REQUEST"_q)
			: Serialize(MTPTonConnectSession(MTP_tonConnectSession(
				MTP_flags(Flag::f_pending | Flag::f_manifest),
				MTP_long(1),
				client,
				MTPstring(),
				MTP_bytes(QByteArray(32, '\1')),
				MTP_tonConnectManifest(
					MTP_flags(0),
					MTP_string("https://demo.invalid"),
					MTP_string("Demo App"),
					MTPWebDocument()),
				MTPint(),
				MTP_int(now))));
	}
	case mtpc_wallet_sendTransfer: {
		LOG(("Tele Demo: wallet transfer received."));
		if (_loseSend) {
			return mtpBuffer();
		}
		delay = std::max(delay, _sendDelay);
		const auto id = Hash(QString::number(base::RandomValue<uint64>()));
		return update(MTP_updateSentWalletTransaction(
			MTP_flags(0),
			MTP_string(id),
			MTPWalletTransaction()));
	}
	case mtpc_toncenter_performApiRequest: {
		using Flag = MTPtoncenter_performApiRequest::Flag;
		const auto flags = read(MTPint()).v;
		const auto endpoint = read(MTPstring());
		if (flags & int(Flag::f_query)) {
			read(MTPstring());
		}
		const auto payload = (flags & int(Flag::f_payload))
			? read(MTPstring())
			: MTPstring();
		return bad
			? Error(u"DEMO_BAD_REQUEST"_q)
			: provider(qs(endpoint), qs(payload));
	}
	}
	return std::nullopt;
}

} // namespace Tele::Demo

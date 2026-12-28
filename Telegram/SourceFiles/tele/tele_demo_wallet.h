#pragma once

#include <QtCore/QJsonObject>

namespace Tele::Demo {

class WalletResponder final {
public:
	WalletResponder(
		const QJsonObject &settings,
		Fn<uint64(const QString &)> userId);
	~WalletResponder();

	[[nodiscard]] std::optional<mtpBuffer> answer(
		mtpTypeId type,
		const mtpPrime *from,
		const mtpPrime *end,
		crl::time &delay);

private:
	struct Keys;
	struct Transfer;

	[[nodiscard]] static std::optional<Keys> Derive(const QString &phrase);

	[[nodiscard]] mtpBuffer state() const;
	[[nodiscard]] mtpBuffer replace(const MTPInputWalletReplacement &wallet);
	[[nodiscard]] mtpBuffer phrasePart(const QByteArray &publicKey);
	[[nodiscard]] mtpBuffer transactions() const;
	[[nodiscard]] mtpBuffer collectibles() const;
	[[nodiscard]] mtpBuffer userAddresses(
		const QVector<MTPInputUser> &users,
		const QVector<MTPstring> &addresses) const;
	[[nodiscard]] mtpBuffer provider(
		const QString &endpoint,
		const QString &payload) const;
	[[nodiscard]] QJsonObject emulation() const;

	std::unique_ptr<Keys> _current;
	std::vector<Keys> _known;
	std::vector<std::pair<uint64, Keys>> _users;
	std::vector<Transfer> _transfers;
	QStringList _collectibles;
	std::vector<QByteArray> _shares;
	int64 _balance = 0;
	int64 _staked = 0;
	bool _backup = true;
	bool _loseSend = false;
	crl::time _sendDelay = 0;

};

} // namespace Tele::Demo

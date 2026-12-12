#include "tele/secret/secret_vault.h"

#include "main/main_session.h"
#include "mtproto/mtproto_auth_key.h"
#include "storage/storage_account.h"
#include "tele/secret/secret_crypto.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSaveFile>

#include <openssl/evp.h>
#include <openssl/sha.h>

#include <array>
#include <cstring>

namespace Tele::Secret::Vault {
namespace {

constexpr char kMagic[4] = { 'T', 'S', 'C', '1' };
constexpr auto kNonceSize = 12;
constexpr auto kTagSize = 16;
constexpr auto kHeaderSize = 4 + kNonceSize + kTagSize;

[[nodiscard]] QByteArray Seal(
		const Store &store,
		const QByteArray &aad,
		const QByteArray &plain) {
	if (!store.valid) {
		return QByteArray();
	}
	const auto &key = store.key;
	auto result = QByteArray(kHeaderSize + plain.size(), Qt::Uninitialized);
	std::memcpy(result.data(), kMagic, 4);
	const auto nonce = RandomBytes(kNonceSize);
	std::memcpy(result.data() + 4, nonce.constData(), kNonceSize);
	const auto out = reinterpret_cast<uchar*>(result.data());
	const auto cipher = EVP_CIPHER_CTX_new();
	if (!cipher) {
		return QByteArray();
	}
	auto length = 0;
	auto ok = (EVP_EncryptInit_ex(
		cipher,
		EVP_aes_256_gcm(),
		nullptr,
		key.data(),
		out + 4) == 1);
	ok = ok && (EVP_EncryptUpdate(
		cipher,
		nullptr,
		&length,
		reinterpret_cast<const uchar*>(aad.constData()),
		int(aad.size())) == 1);
	if (ok && !plain.isEmpty()) {
		ok = (EVP_EncryptUpdate(
			cipher,
			out + kHeaderSize,
			&length,
			reinterpret_cast<const uchar*>(plain.constData()),
			int(plain.size())) == 1);
	}
	auto tail = std::array<uchar, 16>();
	ok = ok && (EVP_EncryptFinal_ex(cipher, tail.data(), &length) == 1);
	ok = ok && (EVP_CIPHER_CTX_ctrl(
		cipher,
		EVP_CTRL_GCM_GET_TAG,
		kTagSize,
		out + 4 + kNonceSize) == 1);
	EVP_CIPHER_CTX_free(cipher);
	return ok ? result : QByteArray();
}

[[nodiscard]] bool Open(
		const Store &store,
		const QByteArray &aad,
		const QByteArray &sealed,
		QByteArray &plain) {
	if (!store.valid
		|| sealed.size() < kHeaderSize
		|| std::memcmp(sealed.constData(), kMagic, 4) != 0) {
		return false;
	}
	const auto &key = store.key;
	const auto in = reinterpret_cast<const uchar*>(sealed.constData());
	const auto size = int(sealed.size()) - kHeaderSize;
	plain = QByteArray(size, Qt::Uninitialized);
	const auto cipher = EVP_CIPHER_CTX_new();
	if (!cipher) {
		return false;
	}
	auto length = 0;
	auto tag = std::array<uchar, kTagSize>();
	std::memcpy(tag.data(), in + 4 + kNonceSize, kTagSize);
	auto ok = (EVP_DecryptInit_ex(
		cipher,
		EVP_aes_256_gcm(),
		nullptr,
		key.data(),
		in + 4) == 1);
	ok = ok && (EVP_CIPHER_CTX_ctrl(
		cipher,
		EVP_CTRL_GCM_SET_TAG,
		kTagSize,
		tag.data()) == 1);
	ok = ok && (EVP_DecryptUpdate(
		cipher,
		nullptr,
		&length,
		reinterpret_cast<const uchar*>(aad.constData()),
		int(aad.size())) == 1);
	if (ok && size > 0) {
		ok = (EVP_DecryptUpdate(
			cipher,
			reinterpret_cast<uchar*>(plain.data()),
			&length,
			in + kHeaderSize,
			size) == 1);
	}
	auto tail = std::array<uchar, 16>();
	ok = ok && (EVP_DecryptFinal_ex(cipher, tail.data(), &length) == 1);
	EVP_CIPHER_CTX_free(cipher);
	if (!ok) {
		plain = QByteArray();
	}
	return ok;
}

[[nodiscard]] QString MediaFolder(const Store &store) {
	return store.path + u"_media"_q;
}

[[nodiscard]] QByteArray FileAad(const Store &store, const QString &name) {
	return store.aad + " file " + name.toUtf8();
}

} // namespace

Store Prepare(not_null<Main::Session*> session) {
	auto result = Store();
	const auto support = session->local().supportModePath();
	result.path = QFileInfo(support).absolutePath() + u"/tele_secret"_q;
	const auto local = session->local().peekLegacyLocalKey();
	if (!local) {
		return result;
	}
	const auto data = local->data();
	static const char kLabel[] = "tele/secret-chats/vault/v1";
	auto context = SHA256_CTX();
	SHA256_Init(&context);
	SHA256_Update(&context, kLabel, sizeof(kLabel) - 1);
	SHA256_Update(&context, data.data(), data.size());
	SHA256_Final(result.key.data(), &context);
	result.aad = "tele secret chats "
		+ QByteArray::number(session->uniqueId());
	result.valid = true;
	return result;
}

bool Write(const Store &store, const QByteArray &plain) {
	const auto sealed = Seal(store, store.aad, plain);
	if (sealed.isEmpty()) {
		return false;
	}
	QDir().mkpath(QFileInfo(store.path).absolutePath());
	auto file = QSaveFile(store.path);
	if (!file.open(QIODevice::WriteOnly)) {
		return false;
	}
	return (file.write(sealed) == sealed.size()) && file.commit();
}

bool Read(const Store &store, QByteArray &plain) {
	auto file = QFile(store.path);
	if (!store.valid || !file.open(QIODevice::ReadOnly)) {
		return false;
	}
	const auto sealed = file.readAll();
	file.close();
	return Open(store, store.aad, sealed, plain);
}

void Remove(const Store &store) {
	if (!store.path.isEmpty()) {
		QFile::remove(store.path);
		QDir(MediaFolder(store)).removeRecursively();
	}
}

QString FileName(int chatId, int64 randomId) {
	return QString::number(uint32(chatId))
		+ '_'
		+ QString::number(uint64(randomId), 16);
}

bool WriteFile(
		const Store &store,
		const QString &name,
		const QByteArray &plain) {
	if (store.path.isEmpty() || name.isEmpty()) {
		return false;
	}
	const auto sealed = Seal(store, FileAad(store, name), plain);
	if (sealed.isEmpty()) {
		return false;
	}
	const auto folder = MediaFolder(store);
	QDir().mkpath(folder);
	auto file = QSaveFile(folder + '/' + name);
	if (!file.open(QIODevice::WriteOnly)) {
		return false;
	}
	return (file.write(sealed) == sealed.size()) && file.commit();
}

bool ReadFile(const Store &store, const QString &name, QByteArray &plain) {
	if (!store.valid || store.path.isEmpty() || name.isEmpty()) {
		return false;
	}
	auto file = QFile(MediaFolder(store) + '/' + name);
	if (!file.open(QIODevice::ReadOnly)) {
		return false;
	}
	const auto sealed = file.readAll();
	file.close();
	return Open(store, FileAad(store, name), sealed, plain);
}

void RemoveFile(const Store &store, const QString &name) {
	if (!store.path.isEmpty() && !name.isEmpty()) {
		QFile::remove(MediaFolder(store) + '/' + name);
	}
}

} // namespace Tele::Secret::Vault

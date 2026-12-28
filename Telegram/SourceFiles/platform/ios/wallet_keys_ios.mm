/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "platform/platform_wallet_keys.h"

#include "base/platform/ios/base_utilities_ios.h"
#include "storage/serialize_common.h"

#include <Foundation/Foundation.h>
#include <LocalAuthentication/LocalAuthentication.h>
#include <Security/Security.h>
#include <TargetConditionals.h>
#include <UIKit/UIKit.h>
#include <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

namespace Platform::WalletKeys {
namespace {

using Wallet::ProtectionError;

constexpr auto kPayloadVersion = quint32(1);
constexpr auto kTokenCommunicationError = CFIndex(-2);
constexpr auto kTokenCorruptedData = CFIndex(-3);
constexpr auto kTokenCanceledByUser = CFIndex(-4);
constexpr auto kTokenAuthenticationFailed = CFIndex(-5);
constexpr auto kTokenAuthenticationNeeded = CFIndex(-9);
constexpr auto kTokenInvalidatedDeviceKey = CFIndex(-10);

const auto kTokenDomain = CFSTR("CryptoTokenKit");
const auto kAlgorithm
	= kSecKeyAlgorithmECIESEncryptionCofactorVariableIVX963SHA256AESGCM;

struct Payload {
	QByteArray tag;
	QByteArray sealed;
};

struct OpenOperation {
	~OpenOperation();

	LAContext *context = nil;
	SecKeyRef key = nullptr;
	QByteArray sealed;
	Fn<void(Opened)> done;
};

OpenOperation::~OpenOperation() {
	[context release];
	if (key) {
		CFRelease(key);
	}
}

template <typename T>
[[nodiscard]] auto ReleaseLater(T &ref) {
	return gsl::finally([&] {
		if (ref) {
			CFRelease(ref);
		}
	});
}

[[nodiscard]] QByteArray SerializePayload(const Payload &payload) {
	auto stream = Serialize::ByteArrayWriter(int(sizeof(quint32))
		+ Serialize::bytearraySize(payload.tag)
		+ Serialize::bytearraySize(payload.sealed));
	stream << kPayloadVersion << payload.tag << payload.sealed;
	return std::move(stream).result();
}

[[nodiscard]] std::optional<Payload> ParsePayload(const QByteArray &data) {
	auto stream = Serialize::ByteArrayReader(data);
	auto version = quint32();
	auto result = Payload();
	stream >> version >> result.tag >> result.sealed;
	if (!stream.ok()
		|| !stream.atEnd()
		|| version != kPayloadVersion
		|| result.tag.isEmpty()
		|| result.sealed.isEmpty()) {
		return std::nullopt;
	}
	return result;
}

void LogError(CFErrorRef error) {
	const auto domain = CFErrorGetDomain(error);
	LOG(("Wallet Error: Device key failed, domain '%1', code %2."
		).arg(domain ? QString::fromCFString(domain) : QString()
		).arg(CFErrorGetCode(error)));
}

[[nodiscard]] ProtectionError ClassifyAuthentication(CFIndex code) {
	switch (code) {
	case LAErrorUserCancel:
	case LAErrorUserFallback:
	case LAErrorSystemCancel:
	case LAErrorAppCancel:
	case LAErrorNotInteractive:
		return ProtectionError::Cancelled;
	case LAErrorPasscodeNotSet:
		return ProtectionError::DeviceLockOff;
	}
	return ProtectionError::AuthenticationFailed;
}

[[nodiscard]] ProtectionError ClassifyToken(CFIndex code) {
	switch (code) {
	case kTokenCorruptedData:
	case kTokenInvalidatedDeviceKey: return ProtectionError::Absent;
	case kTokenCommunicationError:
	case kTokenAuthenticationNeeded:
	case kTokenCanceledByUser: return ProtectionError::Cancelled;
	case kTokenAuthenticationFailed:
		return ProtectionError::AuthenticationFailed;
	}
	return ProtectionError::Unavailable;
}

[[nodiscard]] ProtectionError ClassifyStatus(CFIndex code) {
	switch (code) {
	case errSecItemNotFound: return ProtectionError::Absent;
	case errSecUserCanceled:
	case errSecInteractionNotAllowed: return ProtectionError::Cancelled;
	case errSecAuthFailed: return ProtectionError::AuthenticationFailed;
	case errSecParam: return ProtectionError::Corrupt;
	}
	return ProtectionError::Unavailable;
}

[[nodiscard]] ProtectionError Classify(CFErrorRef error) {
	if (!error) {
		return ProtectionError::Unavailable;
	}
	LogError(error);
	const auto domain = CFErrorGetDomain(error);
	const auto code = CFErrorGetCode(error);
	const auto matches = [&](CFStringRef expected) {
		return domain && CFEqual(domain, expected);
	};
	return matches((CFStringRef)LAErrorDomain)
		? ClassifyAuthentication(code)
		: matches(kTokenDomain)
		? ClassifyToken(code)
		: matches((CFStringRef)NSOSStatusErrorDomain)
		? ClassifyStatus(code)
		: ProtectionError::Unavailable;
}

[[nodiscard]] SecKeyRef CreateKey(const QByteArray &tag, CFErrorRef *error) {
	NSMutableDictionary *key = [NSMutableDictionary dictionary];
	key[(id)kSecAttrIsPermanent] = @YES;
	key[(id)kSecAttrApplicationTag] = tag.toNSData();
#if TARGET_OS_SIMULATOR
	key[(id)kSecAttrAccessible]
		= (id)kSecAttrAccessibleWhenUnlockedThisDeviceOnly;
#else // TARGET_OS_SIMULATOR
	const auto access = SecAccessControlCreateWithFlags(
		kCFAllocatorDefault,
		kSecAttrAccessibleWhenUnlockedThisDeviceOnly,
		kSecAccessControlPrivateKeyUsage | kSecAccessControlUserPresence,
		error);
	if (!access) {
		return nullptr;
	}
	const auto releaseAccess = ReleaseLater(access);
	key[(id)kSecAttrAccessControl] = (id)access;
#endif // TARGET_OS_SIMULATOR
	NSDictionary *attributes = @{
		(id)kSecAttrKeyType: (id)kSecAttrKeyTypeECSECPrimeRandom,
		(id)kSecAttrKeySizeInBits: @256,
		(id)kSecAttrTokenID: (id)kSecAttrTokenIDSecureEnclave,
		(id)kSecPrivateKeyAttrs: key,
	};
	return SecKeyCreateRandomKey((CFDictionaryRef)attributes, error);
}

[[nodiscard]] OSStatus FindKey(
		const QByteArray &tag,
		LAContext *context,
		SecKeyRef *key) {
	NSDictionary *query = @{
		(id)kSecClass: (id)kSecClassKey,
		(id)kSecAttrKeyClass: (id)kSecAttrKeyClassPrivate,
		(id)kSecAttrApplicationTag: tag.toNSData(),
		(id)kSecReturnRef: @YES,
		(id)kSecUseAuthenticationContext: context,
	};
	return SecItemCopyMatching((CFDictionaryRef)query, (CFTypeRef*)key);
}

void DeleteKey(const QByteArray &tag) {
	NSDictionary *query = @{
		(id)kSecClass: (id)kSecClassKey,
		(id)kSecAttrApplicationTag: tag.toNSData(),
	};
	const auto status = SecItemDelete((CFDictionaryRef)query);
	if (status != errSecSuccess && status != errSecItemNotFound) {
		LOG(("Wallet Error: Device key removal failed, code %1."
			).arg(status));
	}
}

[[nodiscard]] QByteArray PublicKeyBytes(SecKeyRef key) {
	const auto publicKey = SecKeyCopyPublicKey(key);
	const auto releasePublicKey = ReleaseLater(publicKey);
	const auto data = publicKey
		? SecKeyCopyExternalRepresentation(publicKey, nullptr)
		: nullptr;
	const auto releaseData = ReleaseLater(data);
	return data ? QByteArray::fromCFData(data) : QByteArray();
}

[[nodiscard]] bool StoredKeyMatches(const QByteArray &tag, SecKeyRef key) {
	LAContext *context = [[[LAContext alloc] init] autorelease];
	context.interactionNotAllowed = YES;
	auto stored = SecKeyRef(nullptr);
	const auto status = FindKey(tag, context, &stored);
	const auto releaseStored = ReleaseLater(stored);
	if (status != errSecSuccess) {
		LOG(("Wallet Error: Device key is not stored, code %1."
			).arg(status));
		return false;
	}
	const auto expected = PublicKeyBytes(key);
	return !expected.isEmpty() && (PublicKeyBytes(stored) == expected);
}

[[nodiscard]] QByteArray Encrypt(
		SecKeyRef key,
		const Wallet::SecureBytes &secret,
		CFErrorRef *error) {
	const auto publicKey = SecKeyCopyPublicKey(key);
	if (!publicKey) {
		return QByteArray();
	}
	const auto releasePublicKey = ReleaseLater(publicKey);
	const auto span = secret.span();
	const auto plain = CFDataCreateWithBytesNoCopy(
		kCFAllocatorDefault,
		reinterpret_cast<const UInt8*>(span.data()),
		span.size(),
		kCFAllocatorNull);
	const auto releasePlain = ReleaseLater(plain);
	const auto sealed = SecKeyCreateEncryptedData(
		publicKey,
		kAlgorithm,
		plain,
		error);
	const auto releaseSealed = ReleaseLater(sealed);
	return sealed ? QByteArray::fromCFData(sealed) : QByteArray();
}

[[nodiscard]] Sealed SealNow(const Wallet::SecureBytes &secret) {
	@autoreleasepool {

	auto payload = Payload{
		.tag = "tele.wallet." + QUuid::createUuid().toRfc4122().toHex(),
	};
	auto error = CFErrorRef(nullptr);
	const auto releaseError = ReleaseLater(error);
	const auto key = CreateKey(payload.tag, &error);
	const auto releaseKey = ReleaseLater(key);
	if (key && StoredKeyMatches(payload.tag, key)) {
		payload.sealed = Encrypt(key, secret, &error);
	}
	if (error) {
		LogError(error);
	}
	if (payload.sealed.isEmpty()) {
		if (key) {
			DeleteKey(payload.tag);
		}
		return {};
	}
	return {
		.payload = SerializePayload(payload),
		.error = ProtectionError::None,
	};

	}
}

[[nodiscard]] Opened Decrypt(const OpenOperation &operation) {
	@autoreleasepool {

	const auto sealed = operation.sealed.toCFData();
	const auto releaseSealed = ReleaseLater(sealed);
	auto error = CFErrorRef(nullptr);
	const auto releaseError = ReleaseLater(error);
	const auto plain = SecKeyCreateDecryptedData(
		operation.key,
		kAlgorithm,
		sealed,
		&error);
	const auto releasePlain = ReleaseLater(plain);
	if (!plain) {
		return { .error = Classify(error) };
	}
	return {
		.secret = Wallet::SecureBytes(bytes::make_span(
			CFDataGetBytePtr(plain),
			CFDataGetLength(plain))),
		.error = ProtectionError::None,
	};

	}
}

void Answer(Fn<void(Opened)> done, Opened result) {
	crl::on_main([
		done = std::move(done),
		result = std::move(result)
	]() mutable {
		done(std::move(result));
	});
}

} // namespace

bool DeviceLockEnabled() {
	LAContext *context = [[[LAContext alloc] init] autorelease];
	return [context
		canEvaluatePolicy:LAPolicyDeviceOwnerAuthentication
		error:nil];
}

QString DeviceLockName() {
	LAContext *context = [[[LAContext alloc] init] autorelease];
	if ([context
			canEvaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics
			error:nil]) {
		switch (context.biometryType) {
		case LABiometryTypeFaceID: return u"Face ID"_q;
		case LABiometryTypeTouchID: return u"Touch ID"_q;
		default: break;
		}
	}
	return QString();
}

void Seal(Wallet::SecureBytes secret, Fn<void(Sealed)> done) {
	if (!DeviceLockEnabled()) {
		crl::on_main([done = std::move(done)] {
			done({ .error = ProtectionError::DeviceLockOff });
		});
		return;
	}
	crl::async([
		secret = std::move(secret),
		done = std::move(done)
	]() mutable {
		auto result = SealNow(secret);
		crl::on_main([
			done = std::move(done),
			result = std::move(result)
		]() mutable {
			done(std::move(result));
		});
	});
}

void Open(
		const QByteArray &payload,
		const QString &reason,
		Fn<void(Opened)> done) {
	@autoreleasepool {

	auto parsed = ParsePayload(payload);
	if (!parsed) {
		Answer(std::move(done), { .error = ProtectionError::Corrupt });
		return;
	}
	const auto operation = std::make_shared<OpenOperation>();
	operation->context = [[LAContext alloc] init];
	operation->sealed = std::move(parsed->sealed);
	operation->done = std::move(done);
	const auto status = FindKey(
		parsed->tag,
		operation->context,
		&operation->key);
	if (status != errSecSuccess) {
		LOG(("Wallet Error: Device key is not found, code %1."
			).arg(status));
		Answer(
			std::move(operation->done),
			{ .error = ClassifyStatus(status) });
		return;
	}
	[operation->context
		evaluatePolicy:LAPolicyDeviceOwnerAuthentication
		localizedReason:Q2NSString(reason)
		reply:^(BOOL success, NSError *error) {
			Answer(std::move(operation->done), success
				? Decrypt(*operation)
				: Opened{ .error = Classify((CFErrorRef)error) });
		}];

	}
}

void Forget(const QByteArray &payload) {
	@autoreleasepool {

	if (const auto parsed = ParsePayload(payload)) {
		DeleteKey(parsed->tag);
	}

	}
}

void CopySecret(const QString &text, crl::time lifetime) {
	@autoreleasepool {

	[[UIPasteboard generalPasteboard]
		setItems:@[@{
			UTTypeUTF8PlainText.identifier: Q2NSString(text),
		}]
		options:@{
			UIPasteboardOptionLocalOnly: @YES,
			UIPasteboardOptionExpirationDate: [NSDate
				dateWithTimeIntervalSinceNow:(lifetime / 1000.)],
		}];

	}
}

} // namespace Platform::WalletKeys

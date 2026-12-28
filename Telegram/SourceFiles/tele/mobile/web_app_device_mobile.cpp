#include "tele/mobile/web_app_device_mobile.h"

#include "base/random.h"
#include "base/system_unlock.h"
#include "core/current_geo_location.h"
#include "data/data_user.h"
#include "main/main_account.h"
#include "main/main_session.h"
#include "platform/platform_current_geo_location.h"
#include "platform/platform_wallet_keys.h"
#include "platform/platform_web_app_device.h"
#include "storage/storage_account.h"
#include "tele/tele_lowercase.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"

#include <QtCore/QJsonObject>

namespace Tele::Mobile {
namespace {

namespace Device = Platform::WebAppDevice;

constexpr auto kMinInterval = 20;
constexpr auto kMaxInterval = 1000;
constexpr auto kMaxTokenSize = 1024;

[[nodiscard]] QString EventPrefix(Device::Motion motion) {
	using Motion = Device::Motion;
	switch (motion) {
	case Motion::Accelerometer: return u"accelerometer"_q;
	case Motion::Gyroscope: return u"gyroscope"_q;
	case Motion::Orientation:
	case Motion::AbsoluteOrientation: return u"device_orientation"_q;
	}
	Unexpected("Motion in EventPrefix.");
}

[[nodiscard]] QJsonObject MotionPayload(
		Device::Motion motion,
		const Device::MotionSample &sample) {
	using Motion = Device::Motion;
	if (motion == Motion::Accelerometer || motion == Motion::Gyroscope) {
		return {
			{ u"x"_q, sample.x },
			{ u"y"_q, sample.y },
			{ u"z"_q, sample.z },
		};
	}
	return {
		{ u"absolute"_q, (motion == Motion::AbsoluteOrientation) },
		{ u"alpha"_q, sample.x / 180. * M_PI },
		{ u"beta"_q, sample.y / 180. * M_PI },
		{ u"gamma"_q, sample.z / 180. * M_PI },
	};
}

[[nodiscard]] std::optional<Device::Haptic> ParseHaptic(
		const QJsonObject &args) {
	using Haptic = Device::Haptic;
	const auto type = args.value(u"type"_q).toString();
	if (type == u"selection_change"_q) {
		return Haptic::Selection;
	} else if (type == u"notification"_q) {
		const auto kind = args.value(u"notification_type"_q).toString();
		return (kind == u"error"_q)
			? Haptic::Error
			: (kind == u"warning"_q)
			? Haptic::Warning
			: (kind == u"success"_q)
			? std::make_optional(Haptic::Success)
			: std::nullopt;
	} else if (type != u"impact"_q) {
		return std::nullopt;
	}
	const auto style = args.value(u"impact_style"_q).toString();
	return (style == u"light"_q)
		? Haptic::Light
		: (style == u"medium"_q)
		? Haptic::Medium
		: (style == u"heavy"_q)
		? Haptic::Heavy
		: (style == u"rigid"_q)
		? Haptic::Rigid
		: (style == u"soft"_q)
		? std::make_optional(Haptic::Soft)
		: std::nullopt;
}

} // namespace

WebAppDevice::WebAppDevice(
	not_null<UserData*> bot,
	Fn<std::shared_ptr<Ui::Show>()> show)
: _bot(bot)
, _show(std::move(show)) {
}

WebAppDevice::~WebAppDevice() = default;

bool WebAppDevice::handle(
		const QString &command,
		const QJsonObject &args,
		Reply reply) {
	if (command == u"web_app_trigger_haptic_feedback"_q) {
		haptic(args);
	} else if (command == u"web_app_start_accelerometer"_q) {
		startSensor(Sensor::Accelerometer, args, std::move(reply));
	} else if (command == u"web_app_stop_accelerometer"_q) {
		stopSensor(Sensor::Accelerometer, std::move(reply));
	} else if (command == u"web_app_start_gyroscope"_q) {
		startSensor(Sensor::Gyroscope, args, std::move(reply));
	} else if (command == u"web_app_stop_gyroscope"_q) {
		stopSensor(Sensor::Gyroscope, std::move(reply));
	} else if (command == u"web_app_start_device_orientation"_q) {
		startSensor(Sensor::Orientation, args, std::move(reply));
	} else if (command == u"web_app_stop_device_orientation"_q) {
		stopSensor(Sensor::Orientation, std::move(reply));
	} else if (command == u"web_app_check_location"_q) {
		checkLocation(std::move(reply));
	} else if (command == u"web_app_request_location"_q) {
		requestLocation(std::move(reply));
	} else if (command == u"web_app_open_location_settings"_q) {
		editLocation(std::move(reply));
	} else if (command == u"web_app_biometry_open_settings"_q) {
		editBiometry(std::move(reply));
	} else if (command == u"web_app_biometry_get_info"_q) {
		sendBiometry(std::move(reply));
	} else if (command == u"web_app_biometry_request_access"_q) {
		requestBiometry(args, std::move(reply));
	} else if (command == u"web_app_biometry_request_auth"_q) {
		authBiometry(args, std::move(reply));
	} else if (command == u"web_app_biometry_update_token"_q) {
		updateBiometry(args, std::move(reply));
	} else {
		return false;
	}
	return true;
}

void WebAppDevice::haptic(const QJsonObject &args) {
	if (const auto parsed = ParseHaptic(args)) {
		Device::PlayHaptic(*parsed);
	}
}

void WebAppDevice::startSensor(
		Sensor sensor,
		const QJsonObject &args,
		Reply reply) {
	const auto absolute = args.value(u"need_absolute"_q).toBool();
	const auto motion = (sensor == Sensor::Accelerometer)
		? Device::Motion::Accelerometer
		: (sensor == Sensor::Gyroscope)
		? Device::Motion::Gyroscope
		: absolute
		? Device::Motion::AbsoluteOrientation
		: Device::Motion::Orientation;
	const auto prefix = EventPrefix(motion);
	if (!Device::MotionSupported(motion)) {
		reply(prefix + u"_failed"_q, {
			{ u"error"_q, u"UNSUPPORTED"_q },
		});
		return;
	}
	const auto interval = std::clamp(
		args.value(u"refresh_rate"_q).toInt(kMaxInterval),
		kMinInterval,
		kMaxInterval);
	auto &lifetime = _sensors[sensor];
	lifetime.destroy();
	reply(prefix + u"_started"_q, {});
	Device::MotionValues(
		motion,
		interval
	) | rpl::on_next([=](const Device::MotionSample &sample) {
		reply(prefix + u"_changed"_q, MotionPayload(motion, sample));
	}, lifetime);
}

void WebAppDevice::stopSensor(Sensor sensor, Reply reply) {
	_sensors.remove(sensor);
	reply(((sensor == Sensor::Accelerometer)
		? u"accelerometer"_q
		: (sensor == Sensor::Gyroscope)
		? u"gyroscope"_q
		: u"device_orientation"_q) + u"_stopped"_q, {});
}

void WebAppDevice::checkLocation(Reply reply) {
	const auto asked = _bot->session().local().readPref<int>(
		key("location"));
	reply(u"location_checked"_q, {
		{ u"available"_q, true },
		{ u"access_requested"_q, (asked != 0) },
		{ u"access_granted"_q, (asked == 1) },
	});
}

void WebAppDevice::requestLocation(Reply reply) {
	const auto unavailable = [=] {
		reply(u"location_requested"_q, { { u"available"_q, false } });
	};
	const auto resolve = [=] {
		if (std::exchange(_locating, true)) {
			return;
		}
		Platform::ResolveCurrentExactLocation(crl::guard(this, [=](
				Core::GeoLocation location) {
			_locating = false;
			if (!location.exact()) {
				unavailable();
				return;
			}
			reply(u"location_requested"_q, {
				{ u"available"_q, true },
				{ u"latitude"_q, location.point.x() },
				{ u"longitude"_q, location.point.y() },
			});
		}));
	};
	const auto local = &_bot->session().local();
	const auto asked = local->readPref<int>(key("location"));
	if (asked == 1) {
		resolve();
		return;
	} else if (asked) {
		unavailable();
		return;
	}
	const auto access = Access::Location;
	if (_asking == access) {
		return;
	}
	ask(access, accessText(access), [=](std::optional<bool> allowed) {
		if (allowed) {
			local->writePref<int>(key("location"), *allowed ? 1 : 2);
		}
		if (allowed.value_or(false)) {
			resolve();
		} else {
			unavailable();
		}
	});
}

void WebAppDevice::editLocation(Reply reply) {
	const auto local = &_bot->session().local();
	const auto access = Access::Location;
	if (_asking || !local->readPref<int>(key("location"))) {
		return;
	}
	ask(access, accessText(access), [=](std::optional<bool> allowed) {
		if (allowed) {
			local->writePref<int>(key("location"), *allowed ? 1 : 2);
			checkLocation(reply);
		}
	});
}

WebAppDevice::Biometry WebAppDevice::readBiometry() const {
	auto &local = _bot->session().local();
	const auto state = local.readPref<int>(key("biometry"));
	return {
		.device = local.readPref<QString>(key("biometry_device")),
		.sealed = QByteArray::fromBase64(
			local.readPref<QString>(key("biometry_sealed")).toLatin1()),
		.requested = (state != 0),
		.granted = (state == 1),
	};
}

void WebAppDevice::writeBiometry(const Biometry &data) {
	auto &local = _bot->session().local();
	local.writePref<int>(
		key("biometry"),
		!data.requested ? 0 : data.granted ? 1 : 2);
	local.writePref<QString>(key("biometry_device"), data.device);
	local.writePref<QString>(
		key("biometry_sealed"),
		QString::fromLatin1(data.sealed.toBase64()));
}

void WebAppDevice::sendBiometry(Reply reply) {
	const auto type = Device::BiometryType();
	if (type == Device::Biometry::None) {
		reply(u"biometry_info_received"_q, { { u"available"_q, false } });
		return;
	}
	auto data = readBiometry();
	if (data.device.isEmpty()) {
		auto bytes = QByteArray(16, Qt::Uninitialized);
		base::RandomFill(bytes.data(), bytes.size());
		data.device = QString::fromLatin1(bytes.toHex());
		writeBiometry(data);
	}
	reply(u"biometry_info_received"_q, {
		{ u"available"_q, true },
		{ u"type"_q, (type == Device::Biometry::Face)
			? u"face"_q
			: u"finger"_q },
		{ u"access_requested"_q, data.requested },
		{ u"access_granted"_q, data.granted },
		{ u"token_saved"_q, !data.sealed.isEmpty() },
		{ u"device_id"_q, data.device },
	});
}

void WebAppDevice::requestBiometry(const QJsonObject &args, Reply reply) {
	const auto data = readBiometry();
	if (data.requested || Device::BiometryType() == Device::Biometry::None) {
		sendBiometry(std::move(reply));
		return;
	}
	const auto access = Access::Biometry;
	if (_asking == access) {
		return;
	}
	const auto reason = args.value(u"reason"_q).toString().left(128);
	auto text = accessText(access);
	if (!reason.isEmpty()) {
		text += u"\n\n"_q + reason;
	}
	ask(access, text, [=](std::optional<bool> allowed) {
		if (allowed) {
			saveBiometryAccess(*allowed);
		}
		sendBiometry(reply);
	});
}

void WebAppDevice::editBiometry(Reply reply) {
	const auto access = Access::Biometry;
	if (_asking || !readBiometry().requested) {
		return;
	}
	ask(access, accessText(access), [=](std::optional<bool> allowed) {
		if (allowed) {
			saveBiometryAccess(*allowed);
			sendBiometry(reply);
		}
	});
}

void WebAppDevice::saveBiometryAccess(bool allowed) {
	auto now = readBiometry();
	now.requested = true;
	now.granted = allowed;
	writeBiometry(now);
	if (!allowed) {
		replaceToken(QByteArray());
	}
}

void WebAppDevice::authBiometry(const QJsonObject &args, Reply reply) {
	const auto failed = [=] {
		reply(u"biometry_auth_requested"_q, { { u"status"_q, u"failed"_q } });
	};
	const auto authorized = [=](const QString &token) {
		reply(u"biometry_auth_requested"_q, {
			{ u"status"_q, u"authorized"_q },
			{ u"token"_q, token },
		});
	};
	const auto data = readBiometry();
	if (!data.granted) {
		failed();
		return;
	} else if (_unlocking) {
		return;
	} else if (data.sealed.isEmpty()) {
		unlock(unlockReason(args), [=](bool success) {
			if (success) {
				authorized(QString());
			} else {
				failed();
			}
		});
		return;
	}
	_unlocking = true;
	Platform::WalletKeys::Open(
		data.sealed,
		unlockReason(args),
		crl::guard(this, [=](Platform::WalletKeys::Opened result) {
			_unlocking = false;
			if (result.error != Wallet::ProtectionError::None) {
				failed();
				return;
			}
			const auto span = result.secret.span();
			authorized(QString::fromUtf8(
				reinterpret_cast<const char*>(span.data()),
				span.size()));
		}));
}

void WebAppDevice::updateBiometry(const QJsonObject &args, Reply reply) {
	const auto status = [=](const QString &value) {
		reply(u"biometry_token_updated"_q, { { u"status"_q, value } });
	};
	const auto token = args.value(u"token"_q).toString();
	if (!readBiometry().granted
		|| _unlocking
		|| token.size() > kMaxTokenSize) {
		status(u"failed"_q);
		return;
	}
	unlock(unlockReason(args), [=](bool success) {
		if (!success) {
			status(u"failed"_q);
			return;
		} else if (token.isEmpty()) {
			replaceToken(QByteArray());
			status(u"removed"_q);
			return;
		}
		Platform::WalletKeys::Seal(
			Wallet::SecureBytes(token.toUtf8()),
			crl::guard(this, [=](Platform::WalletKeys::Sealed result) {
				if (result.error != Wallet::ProtectionError::None) {
					status(u"failed"_q);
					return;
				}
				replaceToken(result.payload);
				status(u"updated"_q);
			}));
	});
}

void WebAppDevice::replaceToken(const QByteArray &sealed) {
	auto now = readBiometry();
	const auto was = std::exchange(now.sealed, sealed);
	writeBiometry(now);
	if (!was.isEmpty()) {
		Platform::WalletKeys::Forget(was);
	}
}

QString WebAppDevice::unlockReason(const QJsonObject &args) const {
	const auto reason = args.value(u"reason"_q).toString().left(128);
	return reason.isEmpty() ? _bot->name() : reason;
}

void WebAppDevice::unlock(const QString &reason, Fn<void(bool)> done) {
	const auto show = _show();
	if (!show || !show->valid()) {
		done(false);
		return;
	}
	_unlocking = true;
	const auto weak = base::make_weak(this);
	base::SuggestSystemUnlock(
		show->toastParent(),
		reason,
		[=](base::SystemUnlockResult result) {
			crl::on_main(weak, [=] {
				_unlocking = false;
				done(result == base::SystemUnlockResult::Success);
			});
		});
}

void WebAppDevice::ask(
		Access access,
		QString text,
		Fn<void(std::optional<bool>)> done) {
	const auto show = _show();
	if (_asking || !show || !show->valid()) {
		done(std::nullopt);
		return;
	}
	_asking = access;
	const auto answer = crl::guard(this, [=](std::optional<bool> allowed) {
		if (base::take(_asking)) {
			done(allowed);
		}
	});
	const auto save = [=](bool allowed) {
		return [=](Fn<void()> close) {
			answer(allowed);
			close();
		};
	};
	auto box = Ui::MakeConfirmBox({
		.text = std::move(text),
		.confirmed = save(true),
		.cancelled = save(false),
		.confirmText = Lower(u"Allow"_q),
		.cancelText = Lower(u"Don't allow"_q),
		.strictCancel = true,
	});
	box->boxClosing() | rpl::on_next([=] {
		answer(std::nullopt);
	}, box->lifetime());
	show->show(std::move(box));
}

QString WebAppDevice::accessText(Access access) const {
	return ((access == Access::Location)
		? Lower(u"Let %1 use your location?"_q)
		: Lower(u"Let %1 unlock with your face or fingerprint?"_q)
	).arg(_bot->name());
}

std::string WebAppDevice::key(const char *name) const {
	return "tele_webapp_"
		+ std::string(name)
		+ '_'
		+ std::to_string(peerToUser(_bot->id).bare);
}

} // namespace Tele::Mobile

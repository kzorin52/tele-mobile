#pragma once

#include "base/weak_ptr.h"

class QJsonObject;
class UserData;

namespace Ui {
class Show;
} // namespace Ui

namespace Tele::Mobile {

class WebAppDevice final : public base::has_weak_ptr {
public:
	using Reply = Fn<void(QString event, QJsonObject data)>;

	WebAppDevice(not_null<UserData*> bot, Fn<std::shared_ptr<Ui::Show>()> show);
	~WebAppDevice();

	[[nodiscard]] bool handle(
		const QString &command,
		const QJsonObject &args,
		Reply reply);

private:
	struct Biometry {
		QString device;
		QByteArray sealed;
		bool requested = false;
		bool granted = false;
	};
	enum class Access {
		Location,
		Biometry,
	};
	enum class Sensor {
		Accelerometer,
		Gyroscope,
		Orientation,
	};

	void haptic(const QJsonObject &args);
	void startSensor(Sensor sensor, const QJsonObject &args, Reply reply);
	void stopSensor(Sensor sensor, Reply reply);

	void checkLocation(Reply reply);
	void editLocation(Reply reply);
	void requestLocation(Reply reply);

	[[nodiscard]] Biometry readBiometry() const;
	void writeBiometry(const Biometry &data);
	void sendBiometry(Reply reply);
	void editBiometry(Reply reply);
	void saveBiometryAccess(bool allowed);
	void requestBiometry(const QJsonObject &args, Reply reply);
	void authBiometry(const QJsonObject &args, Reply reply);
	void updateBiometry(const QJsonObject &args, Reply reply);
	void replaceToken(const QByteArray &sealed);
	void unlock(const QString &reason, Fn<void(bool)> done);
	[[nodiscard]] QString unlockReason(const QJsonObject &args) const;

	void ask(
		Access access,
		QString text,
		Fn<void(std::optional<bool>)> done);
	[[nodiscard]] QString accessText(Access access) const;
	[[nodiscard]] std::string key(const char *name) const;

	const not_null<UserData*> _bot;
	const Fn<std::shared_ptr<Ui::Show>()> _show;
	base::flat_map<Sensor, rpl::lifetime> _sensors;
	std::optional<Access> _asking;
	bool _locating = false;
	bool _unlocking = false;

};

} // namespace Tele::Mobile

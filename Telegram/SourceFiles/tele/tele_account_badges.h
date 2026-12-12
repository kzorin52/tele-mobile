#pragma once

class UserData;

namespace style {
struct SettingsButton;
struct InfoPeerBadge;
} // namespace style

namespace Ui {
class SettingsButton;
} // namespace Ui

namespace Info::Profile {
class Badge;
} // namespace Info::Profile

namespace Tele {

[[nodiscard]] const style::SettingsButton &AccountButtonStyle(
	not_null<UserData*> user);
void AddAccountBotVerify(
	not_null<Ui::SettingsButton*> button,
	not_null<UserData*> user,
	Fn<bool()> paused);

class CoverBadges final {
public:
	CoverBadges(
		not_null<QWidget*> parent,
		not_null<UserData*> user,
		Fn<bool()> paused,
		const style::InfoPeerBadge *verifiedSt = nullptr);
	~CoverBadges();

	[[nodiscard]] rpl::producer<> updated() const;
	[[nodiscard]] int leftSkip() const;
	[[nodiscard]] int rightWidth() const;
	void move(int left, int right, int top, int bottom);

private:
	const std::unique_ptr<Info::Profile::Badge> _botVerify;
	const std::unique_ptr<Info::Profile::Badge> _verified;
	const int _verifiedSkip = 0;

};

} // namespace Tele

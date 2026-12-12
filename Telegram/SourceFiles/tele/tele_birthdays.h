#pragma once

namespace Data {
class Birthday;
} // namespace Data

namespace Tele {

[[nodiscard]] bool BirthdayToday(Data::Birthday date);
[[nodiscard]] rpl::producer<bool> BirthdayTodayValue(Data::Birthday date);

} // namespace Tele

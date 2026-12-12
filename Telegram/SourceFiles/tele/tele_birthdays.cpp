#include "tele/tele_birthdays.h"

#include "data/data_birthday.h"
#include "tele/tele_options.h"

namespace Tele {

bool BirthdayToday(Data::Birthday date) {
	return !HideBirthdays() && Data::IsBirthdayToday(date);
}

rpl::producer<bool> BirthdayTodayValue(Data::Birthday date) {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		HideBirthdaysChanges()
	) | rpl::map([=]() -> rpl::producer<bool> {
		if (HideBirthdays()) {
			return rpl::single(false);
		}
		return Data::IsBirthdayTodayValue(date);
	}) | rpl::flatten_latest(
	) | rpl::distinct_until_changed();
}

} // namespace Tele

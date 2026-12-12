#pragma once

namespace Data {
class LocationPoint;
} // namespace Data

namespace Tele {

void LaunchMaps(const Data::LocationPoint &point, Fn<void()> fail);
[[nodiscard]] ClickHandlerPtr LocationLink(
	const Data::LocationPoint &point,
	const QString &title);

} // namespace Tele

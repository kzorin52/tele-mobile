#pragma once

namespace Tele {

void ScrollStatsStarted(not_null<QWidget*> scroll);
void ScrollStatsFrame(not_null<QWidget*> scroll);
void ScrollStatsFinished(not_null<QWidget*> scroll);

} // namespace Tele

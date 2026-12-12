#pragma once

#include "base/object_ptr.h"

namespace Ui {
class RpWidget;
} // namespace Ui

namespace style {
struct FlatLabel;
} // namespace style

namespace Tele {

enum class MascotFace {
	Look,
	Confused,
};

[[nodiscard]] const style::icon &MascotSettingsIcon();
[[nodiscard]] object_ptr<Ui::RpWidget> MakeMascotEmptyState(
	not_null<QWidget*> parent,
	MascotFace face,
	rpl::producer<QString> text,
	const style::FlatLabel &st);

[[nodiscard]] QPainterPath MascotBubble();

struct MascotHeader {
	object_ptr<Ui::RpWidget> widget;
	Fn<void()> play;
};
[[nodiscard]] MascotHeader MakeHappyMascotHeader(not_null<QWidget*> parent);
[[nodiscard]] object_ptr<Ui::RpWidget> MakeWatchingMascot(
	not_null<QWidget*> parent);

} // namespace Tele

/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "platform/platform_overlay_widget.h"
#include "base/object_ptr.h"

namespace Ui {
class AbstractButton;
} // namespace Ui

namespace Platform {

class MobileOverlayWidgetHelper final : public OverlayWidgetHelper {
public:
	explicit MobileOverlayWidgetHelper(not_null<Ui::RpWindow*> window);
	~MobileOverlayWidgetHelper();

	void orderWidgets() override;
	bool skipTitleHitTest(QPoint position) override;
	rpl::producer<bool> controlsSideRightValue() override;
	void afterShow(bool fullscreen) override;
	void minimize(not_null<Ui::RpWindow*> window) override;
	void clearState() override;
	void setControlsOpacity(float64 opacity) override;
	rpl::producer<int> topNotchSkipValue() override;

private:
	void setupCloseButton();

	const not_null<Ui::RpWindow*> _window;
	const object_ptr<Ui::AbstractButton> _close;
	float64 _controlsOpacity = 1.;

};

} // namespace Platform

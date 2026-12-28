#include "tele/mobile/mobile_shell.h"

#include "base/basic_types.h"
#include "core/application.h"
#include "data/data_forum_topic.h"
#include "data/data_saved_sublist.h"
#include "data/data_thread.h"
#include "info/info_controller.h"
#include "info/info_memento.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "tele/mobile/mobile_mode.h"
#include "ui/style/style_core_scale.h"
#include "ui/ui_phone_mode.h"
#include "window/window_controller.h"
#include "window/window_separate_id.h"
#include "window/window_session_controller.h"

#include <QtWidgets/QApplication>

namespace Tele::Mobile {
namespace {

constexpr auto kPhoneWidth = 440;
constexpr auto kPhoneHeight = 956;

[[nodiscard]] QPointer<QWidget> &LastInput() {
	static auto result = QPointer<QWidget>();
	return result;
}

[[nodiscard]] std::shared_ptr<Info::Memento> SharedMediaMemento(
		const Window::SeparateId &id) {
	const auto type = id.sharedMediaType;
	if (const auto topic = id.thread->asTopic()) {
		return std::make_shared<Info::Memento>(topic, type);
	} else if (const auto sublist = id.thread->asSublist()) {
		return std::make_shared<Info::Memento>(sublist, type);
	}
	return std::make_shared<Info::Memento>(id.thread->peer(), type);
}

} // namespace

int ColumnWidth(int bodyWidth) {
	const auto insets = Ui::PhoneInsets();
	return bodyWidth - insets.left() - insets.right();
}

QRect InitialGeometry(QRect geometry) {
	return Enabled()
		? QRect(
			geometry.topLeft(),
			style::ConvertScale(QSize(kPhoneWidth, kPhoneHeight)))
		: geometry;
}

bool SkipAutoFocus(bool focused) {
	return Enabled() && !focused;
}

void RememberInput() {
	const auto focused = Enabled() ? QApplication::focusWidget() : nullptr;
	LastInput() = (focused
		&& focused->testAttribute(Qt::WA_InputMethodEnabled))
		? focused
		: nullptr;
}

bool RestoreInput() {
	const auto input = base::take(LastInput());
	if (!input || !input->isVisible() || !input->isEnabled()) {
		return false;
	}
	input->setFocus();
	return true;
}

bool ShowInSameWindow(
		not_null<Window::SessionController*> controller,
		const Window::SeparateId &id,
		MsgId msgId) {
	using Type = Window::SeparateType;
	using Way = Window::SectionShow::Way;
	if (!Enabled()) {
		return false;
	}
	switch (id.type) {
	case Type::Primary: Core::App().domain().maybeActivate(id.account); break;
	case Type::Archive: controller->openFolder(id.folder()); break;
	case Type::News: controller->openNews(); break;
	case Type::Community:
		if (const auto info = id.community()) {
			controller->openCommunity(info);
		}
		break;
	case Type::Forum:
		if (const auto forum = id.forum()) {
			controller->showForum(forum, Way::ClearStack);
		}
		break;
	case Type::SharedMedia:
		controller->showSection(SharedMediaMemento(id));
		break;
	case Type::Chat:
	case Type::SavedSublist:
		controller->showThread(id.thread, msgId, Way::ClearStack);
		break;
	}
	return true;
}

Window::Controller *RedirectSeparateWindow(
		const Window::SeparateId &id,
		MsgId msgId) {
	const auto window = Enabled()
		? Core::App().activePrimaryWindow()
		: nullptr;
	if (!window) {
		return nullptr;
	}
	Core::App().domain().maybeActivate(id.account);
	const auto controller = window->sessionController();
	if (!id.primary()
		&& controller
		&& &controller->session().account() == id.account) {
		ShowInSameWindow(controller, id, msgId);
	}
	return window;
}

} // namespace Tele::Mobile

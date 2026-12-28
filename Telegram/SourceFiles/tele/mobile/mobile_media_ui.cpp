#include "tele/mobile/mobile_media_ui.h"

#include "base/timer_rpl.h"
#include "core/application.h"
#include "lang/lang_keys.h"
#include "platform/platform_specific.h"
#include "tele/tele_lowercase.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_controller.h"
#include "styles/style_layers.h"
#include "styles/style_media_player.h"
#include "styles/style_menu_icons.h"

#include <QtGui/QCursor>

namespace Tele::Mobile {
namespace {

constexpr auto kPreferredTimeout = crl::time(1000);
constexpr auto kProgressInterval = crl::time(100);

struct Preferred {
	MediaSource source = MediaSource::Ask;
	crl::time when = 0;
};

[[nodiscard]] Preferred &CurrentPreferred() {
	static auto result = Preferred();
	return result;
}

void PreparingBox(
		not_null<Ui::GenericBox*> box,
		Fn<float64()> progress,
		Fn<void()> cancel) {
	box->setTitle(rpl::single(Lower(u"Preparing..."_q)));
	box->setCloseByOutsideClick(false);
	const auto slider = box->addRow(
		object_ptr<Ui::FilledSlider>(box, st::mediaPlayerPlayback));
	slider->resize(slider->width(), st::mediaPlayerPlayback.fullWidth);
	slider->setAttribute(Qt::WA_TransparentForMouseEvents);
	slider->setFocusPolicy(Qt::NoFocus);
	base::timer_each(
		kProgressInterval
	) | rpl::on_next([=] {
		slider->setValue(std::clamp(progress(), 0., 1.));
	}, slider->lifetime());
	box->boxClosing() | rpl::on_next(cancel, box->lifetime());
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

} // namespace

void PreferMediaSource(MediaSource source) {
	CurrentPreferred() = { source, crl::now() };
}

MediaSource TakePreferredMediaSource() {
	const auto taken = base::take(CurrentPreferred());
	return (crl::now() - taken.when < kPreferredTimeout)
		? taken.source
		: MediaSource::Ask;
}

void ShowMediaMenu(QPointer<QWidget> parent, MediaMenu &&args) {
	const auto window = parent
		? parent.data()
		: Core::App().getFileDialogParent();
	if (!window) {
		args.cancelled();
		return;
	}
	const auto chosen = std::make_shared<bool>(false);
	const auto choose = [=, callback = args.chosen](MediaSource source) {
		return [=] {
			*chosen = true;
			callback(source);
		};
	};
	const auto menu = Ui::CreateChild<Ui::PopupMenu>(
		window,
		st::popupMenuWithIcons);
	menu->addAction(
		args.library,
		choose(MediaSource::Library),
		&st::menuIconPhoto);
	menu->addAction(
		tr::lng_attach_file(tr::now),
		choose(MediaSource::Files),
		&st::menuIconFile);
	if (args.camera) {
		menu->addAction(
			tr::lng_attach_camera(tr::now),
			choose(MediaSource::Camera),
			&st::menuIconCamera);
	}
	menu->setDestroyedCallback([=, cancelled = args.cancelled] {
		if (!*chosen) {
			crl::on_main(cancelled);
		}
	});
	menu->popup(QCursor::pos());
}

Fn<void()> ShowPreparingBox(Fn<float64()> progress, Fn<void()> cancel) {
	const auto window = Core::App().activeWindow();
	if (!window) {
		return [] {};
	}
	const auto box = window->uiShow()->show(
		Box(PreparingBox, std::move(progress), std::move(cancel)));
	return [=] {
		if (const auto strong = box.get()) {
			strong->closeBox();
		}
	};
}

void ShowCameraDenied() {
	const auto window = Core::App().activeWindow();
	if (!window) {
		return;
	}
	window->uiShow()->show(Ui::MakeConfirmBox({
		.text = Lower(u"Allow camera access in Settings."_q),
		.confirmed = [](Fn<void()> close) {
			Platform::OpenSystemSettingsForPermission(
				Platform::PermissionType::Camera);
			close();
		},
		.confirmText = tr::lng_menu_settings(),
	}));
}

void ShowMediaFailed() {
	if (const auto window = Core::App().activeWindow()) {
		window->uiShow()->showToast(
			Lower(u"Some files couldn't be loaded."_q));
	}
}

} // namespace Tele::Mobile

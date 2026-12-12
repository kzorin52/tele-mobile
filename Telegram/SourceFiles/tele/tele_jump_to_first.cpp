#include "tele/tele_jump_to_first.h"

#include "apiwrap.h"
#include "data/data_thread.h"
#include "dialogs/dialogs_key.h"
#include "main/main_session.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "window/window_session_controller.h"
#include "styles/style_menu_icons.h"

namespace Tele {

void AddJumpToFirstAction(
		not_null<Window::SessionController*> controller,
		Data::Thread *thread,
		const Ui::Menu::MenuCallback &addAction) {
	if (!JumpToFirst()
		|| !thread
		|| (!thread->asHistory() && !thread->asTopic())) {
		return;
	}
	const auto topic = (thread->asTopic() != nullptr);
	const auto weak = base::make_weak(controller);
	const auto weakThread = base::make_weak(thread);
	const auto open = [=](not_null<PeerData*> peer, MsgId id) {
		const auto strong = weak.get();
		if (!strong || !id) {
			return;
		} else if (!topic) {
			strong->showPeerHistory(
				peer,
				Window::SectionShow::Way::Forward,
				id);
		} else if (const auto strongThread = weakThread.get()) {
			strong->showThread(
				strongThread,
				id,
				Window::SectionShow::Way::Forward);
		}
	};
	addAction(Lower(u"Jump to the first message"_q), [=] {
		const auto strong = weak.get();
		const auto strongThread = weakThread.get();
		if (!strong || !strongThread) {
			return;
		}
		strong->session().api().resolveJumpToDate(
			Dialogs::Key(strongThread),
			QDate(1970, 1, 2),
			open);
	}, &st::menuIconShowInChat);
}

} // namespace Tele

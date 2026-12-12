#include "tele/tele_profile_preview.h"

#include "base/options.h"
#include "data/data_channel.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "dialogs/dialogs_indexed_list.h"
#include "dialogs/dialogs_main_list.h"
#include "history/history.h"
#include "info/profile/info_profile_text.h"
#include "info/profile/info_profile_values.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_menu_apply.h"
#include "tele/tele_options.h"
#include "tele/tele_peer_id.h"
#include "tele/tele_phones.h"
#include "ui/controls/userpic_button.h"
#include "ui/painter.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/menu/menu_toggle.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_info.h"
#include "styles/style_info_profile_actions.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Tele {
namespace {

[[nodiscard]] not_null<PeerData*> SamplePeer(
		not_null<Main::Session*> session) {
	for (const auto &row : *session->data().chatsList()->indexed()) {
		const auto history = row->history();
		const auto channel = history
			? history->peer->asBroadcast()
			: nullptr;
		if (channel
			&& channel->amIn()
			&& channel->hasUsername()
			&& channel->hasUserpic()) {
			return channel;
		}
	}
	return session->user();
}

void AddFormatToggle(
		not_null<Ui::PopupMenu*> menu,
		const char id[],
		const style::icon *icon,
		bool enabled) {
	const auto option = &base::options::lookup<bool>(id);
	auto item = base::make_unique_q<Ui::Menu::Toggle>(
		menu->menu(),
		menu->st().menu,
		Lower(option->name()),
		[=] { option->set(!option->value()); },
		icon,
		icon);
	item->setCheckable(true);
	item->setChecked(option->value());
	item->setEnabled(enabled);
	FitMenuToggle(item.get());
	menu->addAction(std::move(item));
}

[[nodiscard]] object_ptr<Ui::RpWidget> CreateHeader(
		not_null<QWidget*> parent,
		not_null<PeerData*> peer) {
	const auto &st = st::infoPersonalChannelUserpic;
	const auto &padding = st::infoProfileLabeledPadding;
	auto result = object_ptr<Ui::RpWidget>(parent);
	const auto raw = result.data();
	const auto userpic = Ui::CreateChild<Ui::UserpicButton>(raw, peer, st);
	userpic->setAttribute(Qt::WA_TransparentForMouseEvents);
	const auto name = Ui::CreateChild<Ui::FlatLabel>(
		raw,
		Info::Profile::NameValue(peer),
		st::settingsCoverName);
	name->setAttribute(Qt::WA_TransparentForMouseEvents);
	raw->resize(
		raw->width(),
		padding.top() + st.size.height() + padding.bottom());
	rpl::combine(
		raw->widthValue(),
		name->heightValue()
	) | rpl::on_next([=](int width, int) {
		const auto left = padding.left() + st.size.width() + padding.left();
		userpic->moveToLeft(padding.left(), padding.top(), width);
		name->resizeToNaturalWidth(
			std::max(width - left - padding.right(), 1));
		name->moveToLeft(
			left,
			padding.top() + (st.size.height() - name->height()) / 2,
			width);
	}, raw->lifetime());
	return result;
}

} // namespace

object_ptr<Ui::RpWidget> CreateProfilePreview(
		not_null<QWidget*> parent,
		not_null<Window::SessionController*> controller) {
	const auto peer = SamplePeer(&controller->session());
	auto result = object_ptr<Ui::VerticalLayout>(parent);
	const auto raw = result.data();
	raw->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(raw);
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(st::boxDividerBg);
		p.drawRoundedRect(
			raw->rect(),
			st::roundRadiusLarge,
			st::roundRadiusLarge);
	}, raw->lifetime());
	raw->add(CreateHeader(raw, peer));
	const auto add = [&](
			rpl::producer<TextWithEntities> label,
			rpl::producer<TextWithEntities> text) {
		auto line = Info::Profile::CreateTextWithLabel(
			raw,
			std::move(label),
			std::move(text),
			st::infoLabel,
			st::infoLabeledOneLine,
			st::infoProfileLabeledPadding,
			st::popupMenuWithIcons);
		const auto result = line.text;
		raw->add(std::move(line.wrap));
		return result;
	};
	if (const auto user = peer->asUser()) {
		add(
			tr::lng_info_mobile_label(tr::marked),
			ProfilePhoneValue(Info::Profile::PhoneWithSpoilerValue(
				user,
				Info::Profile::PhoneOrHiddenValue(user))));
		add(
			tr::lng_info_username_label(tr::marked),
			Info::Profile::UsernameValue(user, true));
	} else {
		add(
			tr::lng_info_link_label(tr::marked),
			Info::Profile::LinkValue(
				peer,
				true
			) | rpl::map([](const Info::Profile::LinkWithUrl &link) {
				return tr::marked(link.text.startsWith(u"https://"_q)
					? link.text.mid(u"https://"_q.size())
					: link.text);
			}));
	}
	const auto id = add(
		rpl::single(tr::marked(Lower(u"ID"_q))),
		PeerIdTextValue(peer));
	SetupPeerIdLabel(id, peer, controller);
	id->setContextMenuHook([=](Ui::FlatLabel::ContextMenuRequest request) {
		if (!request.selection.empty()) {
			id->fillContextMenu(request);
			return;
		}
		AddFormatToggle(
			request.menu,
			kOptionPeerIdsWithoutSpaces,
			&st::menuIconEdit,
			true);
		AddFormatToggle(
			request.menu,
			kOptionBotApiPeerIds,
			&st::menuIconBot,
			true);
		AddFormatToggle(
			request.menu,
			kOptionMergeIdDc,
			&st::menuIconIpAddress,
			ShowDc());
	});
	SetupPeerDcLabel(
		add(
			rpl::single(tr::marked(Lower(u"DC"_q))),
			PeerDcTextValue(peer)),
		peer,
		controller);
	return result;
}

} // namespace Tele

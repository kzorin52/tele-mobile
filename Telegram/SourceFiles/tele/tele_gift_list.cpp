#include "tele/tele_gift_list.h"

#include "api/api_credits.h"
#include "apiwrap.h"
#include "base/event_filter.h"
#include "base/unixtime.h"
#include "boxes/peer_list_box.h"
#include "boxes/peer_list_controllers.h"
#include "boxes/star_gift_box.h"
#include "boxes/transfer_gift_box.h"
#include "data/components/recent_shared_media_gifts.h"
#include "data/data_session.h"
#include "data/data_star_gift.h"
#include "data/data_user.h"
#include "history/view/controls/history_view_suggest_options.h"
#include "info/peer_gifts/info_peer_gifts_common.h"
#include "lang/lang_keys.h"
#include "lang/lang_tag.h"
#include "main/main_app_config.h"
#include "main/main_session.h"
#include "overview/overview_checkbox.h"
#include "settings/settings_credits_graphics.h"
#include "tele/tele_gift_batch.h"
#include "tele/tele_local_password.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "tele/tele_translations.h"
#include "ui/boxes/confirm_box.h"
#include "ui/controls/ton_common.h"
#include "ui/effects/ripple_animation.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/shadow.h"
#include "ui/widgets/tooltip.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_credits.h"
#include "styles/style_dialogs.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_overview.h"
#include "styles/style_widgets.h"

#include <QtWidgets/QApplication>

namespace Tele {
namespace {

constexpr auto kHiddenOpacity = 0.45;

struct State {
	State(
		not_null<Ui::RpWidget*> list,
		not_null<Ui::ScrollArea*> scroll,
		not_null<Window::SessionController*> window,
		not_null<PeerData*> peer,
		Fn<void()> refresh,
		Fn<std::vector<Data::GiftCollection>()> collections,
		Fn<void(int)> collectionChanged,
		Fn<const Data::SavedStarGift*(const Data::SavedStarGiftId&)> lookup);
	~State();

	const not_null<Ui::RpWidget*> list;
	const not_null<Ui::ScrollArea*> scroll;
	const not_null<Window::SessionController*> window;
	const not_null<PeerData*> peer;
	const Fn<void()> refresh;
	const Fn<std::vector<Data::GiftCollection>()> collections;
	const Fn<void(int)> collectionChanged;
	const Fn<const Data::SavedStarGift*(const Data::SavedStarGiftId&)> lookup;
	std::vector<Data::SavedStarGift> selected;
	rpl::event_stream<> changes;
	base::unique_qptr<Ui::RpWidget> bar;
	struct Drag {
		base::flat_set<Data::SavedStarGiftId> before;
		int from = 0;
		int till = 0;
		bool select = false;
	};
	std::optional<Drag> drag;
	bool active = false;
	bool busy = false;
};

struct Check {
	std::unique_ptr<Overview::Layout::Checkbox> box;
	QWidget *list = nullptr;
	Data::SavedStarGiftId id;
	bool active = false;
	bool checked = false;
};

[[nodiscard]] base::flat_map<
	not_null<Ui::RpWidget*>,
	not_null<State*>> &Registry() {
	static auto result = base::flat_map<
		not_null<Ui::RpWidget*>,
		not_null<State*>>();
	return result;
}

[[nodiscard]] base::flat_map<
	not_null<QWidget*>,
	std::unique_ptr<Check>> &Checks() {
	static auto result = base::flat_map<
		not_null<QWidget*>,
		std::unique_ptr<Check>>();
	return result;
}

State::State(
	not_null<Ui::RpWidget*> list,
	not_null<Ui::ScrollArea*> scroll,
	not_null<Window::SessionController*> window,
	not_null<PeerData*> peer,
	Fn<void()> refresh,
	Fn<std::vector<Data::GiftCollection>()> collections,
	Fn<void(int)> collectionChanged,
	Fn<const Data::SavedStarGift*(const Data::SavedStarGiftId&)> lookup)
: list(list)
, scroll(scroll)
, window(window)
, peer(peer)
, refresh(std::move(refresh))
, collections(std::move(collections))
, collectionChanged(std::move(collectionChanged))
, lookup(std::move(lookup)) {
	Registry().emplace(list, this);
}

State::~State() {
	Registry().remove(list);
}

[[nodiscard]] State *Find(not_null<Ui::RpWidget*> list) {
	const auto &registry = Registry();
	const auto i = registry.find(list);
	return (i != end(registry)) ? i->second.get() : nullptr;
}

[[nodiscard]] bool Contains(
		not_null<State*> state,
		const Data::SavedStarGiftId &id) {
	return ranges::contains(
		state->selected,
		id,
		&Data::SavedStarGift::manageId);
}

[[nodiscard]] QString GiftsCount(int count) {
	return Lower(Plural(u"%1 gift"_q, u"%1 gifts"_q, count)).arg(count);
}

enum class Action {
	Show,
	Hide,
	Pin,
	Unpin,
	Transfer,
	Sell,
	Unlist,
	Convert,
	Collection,
	Delete,
};

constexpr auto kActions = std::array{
	Action::Show,
	Action::Hide,
	Action::Pin,
	Action::Unpin,
	Action::Transfer,
	Action::Sell,
	Action::Unlist,
	Action::Convert,
	Action::Collection,
	Action::Delete,
};

using Gift = Data::SavedStarGift;

[[nodiscard]] std::vector<Data::SavedStarGiftId> Ids(
		const std::vector<Gift> &gifts) {
	return gifts
		| ranges::views::transform(&Gift::manageId)
		| ranges::to_vector;
}

[[nodiscard]] QString ActionName(Action action) {
	switch (action) {
	case Action::Show: return Lower(u"Show"_q);
	case Action::Hide: return Lower(u"Hide"_q);
	case Action::Pin: return Lower(u"Pin"_q);
	case Action::Unpin: return Lower(u"Unpin"_q);
	case Action::Transfer: return tr::lng_gift_transfer_button(tr::now);
	case Action::Sell: return tr::lng_gift_transfer_sell(tr::now);
	case Action::Unlist: return Lower(u"Remove from sale"_q);
	case Action::Convert: return Lower(u"Convert to stars"_q);
	case Action::Collection: return tr::lng_gift_collection_add_to(tr::now);
	case Action::Delete: return tr::lng_gift_menu_delete(tr::now);
	}
	Unexpected("Action in ActionName.");
}

[[nodiscard]] bool CanTransfer(const Gift &gift) {
	const auto unique = gift.info.unique.get();
	if (!unique || !unique->ownerId || (unique->starsForTransfer < 0)) {
		return false;
	}
	const auto chat = gift.manageId.chat();
	return chat ? chat->canTransferGifts() : gift.mine;
}

[[nodiscard]] bool CanSell(const Gift &gift, PeerId self) {
	const auto unique = gift.info.unique.get();
	if (!unique || gift.manageId.chat() || !gift.mine) {
		return false;
	}
	const auto host = unique->hostId ? unique->hostId : unique->ownerId;
	return (unique->ownerId == self) && (host == self);
}

[[nodiscard]] bool OnSale(const Gift &gift) {
	const auto unique = gift.info.unique.get();
	return unique && (unique->starsForResale > 0);
}

[[nodiscard]] bool CanConvert(const Gift &gift) {
	if (gift.info.unique || (gift.starsConverted <= 0) || !gift.fromId) {
		return false;
	}
	const auto chat = gift.manageId.chat();
	return chat ? chat->canTransferGifts() : gift.mine;
}

[[nodiscard]] QString Problem(
		const std::vector<Gift> &gifts,
		Fn<bool(const Gift&)> bad,
		const QString &one,
		const QString &many) {
	const auto count = int(ranges::count_if(gifts, bad));
	return !count
		? QString()
		: Lower(Plural(one, many, count)).arg(count);
}

[[nodiscard]] bool CanDelete(
		not_null<State*> state,
		const Data::SavedStarGiftId &id) {
	const auto gift = state->lookup(id);
	return gift && Settings::CanDeleteSavedStarGift(state->peer, *gift);
}

[[nodiscard]] QString DeleteReason(
		not_null<State*> state,
		const std::vector<Data::SavedStarGiftId> &ids) {
	const auto count = int(ranges::count_if(ids, [&](const auto &id) {
		return !CanDelete(state, id);
	}));
	return count
		? Lower(Plural(
			u"%1 gift can't be deleted"_q,
			u"%1 gifts can't be deleted"_q,
			count)).arg(count)
		: QString();
}

[[nodiscard]] QString Reason(not_null<State*> state, Action action) {
	const auto &gifts = state->selected;
	if (gifts.empty()) {
		return Lower(u"No gifts selected"_q);
	}
	const auto now = base::unixtime::now();
	const auto session = &state->peer->session();
	const auto self = session->userPeerId();
	const auto notUnique = [](const Gift &gift) {
		return !gift.info.unique;
	};
	const auto notCollectible = [&] {
		return Problem(
			gifts,
			notUnique,
			u"%1 gift isn't a collectible"_q,
			u"%1 gifts aren't collectibles"_q);
	};
	auto result = QString();
	switch (action) {
	case Action::Show:
		return ranges::any_of(gifts, &Gift::hidden)
			? QString()
			: Lower(u"Selected gifts are already shown"_q);
	case Action::Hide:
		return ranges::all_of(gifts, &Gift::hidden)
			? Lower(u"Selected gifts are already hidden"_q)
			: QString();
	case Action::Pin:
		result = notCollectible();
		if (result.isEmpty()) {
			result = Problem(
				gifts,
				&Gift::hidden,
				u"%1 gift is hidden"_q,
				u"%1 gifts are hidden"_q);
		}
		if (result.isEmpty() && ranges::all_of(gifts, &Gift::pinned)) {
			result = Lower(u"Selected gifts are already pinned"_q);
		}
		return result;
	case Action::Unpin:
		return ranges::any_of(gifts, &Gift::pinned)
			? QString()
			: Lower(u"No pinned gifts selected"_q);
	case Action::Transfer:
		result = notCollectible();
		if (result.isEmpty()) {
			result = Problem(
				gifts,
				[](const Gift &gift) { return !CanTransfer(gift); },
				u"%1 gift can't be transferred"_q,
				u"%1 gifts can't be transferred"_q);
		}
		if (result.isEmpty()) {
			result = Problem(
				gifts,
				[&](const Gift &gift) {
					return gift.info.unique->canTransferAt > now;
				},
				u"%1 gift can't be transferred yet"_q,
				u"%1 gifts can't be transferred yet"_q);
		}
		return result;
	case Action::Sell:
		result = notCollectible();
		if (result.isEmpty()) {
			result = Problem(
				gifts,
				[&](const Gift &gift) { return !CanSell(gift, self); },
				u"%1 gift can't be sold"_q,
				u"%1 gifts can't be sold"_q);
		}
		if (result.isEmpty()) {
			result = Problem(
				gifts,
				[&](const Gift &gift) {
					return gift.info.unique->canResellAt > now;
				},
				u"%1 gift can't be sold yet"_q,
				u"%1 gifts can't be sold yet"_q);
		}
		return result;
	case Action::Unlist:
		result = notCollectible();
		if (result.isEmpty()) {
			result = Problem(
				gifts,
				[](const Gift &gift) { return !OnSale(gift); },
				u"%1 gift isn't on sale"_q,
				u"%1 gifts aren't on sale"_q);
		}
		return result;
	case Action::Convert: {
		const auto period = session->appConfig().stargiftConvertPeriodMax();
		result = Problem(
			gifts,
			[](const Gift &gift) { return gift.info.unique != nullptr; },
			u"%1 gift is a collectible"_q,
			u"%1 gifts are collectibles"_q);
		if (result.isEmpty()) {
			result = Problem(
				gifts,
				[](const Gift &gift) { return !CanConvert(gift); },
				u"%1 gift can't be converted"_q,
				u"%1 gifts can't be converted"_q);
		}
		if (result.isEmpty()) {
			result = Problem(
				gifts,
				[&](const Gift &gift) {
					return int64(gift.date) + period <= int64(now);
				},
				u"%1 gift can't be converted anymore"_q,
				u"%1 gifts can't be converted anymore"_q);
		}
		return result;
	}
	case Action::Collection:
		return (state->collections && !state->collections().empty())
			? QString()
			: Lower(u"No collections yet"_q);
	case Action::Delete:
		return Problem(
			gifts,
			[&](const Gift &gift) { return !CanDelete(state, gift.manageId); },
			u"%1 gift can't be deleted"_q,
			u"%1 gifts can't be deleted"_q);
	}
	return result;
}

[[nodiscard]] QImage HiddenIcon() {
	static auto result = st::menuIconStealth.instance(QColor(255, 255, 255));
	return result;
}

void PaintHiddenBadge(QPainter &p, QRect inner, const QImage &icon) {
	const auto size = st::menuIconStealth.size();
	const auto padding = style::ConvertScale(4);
	const auto skip = st::giftBoxUserpicSkip;
	const auto badge = QRect(
		inner.x() + inner.width() - skip - size.width() - 2 * padding,
		inner.y() + inner.height() - skip - size.height() - 2 * padding,
		size.width() + 2 * padding,
		size.height() + 2 * padding);
	auto hq = PainterHighQualityEnabler(p);
	p.setPen(Qt::NoPen);
	p.setBrush(QColor(0, 0, 0, 160));
	const auto radius = badge.height() / 4.;
	p.drawRoundedRect(badge, radius, radius);
	p.drawImage(
		QRect(QPoint(badge.x() + padding, badge.y() + padding), size),
		icon);
}

void UpdateChecks(not_null<State*> state, const Data::SavedStarGiftId &id) {
	const auto checked = Contains(state, id);
	for (const auto &[button, check] : Checks()) {
		if (check->active
			&& check->list == state->list.get()
			&& check->id == id
			&& check->checked != checked) {
			check->checked = checked;
			check->box->setChecked(checked);
			button->update();
		}
	}
}

[[nodiscard]] bool SetSelected(
		not_null<State*> state,
		const Gift &gift,
		bool selected) {
	auto &gifts = state->selected;
	const auto i = ranges::find(gifts, gift.manageId, &Gift::manageId);
	if ((i != end(gifts)) == selected) {
		return false;
	} else if (selected) {
		gifts.push_back(gift);
	} else {
		gifts.erase(i);
	}
	UpdateChecks(state, gift.manageId);
	return true;
}

void SetActive(not_null<State*> state, bool active);

void Finish(not_null<State*> state) {
	state->busy = false;
	SetActive(state, false);
}

void FinishFor(base::weak_qptr<Ui::RpWidget> weak) {
	if (const auto strong = weak.get()) {
		if (const auto current = Find(strong)) {
			Finish(current);
		}
	}
}

void ShowError(
		std::shared_ptr<ChatHelpers::Show> show,
		const MTP::Error &error) {
	if (!Ui::ShowGiftErrorToast(show, error)) {
		ShowTeleToast(show, error.type());
	}
}

void KeepSelected(
		not_null<State*> state,
		const std::vector<Data::SavedStarGiftId> &keep) {
	auto removed = std::vector<Data::SavedStarGiftId>();
	for (const auto &gift : state->selected) {
		if (!ranges::contains(keep, gift.manageId)) {
			removed.push_back(gift.manageId);
		}
	}
	state->busy = false;
	state->selected.erase(
		ranges::remove_if(state->selected, [&](const Gift &gift) {
			return ranges::contains(removed, gift.manageId);
		}),
		end(state->selected));
	for (const auto &id : removed) {
		UpdateChecks(state, id);
	}
	state->changes.fire({});
}

void RunBatch(
		not_null<State*> state,
		QString title,
		std::vector<Data::SavedStarGiftId> ids,
		Fn<void(int, Fn<void(bool, QString)>)> step,
		QString success) {
	state->busy = true;
	state->drag.reset();
	const auto total = int(ids.size());
	const auto show = state->window->uiShow();
	const auto weak = base::make_weak(state->list);
	const auto window = base::make_weak(state->window.get());
	const auto session = base::make_weak(&state->window->session());
	const auto progress = std::make_shared<rpl::variable<QString>>(
		Lower(u"%1 of %2"_q).arg(1).arg(total));
	const auto cancelled = std::make_shared<bool>(false);
	auto progressBox = base::weak_qptr<Ui::GenericBox>();
	if (!title.isEmpty()) {
		auto box = Box([=](not_null<Ui::GenericBox*> box) {
			box->setTitle(rpl::single(title));
			box->setCloseByOutsideClick(false);
			box->addRow(object_ptr<Ui::FlatLabel>(
				box,
				progress->value(),
				st::boxLabel));
			box->addButton(tr::lng_cancel(), [=] {
				*cancelled = true;
				box->closeBox();
			});
		});
		progressBox = base::make_weak(box.data());
		state->window->show(std::move(box));
	}
	RunGiftBatch({
		.session = &state->window->session(),
		.total = total,
		.skipFailed = true,
		.alive = [=] {
			return !*cancelled
				&& weak.get()
				&& window
				&& (title.isEmpty() || progressBox.get());
		},
		.step = std::move(step),
		.progress = [=](GiftBatchProgress now) {
			const auto text = Lower(u"%1 of %2"_q)
				.arg(now.index + 1)
				.arg(total);
			*progress = now.wait
				? Lower(u"%1, waiting %2 for Telegram's limit"_q)
					.arg(text)
					.arg(GiftBatchWait(now.wait))
				: text;
		},
		.finished = [=](GiftBatchResult result) {
			if (const auto strong = progressBox.get()) {
				strong->closeBox();
			}
			if (session && window) {
				ShowTeleToast(show, GiftBatchText(result, total, success));
			}
			auto keep = std::vector<Data::SavedStarGiftId>();
			for (const auto index : result.skipped) {
				keep.push_back(ids[index]);
			}
			if (result.cancelled) {
				const auto processed = result.done
					+ int(result.skipped.size());
				for (auto i = processed; i < total; ++i) {
					keep.push_back(ids[i]);
				}
			}
			const auto strong = weak.get();
			const auto current = (strong && session && window)
				? Find(strong)
				: nullptr;
			if (!current) {
				return;
			} else if (keep.empty()) {
				Finish(current);
			} else {
				KeepSelected(current, keep);
			}
		},
	});
}

void ToggleSaved(not_null<State*> state, bool save) {
	auto list = std::vector<Data::SavedStarGiftId>();
	for (const auto &gift : state->selected) {
		if (gift.hidden == save) {
			list.push_back(gift.manageId);
		}
	}
	if (list.empty()) {
		return;
	}
	const auto session = &state->window->session();
	const auto total = int(list.size());
	RunBatch(state, QString(), list, [=](
			int index,
			Fn<void(bool, QString)> done) {
		using Flag = MTPpayments_SaveStarGift::Flag;
		const auto id = list[index];
		session->api().request(MTPpayments_SaveStarGift(
			MTP_flags(save ? Flag(0) : Flag::f_unsave),
			Api::InputSavedStarGiftId(id)
		)).done([=] {
			using Action = Data::GiftUpdate::Action;
			session->data().notifyGiftUpdate({
				.id = id,
				.action = (save ? Action::Save : Action::Unsave),
			});
			done(true, QString());
		}).fail([=](const MTP::Error &error) {
			done(false, error.type());
		}).send();
	}, save
		? Lower(Plural(u"%1 gift shown"_q, u"%1 gifts shown"_q, total))
			.arg(total)
		: Lower(Plural(u"%1 gift hidden"_q, u"%1 gifts hidden"_q, total))
			.arg(total));
}

void TogglePinned(not_null<State*> state, bool pin) {
	auto list = std::vector<Data::SavedStarGiftId>();
	for (const auto &gift : state->selected) {
		if (gift.pinned != pin) {
			list.push_back(gift.manageId);
		}
	}
	if (list.empty()) {
		return;
	}
	state->busy = true;
	const auto show = state->window->uiShow();
	const auto session = &state->window->session();
	const auto peer = state->peer;
	const auto weak = base::make_weak(state->list);
	auto &recent = session->recentSharedGifts();
	recent.request(peer, [=](std::vector<Data::SavedStarGift> pinned) {
		auto ids = std::vector<Data::SavedStarGiftId>();
		for (const auto &gift : pinned) {
			if (gift.pinned
				&& (pin || !ranges::contains(list, gift.manageId))) {
				ids.push_back(gift.manageId);
			}
		}
		if (pin) {
			for (const auto &id : list) {
				if (!ranges::contains(ids, id)) {
					ids.push_back(id);
				}
			}
			const auto limit = session->appConfig().pinnedGiftsLimit();
			if (int(ids.size()) > limit) {
				ShowTeleToast(
					show,
					Lower(Plural(
						u"You can pin up to %1 gift."_q,
						u"You can pin up to %1 gifts."_q,
						limit)).arg(limit));
				FinishFor(weak);
				return;
			}
		}
		auto inputs = QVector<MTPInputSavedStarGift>();
		inputs.reserve(ids.size());
		for (const auto &id : ids) {
			inputs.push_back(Api::InputSavedStarGiftId(id));
		}
		session->api().request(MTPpayments_ToggleStarGiftsPinnedToTop(
			peer->input(),
			MTP_vector<MTPInputSavedStarGift>(std::move(inputs))
		)).done([=] {
			session->recentSharedGifts().clearLastRequestTime(peer);
			using Action = Data::GiftUpdate::Action;
			for (const auto &id : list) {
				session->data().notifyGiftUpdate({
					.id = id,
					.action = (pin ? Action::Pin : Action::Unpin),
				});
			}
			const auto count = int(list.size());
			ShowTeleToast(show, pin
				? Lower(Plural(
					u"%1 gift pinned"_q,
					u"%1 gifts pinned"_q,
					count)).arg(count)
				: Lower(Plural(
					u"%1 gift unpinned"_q,
					u"%1 gifts unpinned"_q,
					count)).arg(count));
			FinishFor(weak);
		}).fail([=](const MTP::Error &error) {
			ShowError(show, error);
			FinishFor(weak);
		}).send();
	}, true);
}

class RecipientController final : public ContactsBoxController {
public:
	RecipientController(
		not_null<Main::Session*> session,
		QString title,
		Fn<void(not_null<PeerData*>)> choose);

private:
	void prepareViewHook() override;
	std::unique_ptr<PeerListRow> createRow(
		not_null<UserData*> user) override;
	void rowClicked(not_null<PeerListRow*> row) override;

	const QString _title;
	const Fn<void(not_null<PeerData*>)> _choose;

};

RecipientController::RecipientController(
	not_null<Main::Session*> session,
	QString title,
	Fn<void(not_null<PeerData*>)> choose)
: ContactsBoxController(session)
, _title(std::move(title))
, _choose(std::move(choose)) {
}

void RecipientController::prepareViewHook() {
	delegate()->peerListSetTitle(rpl::single(_title));
}

std::unique_ptr<PeerListRow> RecipientController::createRow(
		not_null<UserData*> user) {
	if (user->isSelf()
		|| user->isBot()
		|| user->isServiceUser()
		|| user->isInaccessible()) {
		return nullptr;
	}
	return ContactsBoxController::createRow(user);
}

void RecipientController::rowClicked(not_null<PeerListRow*> row) {
	_choose(row->peer());
}

void StartFor(
		base::weak_qptr<Ui::RpWidget> weak,
		LocalPasswordAction action,
		Fn<void(not_null<State*>)> start) {
	const auto strong = weak.get();
	const auto state = strong ? Find(strong) : nullptr;
	if (!state || state->busy) {
		return;
	}
	RequireLocalPassword(state->window->uiShow(), action, [=] {
		if (const auto strong = weak.get()) {
			if (const auto current = Find(strong)) {
				if (!current->busy) {
					start(current);
				}
			}
		}
	});
}

void RunTransfer(
		not_null<State*> state,
		std::vector<Gift> gifts,
		not_null<PeerData*> to) {
	const auto window = state->window;
	const auto total = int(gifts.size());
	RunBatch(state, Lower(u"Transferring gifts"_q), Ids(gifts), [=](
			int index,
			Fn<void(bool, QString)> done) {
		const auto &gift = gifts[index];
		TransferUniqueGift(
			window,
			to,
			gift.info.unique,
			gift.manageId,
			[=](bool ok) { done(ok, QString()); });
	}, Lower(Plural(
		u"%1 gift transferred to %2."_q,
		u"%1 gifts transferred to %2."_q,
		total)).arg(total).arg(to->shortName()));
}

void Transfer(not_null<State*> state) {
	const auto gifts = state->selected;
	const auto window = state->window;
	const auto weak = base::make_weak(state->list);
	const auto chooser = std::make_shared<base::weak_qptr<PeerListBox>>();
	const auto choose = [=](not_null<PeerData*> to) {
		if (const auto strong = chooser->get()) {
			strong->closeBox();
		}
		auto stars = int64();
		for (const auto &gift : gifts) {
			stars += std::max(gift.info.unique->starsForTransfer, 0);
		}
		const auto count = int(gifts.size());
		const auto text = (stars > 0)
			? Lower(Plural(
				u"Transfer %1 to %2 for %3 star?"_q,
				u"Transfer %1 to %2 for %3 stars?"_q,
				stars))
				.arg(GiftsCount(count))
				.arg(to->shortName())
				.arg(Lang::FormatCountDecimal(stars))
			: Lower(Plural(
				u"Transfer %1 gift to %2?"_q,
				u"Transfer %1 gifts to %2?"_q,
				count))
				.arg(count)
				.arg(to->shortName());
		window->show(Ui::MakeConfirmBox({
			.text = text,
			.confirmed = [=](Fn<void()> close) {
				close();
				StartFor(weak, LocalPasswordAction::TransferGifts, [=](
						not_null<State*> state) {
					RunTransfer(state, gifts, to);
				});
			},
			.confirmText = tr::lng_gift_transfer_button(),
		}));
	};
	const auto count = int(gifts.size());
	auto controller = std::make_unique<RecipientController>(
		&window->session(),
		Lower(Plural(
			u"Transfer %1 gift"_q,
			u"Transfer %1 gifts"_q,
			count)).arg(count),
		choose);
	auto box = Box<PeerListBox>(
		std::move(controller),
		[=](not_null<PeerListBox*> box) {
			box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		});
	*chooser = base::make_weak(box.data());
	window->show(std::move(box));
}

void RunSellPrice(
		not_null<State*> state,
		std::vector<Gift> gifts,
		CreditsAmount price) {
	const auto show = state->window->uiShow();
	const auto total = int(gifts.size());
	RunBatch(state, price
		? Lower(u"Putting gifts on sale"_q)
		: Lower(u"Removing gifts from sale"_q), Ids(gifts), [=](
			int index,
			Fn<void(bool, QString)> done) {
		const auto &gift = gifts[index];
		Ui::UpdateGiftSellPrice(
			show,
			gift.info.unique,
			gift.manageId,
			price,
			[=](bool ok) { done(ok, QString()); });
	}, price
		? Lower(Plural(
			u"%1 gift put on sale"_q,
			u"%1 gifts put on sale"_q,
			total)).arg(total)
		: Lower(Plural(
			u"%1 gift removed from sale"_q,
			u"%1 gifts removed from sale"_q,
			total)).arg(total));
}

void SellBox(
		not_null<Ui::GenericBox*> box,
		not_null<Main::Session*> session,
		int count,
		Fn<void(CreditsAmount)> submitted) {
	const auto &appConfig = session->appConfig();
	const auto starsMin = appConfig.giftResaleStarsMin();
	const auto nanoTonMin = appConfig.giftResaleNanoTonMin();
	const auto starsThousandths = appConfig.giftResaleStarsThousandths();
	const auto nanoTonThousandths = appConfig.giftResaleNanoTonThousandths();

	struct SellState {
		rpl::variable<bool> onlyTon;
		Fn<std::optional<CreditsAmount>()> computePrice;
		rpl::event_stream<> errors;
	};
	const auto state = box->lifetime().make_state<SellState>();

	box->setTitle(rpl::conditional(
		state->onlyTon.value(),
		tr::lng_gift_sell_title_ton(),
		tr::lng_gift_sell_title()));
	box->setWidth(st::boxWideWidth);

	const auto container = box->verticalLayout();
	auto priceInput = HistoryView::AddStarsTonPriceInput(container, {
		.session = session,
		.showTon = state->onlyTon.value(),
		.price = CreditsAmount(starsMin),
		.starsMin = starsMin,
		.starsMax = appConfig.giftResaleStarsMax(),
		.nanoTonMin = nanoTonMin,
		.nanoTonMax = appConfig.giftResaleNanoTonMax(),
		.allowEmpty = true,
	});
	state->computePrice = std::move(priceInput.computeResult);
	box->setFocusCallback(std::move(priceInput.focusCallback));

	auto goods = rpl::merge(
		rpl::single(rpl::empty) | rpl::map_to(true),
		std::move(priceInput.updates) | rpl::map_to(true),
		state->errors.events() | rpl::map_to(false)
	) | rpl::start_spawning(box->lifetime());
	auto text = rpl::duplicate(goods) | rpl::map([=](bool good) {
		const auto value = state->computePrice();
		const auto amount = value ? value->value() : 0.;
		const auto tonMin = nanoTonMin / float64(Ui::kNanosInOne);
		const auto enough = value
			&& (amount >= (value->ton() ? tonMin : starsMin));
		const auto receive = !value
			? 0
			: value->ton()
			? ((amount * nanoTonThousandths) / 1000.)
			: ((int64(amount) * starsThousandths) / 1000);
		const auto thousandths = state->onlyTon.current()
			? nanoTonThousandths
			: starsThousandths;
		return (!good || !value)
			? (state->onlyTon.current()
				? tr::lng_gift_sell_min_price_ton(
					tr::now,
					lt_count,
					nanoTonMin / float64(Ui::kNanosInOne),
					tr::rich)
				: tr::lng_gift_sell_min_price(
					tr::now,
					lt_count,
					starsMin,
					tr::rich))
			: enough
			? (value->ton()
				? tr::lng_gift_sell_amount_ton(
					tr::now,
					lt_count,
					receive,
					tr::rich)
				: tr::lng_gift_sell_amount(
					tr::now,
					lt_count,
					receive,
					tr::rich))
			: tr::lng_gift_sell_about(
				tr::now,
				lt_percent,
				TextWithEntities{ u"%1%"_q.arg(thousandths / 10.) },
				tr::rich);
	});
	const auto details = box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		std::move(text) | rpl::after_next([=] {
			box->verticalLayout()->resizeToWidth(box->width());
		}),
		st::boxLabel));
	Ui::AddSkip(container);
	box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		Lower(Plural(
			u"The price is set for each of %1 gift."_q,
			u"The price is set for each of %1 gifts."_q,
			count)).arg(count),
		st::boxDividerLabel));

	Ui::AddSkip(container);
	Ui::AddSkip(container);
	box->addRow(object_ptr<Ui::PlainShadow>(box));
	Ui::AddSkip(container);
	Ui::AddSkip(container);

	const auto onlyTon = box->addRow(
		object_ptr<Ui::Checkbox>(
			box,
			tr::lng_gift_sell_only_ton(tr::now),
			false,
			st::defaultCheckbox));
	state->onlyTon = onlyTon->checkedValue();

	Ui::AddSkip(container);
	box->addRow(
		object_ptr<Ui::FlatLabel>(
			container,
			tr::lng_gift_sell_only_ton_about(tr::rich),
			st::boxDividerLabel));
	Ui::AddSkip(container);

	rpl::duplicate(goods) | rpl::on_next([=](bool good) {
		details->setTextColorOverride(
			good ? st::windowSubTextFg->c : st::boxTextFgError->c);
	}, details->lifetime());

	const auto submit = [=] {
		const auto value = state->computePrice();
		if (!value || !*value) {
			state->errors.fire({});
			return;
		}
		box->closeBox();
		submitted(*value);
	};
	std::move(
		priceInput.submits
	) | rpl::on_next(submit, details->lifetime());
	box->addButton(tr::lng_gift_sell_put(), submit);
	box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
}

void Sell(not_null<State*> state) {
	const auto gifts = state->selected;
	const auto weak = base::make_weak(state->list);
	state->window->show(Box(
		SellBox,
		&state->window->session(),
		int(gifts.size()),
		[=](CreditsAmount price) {
			StartFor(weak, LocalPasswordAction::SellGifts, [=](
					not_null<State*> state) {
				RunSellPrice(state, gifts, price);
			});
		}));
}

void Unlist(not_null<State*> state) {
	const auto gifts = state->selected;
	const auto weak = base::make_weak(state->list);
	const auto count = int(gifts.size());
	state->window->show(Ui::MakeConfirmBox({
		.text = Lower(Plural(
			u"Remove %1 gift from sale?"_q,
			u"Remove %1 gifts from sale?"_q,
			count)).arg(count),
		.confirmed = [=](Fn<void()> close) {
			close();
			const auto strong = weak.get();
			const auto current = strong ? Find(strong) : nullptr;
			if (current && !current->busy) {
				RunSellPrice(current, gifts, CreditsAmount());
			}
		},
		.confirmText = tr::lng_gift_transfer_unlist(),
	}));
}

void Convert(not_null<State*> state) {
	const auto gifts = state->selected;
	const auto weak = base::make_weak(state->list);
	const auto show = state->window->uiShow();
	auto stars = int64();
	for (const auto &gift : gifts) {
		stars += gift.starsConverted;
	}
	const auto total = int(gifts.size());
	state->window->show(Ui::MakeConfirmBox({
		.text = Lower(Plural(
			u"Convert %1 to %2 star? This can't be undone."_q,
			u"Convert %1 to %2 stars? This can't be undone."_q,
			stars))
			.arg(GiftsCount(total))
			.arg(Lang::FormatCountDecimal(stars)),
		.confirmed = [=](Fn<void()> close) {
			close();
			StartFor(weak, LocalPasswordAction::ConvertGifts, [=](
					not_null<State*> state) {
				RunBatch(state, Lower(u"Converting gifts"_q), Ids(gifts), [=](
						int index,
						Fn<void(bool, QString)> done) {
					const auto &gift = gifts[index];
					Settings::ConvertSavedStarGift(
						show,
						gift.manageId,
						int(gift.starsConverted),
						[=](bool ok) { done(ok, QString()); });
				}, Lower(Plural(
					u"%1 converted to %2 star"_q,
					u"%1 converted to %2 stars"_q,
					stars))
					.arg(GiftsCount(total))
					.arg(Lang::FormatCountDecimal(stars)));
			});
		},
		.confirmText = tr::lng_gift_convert_sure(),
		.title = Lower(u"Convert to stars"_q),
	}));
}

void ConfirmDelete(
		not_null<State*> state,
		std::vector<Data::SavedStarGiftId> ids,
		bool final) {
	if (const auto reason = DeleteReason(state, ids); !reason.isEmpty()) {
		ShowTeleToast(state->window->uiShow(), reason);
		return;
	}
	const auto weak = base::make_weak(state->list);
	const auto window = base::make_weak(state->window.get());
	const auto session = base::make_weak(&state->window->session());
	const auto approved = std::make_shared<bool>(false);
	const auto total = int(ids.size());
	state->window->show(Ui::MakeConfirmBox({
		.text = final
			? Lower(Plural(
				u"Confirm permanent deletion of %1 gift. This can't be undone and pays no Stars."_q,
				u"Confirm permanent deletion of %1 gifts. This can't be undone and pays no Stars."_q,
				total)).arg(total)
			: Lower(Plural(
				u"Delete %1 gift permanently? You won't receive any Stars."_q,
				u"Delete %1 gifts permanently? You won't receive any Stars."_q,
				total)).arg(total),
		.confirmed = [=](Fn<void()> close) {
			if (*approved) {
				return;
			}
			*approved = true;
			close();
			const auto strong = weak.get();
			const auto current = (strong && window && session)
				? Find(strong)
				: nullptr;
			if (!current || !current->active || current->busy || !GiftSelect()) {
				return;
			}
			if (!final) {
				ConfirmDelete(current, ids, true);
				return;
			}
			const auto reason = DeleteReason(current, ids);
			const auto show = current->window->uiShow();
			if (!reason.isEmpty()) {
				ShowTeleToast(show, reason);
				return;
			}
			RunBatch(current, Lower(u"Deleting gifts"_q), ids, [=](
					int index,
					Fn<void(bool, QString)> done) {
				const auto strong = weak.get();
				const auto current = (strong && window && session)
					? Find(strong)
					: nullptr;
				if (!current || !CanDelete(current, ids[index])) {
					done(false, Lower(u"This gift can no longer be deleted."_q));
					return;
				}
				Settings::DeleteSavedStarGift(
					show,
					ids[index],
					std::move(done),
					true);
			}, Lower(Plural(
				u"%1 gift deleted"_q,
				u"%1 gifts deleted"_q,
				total)).arg(total));
		},
		.confirmText = tr::lng_box_delete(),
		.confirmStyle = &st::attentionBoxButton,
		.title = tr::lng_gift_menu_delete(),
	}));
}

void AddToCollection(
		not_null<State*> state,
		int collectionId,
		QString title) {
	auto ids = std::vector<Data::SavedStarGiftId>();
	for (const auto &gift : state->selected) {
		if (!ranges::contains(gift.collectionIds, collectionId)) {
			ids.push_back(gift.manageId);
		}
	}
	if (ids.empty()) {
		return;
	}
	state->busy = true;
	const auto show = state->window->uiShow();
	const auto session = &state->window->session();
	const auto peer = state->peer;
	const auto weak = base::make_weak(state->list);
	const auto changed = state->collectionChanged;
	auto inputs = QVector<MTPInputSavedStarGift>();
	inputs.reserve(ids.size());
	for (const auto &id : ids) {
		inputs.push_back(Api::InputSavedStarGiftId(id));
	}
	using Flag = MTPpayments_UpdateStarGiftCollection::Flag;
	session->api().request(MTPpayments_UpdateStarGiftCollection(
		MTP_flags(Flag::f_add_stargift),
		peer->input(),
		MTP_int(collectionId),
		MTPstring(),
		MTPVector<MTPInputSavedStarGift>(),
		MTP_vector<MTPInputSavedStarGift>(std::move(inputs)),
		MTPVector<MTPInputSavedStarGift>()
	)).done([=] {
		session->data().notifyGiftsUpdate({
			.peer = peer,
			.collectionId = collectionId,
			.added = ids,
		});
		const auto count = int(ids.size());
		ShowTeleToast(show, Lower(Plural(
			u"%1 gift added to %2"_q,
			u"%1 gifts added to %2"_q,
			count)).arg(count).arg(title));
		FinishFor(weak);
		if (weak.get() && changed) {
			changed(collectionId);
		}
	}).fail([=](const MTP::Error &error) {
		ShowError(show, error);
		FinishFor(weak);
	}).send();
}

class ActionButton final
	: public Ui::RippleButton
	, public Ui::AbstractTooltipShower {
public:
	ActionButton(QWidget *parent, QString text);

	void setReason(QString reason);
	[[nodiscard]] const QString &reason() const;
	[[nodiscard]] int naturalWidth() const;

	QString tooltipText() const override;
	QPoint tooltipPos() const override;
	bool tooltipWindowActive() const override;

protected:
	void paintEvent(QPaintEvent *e) override;
	void onStateChanged(State was, StateChangeSource source) override;
	QImage prepareRippleMask() const override;
	QPoint prepareRippleStartPosition() const override;

private:
	const QString _text;
	QString _reason;

};

ActionButton::ActionButton(QWidget *parent, QString text)
: RippleButton(parent, st::defaultLightButton.ripple)
, _text(std::move(text)) {
	resize(naturalWidth(), st::defaultLightButton.height);
}

void ActionButton::setReason(QString reason) {
	if (_reason == reason) {
		return;
	}
	_reason = std::move(reason);
	setPointerCursor(_reason.isEmpty());
	if (!_reason.isEmpty()) {
		finishAnimating();
	}
	update();
}

const QString &ActionButton::reason() const {
	return _reason;
}

int ActionButton::naturalWidth() const {
	return st::semiboldFont->width(_text) + 2 * st::boxPadding.left();
}

QString ActionButton::tooltipText() const {
	return _reason;
}

QPoint ActionButton::tooltipPos() const {
	return QCursor::pos();
}

bool ActionButton::tooltipWindowActive() const {
	return Ui::AppInFocus() && Ui::InFocusChain(window());
}

void ActionButton::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto enabled = _reason.isEmpty();
	if (enabled) {
		if (isOver() || isDown()) {
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(Qt::NoPen);
			p.setBrush(st::lightButtonBgOver);
			p.drawRoundedRect(rect(), st::buttonRadius, st::buttonRadius);
		}
		paintRipple(p, 0, 0);
	}
	p.setFont(st::semiboldFont);
	p.setPen(enabled ? st::lightButtonFg : st::windowSubTextFg);
	p.drawText(
		rect(),
		st::semiboldFont->elided(_text, width()),
		style::al_center);
}

void ActionButton::onStateChanged(State was, StateChangeSource source) {
	RippleButton::onStateChanged(was, source);
	const auto wasOver = static_cast<bool>(was & StateFlag::Over);
	if (wasOver == isOver()) {
		return;
	} else if (isOver() && !_reason.isEmpty()) {
		Ui::Tooltip::Show(300, this);
	} else if (!isOver()) {
		Ui::Tooltip::Hide();
	}
}

QImage ActionButton::prepareRippleMask() const {
	return Ui::RippleAnimation::RoundRectMask(size(), st::buttonRadius);
}

QPoint ActionButton::prepareRippleStartPosition() const {
	return _reason.isEmpty()
		? mapFromGlobal(QCursor::pos())
		: DisabledRippleStartPosition();
}

class Bar final : public Ui::RpWidget {
public:
	explicit Bar(not_null<State*> state);

	[[nodiscard]] static int FullHeight();

private:
	struct Entry {
		Action action = Action::Show;
		not_null<ActionButton*> button;
	};

	void paintEvent(QPaintEvent *e) override;

	void refresh();
	void updateControlsGeometry();
	void toggleEscape(bool enabled);
	void run(Action action, QPoint global);
	void showOverflow();
	void showCollections(QPoint global);

	const not_null<State*> _state;
	object_ptr<Ui::IconButton> _cancel;
	std::vector<Entry> _entries;
	object_ptr<ActionButton> _more;
	std::vector<Action> _overflow;
	base::unique_qptr<Ui::PopupMenu> _menu;
	rpl::lifetime _escape;
	QString _text;

};

Bar::Bar(not_null<State*> state)
: RpWidget(state->scroll->parentWidget())
, _state(state)
, _cancel(this, st::dialogsMenuToggle)
, _more(this, QString::fromUtf8("\xe2\x8b\xaf")) {
	_cancel->setIconOverride(
		&st::boxTitleCloseIcon,
		&st::boxTitleCloseIconOver);
	_cancel->setAccessibleName(tr::lng_cancel(tr::now));
	_cancel->setClickedCallback([=] { SetActive(_state, false); });
	for (const auto action : kActions) {
		const auto button = Ui::CreateChild<ActionButton>(
			this,
			ActionName(action));
		button->setClickedCallback([=] {
			run(action, button->mapToGlobal(QPoint()));
		});
		_entries.push_back({ action, button });
	}
	_more->setClickedCallback([=] { showOverflow(); });

	_state->scroll->geometryValue() | rpl::on_next([=](QRect geometry) {
		const auto height = FullHeight();
		setGeometry(
			geometry.x(),
			geometry.y() + geometry.height() - height,
			geometry.width(),
			height);
	}, lifetime());
	sizeValue() | rpl::on_next([=] {
		updateControlsGeometry();
	}, lifetime());
	_state->changes.events() | rpl::on_next([=] {
		refresh();
	}, lifetime());
	refresh();
	toggleEscape(true);
	show();
	raise();
}

int Bar::FullHeight() {
	const auto skip = st::dialogsFilterPadding;
	return skip.y()
		+ st::dialogsMenuToggle.height
		+ st::defaultLightButton.height
		+ 2 * skip.y();
}

void Bar::run(Action action, QPoint global) {
	if (_state->busy || !Reason(_state, action).isEmpty()) {
		return;
	}
	switch (action) {
	case Action::Show: ToggleSaved(_state, true); break;
	case Action::Hide: ToggleSaved(_state, false); break;
	case Action::Pin: TogglePinned(_state, true); break;
	case Action::Unpin: TogglePinned(_state, false); break;
	case Action::Transfer: Transfer(_state); break;
	case Action::Sell: Sell(_state); break;
	case Action::Unlist: Unlist(_state); break;
	case Action::Convert: Convert(_state); break;
	case Action::Collection: showCollections(global); break;
	case Action::Delete: ConfirmDelete(_state, Ids(_state->selected), false); break;
	}
}

void Bar::showOverflow() {
	if (_overflow.empty()) {
		return;
	}
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::defaultPopupMenu);
	for (const auto action : _overflow) {
		const auto reason = Reason(_state, action);
		const auto text = reason.isEmpty()
			? ActionName(action)
			: (ActionName(action) + u" ("_q + reason + ')');
		const auto item = _menu->addAction(text, [=] {
			crl::on_main(this, [=] {
				run(action, QCursor::pos());
			});
		});
		if (!reason.isEmpty()) {
			item->setEnabled(false);
		}
	}
	_menu->popup(_more->mapToGlobal(QPoint()));
}

void Bar::showCollections(QPoint global) {
	if (!_state->collections) {
		return;
	}
	const auto collections = _state->collections();
	if (collections.empty()) {
		return;
	}
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::defaultPopupMenu);
	for (const auto &collection : collections) {
		const auto id = collection.id;
		const auto title = collection.title;
		const auto inside = ranges::all_of(
			_state->selected,
			[&](const Gift &gift) {
				return ranges::contains(gift.collectionIds, id);
			});
		const auto item = _menu->addAction(
			inside
				? Lower(u"%1 (already there)"_q).arg(title)
				: title,
			[=] {
				if (!_state->busy) {
					AddToCollection(_state, id, title);
				}
			});
		if (inside) {
			item->setEnabled(false);
		}
	}
	_menu->popup(global);
}

void Bar::refresh() {
	const auto count = int(_state->selected.size());
	_text = Lower(Plural(u"%1 selected"_q, u"%1 selected"_q, count))
		.arg(count);
	for (const auto &entry : _entries) {
		entry.button->setReason(Reason(_state, entry.action));
	}
	updateControlsGeometry();
	raise();
}

void Bar::updateControlsGeometry() {
	const auto skip = st::dialogsFilterPadding;
	_cancel->moveToRight(skip.x(), skip.y());
	const auto top = skip.y() + _cancel->height() + skip.y();
	const auto available = width() - 2 * skip.x();
	const auto gap = skip.x();
	const auto height = st::defaultLightButton.height;
	auto total = -gap;
	for (const auto &entry : _entries) {
		total += entry.button->naturalWidth() + gap;
	}
	_overflow.clear();
	if (total <= available) {
		const auto count = int(_entries.size());
		const auto extra = (available - total) / count;
		auto left = skip.x();
		for (const auto &entry : _entries) {
			const auto width = entry.button->naturalWidth() + extra;
			entry.button->setGeometry(left, top, width, height);
			entry.button->show();
			left += width + gap;
		}
		_more->hide();
	} else {
		const auto more = _more->naturalWidth();
		const auto limit = available - more - gap;
		auto left = 0;
		for (const auto &entry : _entries) {
			const auto width = entry.button->naturalWidth();
			if (_overflow.empty() && (left + width <= limit)) {
				entry.button->setGeometry(
					skip.x() + left,
					top,
					width,
					height);
				entry.button->show();
				left += width + gap;
			} else {
				entry.button->hide();
				_overflow.push_back(entry.action);
			}
		}
		_more->setGeometry(
			skip.x() + available - more,
			top,
			more,
			height);
		_more->show();
	}
	update();
}

void Bar::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	p.fillRect(e->rect(), st::windowBg);
	p.fillRect(0, 0, width(), st::lineWidth, st::shadowFg);
	const auto &font = st::semiboldFont;
	p.setFont(font);
	p.setPen(st::windowBoldFg);
	const auto skip = st::dialogsFilterPadding;
	Ui::DrawTextLeft(
		p,
		skip.x() * 2,
		skip.y() + (_cancel->height() - font->height) / 2,
		width(),
		_text);
}

void Bar::toggleEscape(bool enabled) {
	if (!enabled) {
		_escape.destroy();
		return;
	} else if (_escape) {
		return;
	}
	base::install_event_filter(qApp, [=](not_null<QEvent*> e) {
		if (e->type() != QEvent::KeyPress) {
			return base::EventFilterResult::Continue;
		}
		const auto key = static_cast<QKeyEvent*>(e.get());
		const auto content = parentWidget();
		const auto focus = QApplication::focusWidget();
		if (key->key() != Qt::Key_Escape
			|| (key->modifiers() != Qt::NoModifier)
			|| isHidden()
			|| (QApplication::activeWindow() != window())
			|| QApplication::activePopupWidget()
			|| !focus
			|| !(focus == content
				|| content->isAncestorOf(focus)
				|| focus->isAncestorOf(content))) {
			return base::EventFilterResult::Continue;
		}
		SetActive(_state, false);
		return base::EventFilterResult::Cancel;
	}, _escape);
}

void SetActive(not_null<State*> state, bool active) {
	if (state->active == active) {
		return;
	}
	state->active = active;
	state->selected.clear();
	state->drag.reset();
	if (active) {
		state->bar = base::make_unique_q<Bar>(state);
	} else if (const auto bar = state->bar.release()) {
		bar->hide();
		bar->deleteLater();
	}
	state->refresh();
}

} // namespace

bool PaintGiftButton(
		QPainter &p,
		not_null<QWidget*> button,
		QRect inner,
		const Info::PeerGifts::GiftDescriptor &descriptor,
		Fn<void(QPainter&)> paint) {
	const auto stars = std::get_if<Info::PeerGifts::GiftTypeStars>(
		&descriptor);
	const auto hidden = stars && stars->hidden && GiftHiddenDim();
	const auto &checks = Checks();
	const auto i = checks.find(button);
	const auto check = (i != end(checks) && i->second->active)
		? i->second.get()
		: nullptr;
	if (!hidden && !check) {
		return false;
	}
	if (hidden) {
		const auto ratio = style::DevicePixelRatio();
		static auto cache = QImage();
		const auto size = button->size() * ratio;
		if (cache.width() < size.width() || cache.height() < size.height()) {
			cache = QImage(
				std::max(size.width(), cache.width()),
				std::max(size.height(), cache.height()),
				QImage::Format_ARGB32_Premultiplied);
		}
		cache.setDevicePixelRatio(ratio);
		cache.fill(Qt::transparent);
		auto q = QPainter(&cache);
		paint(q);
		q.end();
		p.setOpacity(kHiddenOpacity);
		p.drawImage(
			button->rect(),
			cache,
			QRect(QPoint(), size));
		p.setOpacity(1.);
		PaintHiddenBadge(p, inner, HiddenIcon());
	} else {
		paint(p);
	}
	if (check) {
		const auto skip = st::giftBoxUserpicSkip;
		check->box->paint(
			p,
			inner.topLeft() + QPoint(skip, skip),
			button->width(),
			check->checked,
			true);
	}
	return true;
}

float64 HiddenGiftOpacity() {
	return kHiddenOpacity;
}

void PaintHiddenGiftBadge(QPainter &p, QRect inner, int scale) {
	PaintHiddenBadge(
		p,
		inner,
		st::menuIconStealth.instance(QColor(255, 255, 255), scale, true));
}

void SetupGiftSelection(
		not_null<Ui::RpWidget*> list,
		Ui::ScrollArea *scroll,
		not_null<Window::SessionController*> window,
		not_null<PeerData*> peer,
		Fn<void()> refresh,
		Fn<std::vector<Data::GiftCollection>()> collections,
		Fn<void(int)> collectionChanged,
		Fn<const Data::SavedStarGift*(const Data::SavedStarGiftId&)> lookup) {
	if (!scroll || !GiftSelect() || !peer->canManageGifts()) {
		return;
	}
	const auto state = list->lifetime().make_state<State>(
		list,
		scroll,
		window,
		peer,
		std::move(refresh),
		std::move(collections),
		std::move(collectionChanged),
		std::move(lookup));
	peer->owner().giftUpdates(
	) | rpl::on_next([=](const Data::GiftUpdate &update) {
		using Action = Data::GiftUpdate::Action;
		auto &selected = state->selected;
		const auto i = ranges::find_if(selected, [&](const auto &gift) {
			return update.id
				? (gift.manageId == update.id)
				: (gift.info.unique && gift.info.unique->slug == update.slug);
		});
		if (i == end(selected)) {
			return;
		}
		switch (update.action) {
		case Action::Save: i->hidden = false; break;
		case Action::Unsave: i->hidden = true; i->pinned = false; break;
		case Action::Pin: i->pinned = true; break;
		case Action::Unpin: i->pinned = false; break;
		case Action::Convert:
		case Action::Transfer:
		case Action::Delete: selected.erase(i); break;
		case Action::ResaleChange: break;
		default: return;
		}
		state->changes.fire({});
	}, list->lifetime());
}

void FillGiftSelectionMenu(
		not_null<Ui::RpWidget*> list,
		const Ui::Menu::MenuCallback &addAction) {
	const auto state = Find(list);
	if (!state || state->active || !GiftSelect()) {
		return;
	}
	addAction(Lower(u"Select gifts"_q), [=] {
		if (const auto current = Find(list)) {
			SetActive(current, true);
		}
	}, &st::menuIconSelect);
}

bool GiftSelectionActive(not_null<Ui::RpWidget*> list) {
	const auto state = Find(list);
	return state && state->active;
}

bool GiftSelectionToggle(
		not_null<Ui::RpWidget*> list,
		const Data::SavedStarGift &gift) {
	const auto state = Find(list);
	if (!state || !state->active) {
		return false;
	} else if (state->busy) {
		return true;
	}
	auto &selected = state->selected;
	const auto i = ranges::find(
		selected,
		gift.manageId,
		&Data::SavedStarGift::manageId);
	if (i != end(selected)) {
		selected.erase(i);
	} else {
		selected.push_back(gift);
	}
	UpdateChecks(state, gift.manageId);
	state->changes.fire({});
	return true;
}

bool GiftSelectionDragBegin(
		not_null<Ui::RpWidget*> list,
		const Data::SavedStarGift &anchor) {
	const auto state = Find(list);
	if (!state || !state->active || state->busy || !GiftSelect()) {
		return false;
	}
	state->drag.emplace();
	auto &drag = *state->drag;
	drag.select = !Contains(state, anchor.manageId);
	for (const auto &gift : state->selected) {
		drag.before.emplace(gift.manageId);
	}
	return true;
}

void GiftSelectionDragUpdate(
		not_null<Ui::RpWidget*> list,
		int from,
		int till,
		Fn<const Data::SavedStarGift&(int)> giftAt) {
	const auto state = Find(list);
	if (!state || !state->active || state->busy || !state->drag) {
		return;
	}
	auto &drag = *state->drag;
	auto changed = false;
	if (drag.from == from && drag.till == till) {
		return;
	}
	for (auto i = drag.from; i != drag.till; ++i) {
		if (i < from || i >= till) {
			const auto &gift = giftAt(i);
			changed |= SetSelected(
				state,
				gift,
				drag.before.contains(gift.manageId));
		}
	}
	for (auto i = from; i != till; ++i) {
		if (i < drag.from || i >= drag.till) {
			changed |= SetSelected(state, giftAt(i), drag.select);
		}
	}
	drag.from = from;
	drag.till = till;
	if (changed) {
		state->changes.fire({});
	}
}

void GiftSelectionDragEnd(not_null<Ui::RpWidget*> list) {
	if (const auto state = Find(list)) {
		state->drag.reset();
	}
}

void GiftSelectionRefresh(not_null<Ui::RpWidget*> list) {
	if (const auto state = Find(list); state && state->active) {
		state->changes.fire({});
	}
}

void GiftSelectionApply(
		not_null<Ui::RpWidget*> list,
		not_null<QWidget*> button,
		const Data::SavedStarGiftId &id) {
	const auto state = Find(list);
	if (!state) {
		return;
	}
	auto &checks = Checks();
	auto i = checks.find(button);
	if (!state->active) {
		if (i != end(checks) && i->second->active) {
			i->second->active = false;
			button->update();
		}
		return;
	}
	if (i == end(checks)) {
		auto check = std::make_unique<Check>();
		check->box = std::make_unique<Overview::Layout::Checkbox>(
			[=] { button->update(); },
			st::overviewSmallCheck);
		i = checks.emplace(button, std::move(check)).first;
		QObject::connect(button.get(), &QObject::destroyed, [=] {
			Checks().remove(button);
		});
	}
	const auto check = i->second.get();
	const auto checked = Contains(state, id);
	if (!check->active || check->id != id || check->checked != checked) {
		check->box->setChecked(checked, anim::type::instant);
	}
	check->list = list.get();
	check->id = id;
	check->checked = checked;
	check->active = true;
	button->update();
}

int GiftSelectionBottomSkip(not_null<Ui::RpWidget*> list) {
	const auto state = Find(list);
	return (state && state->active) ? Bar::FullHeight() : 0;
}

} // namespace Tele

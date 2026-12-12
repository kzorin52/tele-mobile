#include "tele/tele_gift_studio_roll.h"

#include "base/random.h"
#include "data/data_star_gift.h"
#include "lang/lang_tag.h"
#include "main/main_session.h"
#include "settings/settings_common.h"
#include "tele/tele_gift_fake_upgrade.h"
#include "tele/tele_gift_studio_render.h"
#include "tele/tele_gift_studio_widgets.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "ui/effects/animations.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Tele::GiftStudio {
namespace {

constexpr auto kFakeHistoryLimit = 50;

struct FakeRoll {
	Combo combo;
	QString odds;
};

struct FakeRolls {
	std::vector<FakeRoll> list;
	base::flat_map<QString, int> rolled;
	rpl::event_stream<> changed;
};

struct RollState {
	explicit RollState(RollArgs &&args) : args(std::move(args)) {
	}

	RollArgs args;
	Ui::VerticalLayout *history = nullptr;
	Ui::SlideWrap<Ui::RpWidget> *resultWrap = nullptr;
	Ui::RpWidget *result = nullptr;
	Renderer renderer;
	Ui::Animations::Basic animation;
	crl::time started = 0;
	int frame = 0;
	uint64 request = 0;
	bool opening = false;
};

[[nodiscard]] FakeRolls &Rolls() {
	static auto result = FakeRolls();
	return result;
}

template <typename List>
[[nodiscard]] int PickWeighted(const List &list) {
	auto total = uint64();
	for (const auto &item : list) {
		total += uint64(std::max(item.permille, 0));
	}
	if (!total) {
		return list.empty() ? -1 : base::RandomIndex(int(list.size()));
	}
	auto left = base::RandomValue<uint64>() % total;
	for (auto i = 0; i != int(list.size()); ++i) {
		const auto weight = uint64(std::max(list[i].permille, 0));
		if (left < weight) {
			return i;
		}
		left -= weight;
	}
	return int(list.size()) - 1;
}

void AddHistoryButton(
		not_null<RollState*> state,
		const QString &title,
		const QString &odds,
		const Combo &combo) {
	const auto button = Settings::AddButtonWithLabel(
		state->history,
		rpl::single(title),
		rpl::single(odds),
		st::settingsButtonNoIcon);
	const auto open = state->args.open;
	button->setClickedCallback([=] {
		open(combo);
	});
}

void RefreshHistory(not_null<RollState*> state) {
	const auto history = state->history;
	history->clear();
	const auto list = FakeUpgrades(&state->args.controller->session());
	const auto &fake = Rolls().list;
	for (const auto &roll : fake) {
		const auto &combo = roll.combo;
		AddHistoryButton(
			state,
			(CollectionTitle(combo.collection)
				+ u" #"_q
				+ Lang::FormatCountDecimal(combo.number.toInt())
				+ u" \u00B7 "_q
				+ ModelTitle(combo.model)),
			roll.odds,
			combo);
	}
	if (list.empty() && fake.empty()) {
		history->add(
			object_ptr<Ui::FlatLabel>(
				history,
				Lower(u"Upgrades show up here."_q),
				st::boxDividerLabel),
			style::margins(0, 0, 0, st::boxRowPadding.left() / 4));
	}
	for (const auto &gift : list) {
		const auto title = gift->title
			+ u" #"_q
			+ Lang::FormatCountDecimal(gift->number)
			+ u" \u00B7 "_q
			+ gift->model.name;
		const auto odds = RarityOdds(
			gift->model.rarityValue,
			gift->backdrop.rarityPermille());
		AddHistoryButton(state, title, odds, Combo{
			.collection = gift->title,
			.model = gift->model.name,
			.backdrop = gift->backdrop.name,
			.symbol = gift->pattern.name,
			.title = gift->title,
			.number = QString::number(gift->number),
		});
	}
	if (!list.empty() || !fake.empty()) {
		const auto session = &state->args.controller->session();
		Settings::AddButtonWithIcon(
			history,
			rpl::single(Lower(u"Clear history"_q)),
			st::settingsAttentionButton
		)->setClickedCallback(crl::guard(history, [=] {
			crl::on_main(history, [=] {
				auto &rolls = Rolls();
				rolls.list.clear();
				rolls.rolled.clear();
				rolls.changed.fire({});
				ClearFakeUpgrades(session);
			});
		}));
	}
	history->resizeToWidth(state->args.width);
}

void ShowFakeResult(
		not_null<RollState*> state,
		const QString &collection,
		const Parts &parts,
		int model,
		int backdrop,
		int symbol,
		int number) {
	const auto &chosenModel = parts.models[model];
	const auto &chosenBackdrop = parts.backdrops[backdrop];
	const auto &chosenSymbol = parts.symbols[symbol];
	const auto request = ++state->request;
	auto &renderer = state->renderer;
	state->animation.stop();
	state->frame = 0;
	renderer.setModel(QByteArray());
	renderer.setSymbol(QByteArray());
	renderer.setColors(chosenBackdrop.colors);
	renderer.setTexts({
		.title = CollectionTitle(collection),
		.number = NumberText(QString::number(number)),
		.subtitle = chosenModel.name,
		.model = chosenModel.name,
		.backdrop = chosenBackdrop.name,
		.symbol = chosenSymbol.name,
		.rarity = RarityOdds(
			RarityValue(chosenModel),
			chosenBackdrop.permille),
	});
	state->resultWrap->show(anim::type::instant);
	state->result->update();
	const auto result = state->result;
	RequestModel(collection, chosenModel, crl::guard(result, [=](
			QByteArray json) {
		if (request != state->request) {
			return;
		}
		state->renderer.setModel(json);
		state->started = crl::now();
		if (state->renderer.hasModel()) {
			state->animation.start();
		}
		result->update();
	}), [] {});
	RequestSymbol(collection, chosenSymbol, crl::guard(result, [=](
			QByteArray json) {
		if (request == state->request) {
			state->renderer.setSymbol(json);
			result->update();
		}
	}), [] {});
}

void RollFake(not_null<RollState*> state, const QString &collection) {
	const auto controller = state->args.controller;
	state->opening = true;
	RequestParts(collection, crl::guard(state->history, [=](Parts parts) {
		state->opening = false;
		const auto model = PickWeighted(parts.models);
		const auto backdrop = PickWeighted(parts.backdrops);
		const auto symbol = PickWeighted(parts.symbols);
		if (model < 0 || backdrop < 0 || symbol < 0) {
			ShowTeleToast(controller, Lower(u"Couldn't load the parts."_q));
			return;
		}
		auto &rolls = Rolls();
		const auto number = ++rolls.rolled[collection];
		rolls.list.insert(begin(rolls.list), FakeRoll{
			.combo = Combo{
				.collection = collection,
				.model = parts.models[model].key(),
				.backdrop = parts.backdrops[backdrop].name,
				.symbol = parts.symbols[symbol].name,
				.title = CollectionTitle(collection),
				.number = QString::number(number),
			},
			.odds = RarityOdds(
				RarityValue(parts.models[model]),
				parts.backdrops[backdrop].permille),
		});
		if (int(rolls.list.size()) > kFakeHistoryLimit) {
			rolls.list.resize(kFakeHistoryLimit);
		}
		rolls.changed.fire({});
		ShowFakeResult(
			state,
			collection,
			parts,
			model,
			backdrop,
			symbol,
			number);
	}), crl::guard(state->history, [=] {
		state->opening = false;
		ShowTeleToast(controller, Lower(u"Couldn't load the parts."_q));
	}));
}

void Roll(not_null<RollState*> state) {
	if (state->opening) {
		return;
	}
	const auto controller = state->args.controller;
	const auto collection = state->args.collection();
	if (collection.isEmpty()) {
		ShowTeleToast(controller, Lower(u"Pick a collection first."_q));
		return;
	} else if (IsRegularGift(collection)) {
		ShowTeleToast(controller, Lower(u"Regular gifts can't be upgraded."_q));
		return;
	} else if (IsFakeCollection(collection)) {
		RollFake(state, collection);
		return;
	}
	++state->request;
	state->animation.stop();
	state->resultWrap->hide(anim::type::instant);
	state->opening = true;
	ShowFakeUpgrade(
		controller,
		collection,
		crl::guard(state->history, [=](bool) {
			state->opening = false;
		}));
}

} // namespace

Fn<void()> SetupRoll(
		not_null<Ui::VerticalLayout*> container,
		RollArgs &&args) {
	const auto state = container->lifetime().make_state<RollState>(
		std::move(args));
	const auto width = state->args.width;
	const auto line = st::boxRowPadding.left() / 4;
	container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			Lower(u"Pick a collection on the left and press upgrade."_q),
			st::boxDividerLabel),
		style::margins(0, line, 0, line));
	const auto upgrade = container->add(
		object_ptr<Ui::RoundButton>(
			container,
			rpl::single(Lower(u"Upgrade"_q)),
			st::defaultActiveButton),
		style::margins(0, line, 0, line));
	upgrade->setTextTransform(Ui::RoundButtonTextTransform::NoTransform);
	upgrade->setFullWidth(width);
	upgrade->setClickedCallback([=] {
		Roll(state);
	});
	state->resultWrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::RpWidget>>(
			container,
			object_ptr<Ui::RpWidget>(container)),
		style::margins(0, line, 0, line));
	state->resultWrap->hide(anim::type::instant);
	state->result = state->resultWrap->entity();
	{
		auto options = Options();
		options.canvas = DefaultCanvas(LayoutKind::Cover, 1);
		state->renderer.setOptions(options);
		state->result->resize(
			width,
			std::max(
				int(base::SafeRound(width
					* options.canvas.height()
					/ float64(options.canvas.width()))),
				1));
	}
	state->result->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(state->result);
		state->renderer.paint(p, state->result->size(), state->frame);
	}, state->result->lifetime());
	state->animation.init([=](crl::time now) {
		const auto count = state->renderer.framesCount();
		if (!count) {
			return;
		}
		const auto passed = now - state->started;
		state->frame = int(passed * state->renderer.frameRate() / 1000.)
			% count;
		state->result->update();
	});
	container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			Lower(u"Space or Enter opens it again. Nothing is bought: "
				"rarity decides the result."_q),
			st::boxDividerLabel),
		style::margins(0, 0, 0, line));
	Ui::AddSkip(container);
	container->add(
		object_ptr<Ui::FlatLabel>(
			container,
			Lower(u"History"_q),
			st::defaultSubsectionTitle),
		style::margins(0, 0, 0, line));
	state->history = container->add(
		object_ptr<Ui::VerticalLayout>(container));
	RefreshHistory(state);
	rpl::merge(
		FakeUpgradesChanged(&state->args.controller->session()),
		Rolls().changed.events()
	) | rpl::on_next([=] {
		RefreshHistory(state);
	}, state->history->lifetime());
	return [=] {
		Roll(state);
	};
}

} // namespace Tele::GiftStudio

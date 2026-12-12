#include "tele/tele_rich_length.h"

#include "base/weak_ptr.h"
#include "core/application.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_message.h"
#include "iv/iv_instance.h"
#include "iv/iv_rich_page.h"
#include "iv/markdown/iv_markdown_article_layout_blocks.h"
#include "iv/markdown/iv_markdown_prepare.h"
#include "main/main_session.h"
#include "lang/lang_keys.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_translations.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/fields/number_input.h"
#include "ui/wrap/padding_wrap.h"
#include "styles/style_layers.h"
#include "styles/style_widgets.h"

#include <unordered_map>

namespace Tele {
namespace {

constexpr auto kNoLimit = std::numeric_limits<int>::max();
constexpr auto kCompactThreshold = 256;
constexpr auto kPresets = std::array{ 3, 5, 10, 20, 50 };

struct SessionState {
	base::flat_set<FullMsgId> expanded;
	base::flat_set<FullMsgId> requested;
	base::flat_set<FullMsgId> failed;
};

struct State {
	State();

	base::flat_map<not_null<Main::Session*>, SessionState> sessions;
	std::unordered_map<
		const HistoryView::Element*,
		base::weak_ptr<HistoryView::Element>> views;
	size_t compactAt = kCompactThreshold;
	rpl::lifetime lifetime;
};

State &Get() {
	static State state;
	return state;
}

void RefreshAll(State &state) {
	auto items = base::flat_set<not_null<HistoryItem*>>();
	for (const auto &[key, weak] : state.views) {
		if (const auto view = weak.get()) {
			items.emplace(view->data());
		}
	}
	state.views.clear();
	for (const auto &item : items) {
		item->history()->owner().requestItemViewRefresh(item);
	}
}

State::State() {
	rpl::merge(
		RichMessageLengthValue() | rpl::skip(1) | rpl::to_empty,
		RichShowMoreValue() | rpl::skip(1) | rpl::to_empty
	) | rpl::on_next([] {
		auto &state = Get();
		for (auto &[session, entry] : state.sessions) {
			entry.expanded.clear();
		}
		RefreshAll(state);
	}, lifetime);
}

SessionState &ForSession(not_null<Main::Session*> session) {
	auto &state = Get();
	const auto i = state.sessions.find(session);
	if (i != end(state.sessions)) {
		return i->second;
	}
	session->lifetime().add([=] {
		Get().sessions.remove(session);
	});
	return state.sessions.emplace(session, SessionState()).first->second;
}

void Track(not_null<HistoryView::Element*> view) {
	auto &state = Get();
	state.views.emplace(view.get(), base::make_weak(view.get()));
	if (state.views.size() < state.compactAt) {
		return;
	}
	std::erase_if(state.views, [](const auto &pair) {
		return !pair.second.get();
	});
	state.compactAt = std::max(
		size_t(kCompactThreshold),
		state.views.size() * 2);
}

[[nodiscard]] int Limit() {
	const auto value = RichMessageLength();
	return value.isEmpty()
		? 0
		: (value == u"all"_q)
		? kNoLimit
		: value.toInt();
}

[[nodiscard]] bool Expanded(not_null<HistoryItem*> item) {
	return ForSession(&item->history()->session()).expanded.contains(
		item->fullId());
}

[[nodiscard]] int CountBlocks(
		const std::vector<Iv::Markdown::PreparedBlock> &blocks) {
	return int(ranges::count_if(blocks, [](const auto &block) {
		return !Iv::Markdown::IsAnchorOnlyBlock(block);
	}));
}

void Refresh(not_null<HistoryItem*> item) {
	item->history()->owner().requestItemViewRefresh(item);
}

} // namespace

std::shared_ptr<const Iv::RichPage> RichPageToShow(
		not_null<HistoryItem*> item,
		std::shared_ptr<const Iv::RichPage> page) {
	if (!page || page != item->richPage() || !page->part) {
		return page;
	}
	const auto full = item->fullRichPage();
	return (full && (Limit() || Expanded(item))) ? full : page;
}

void CutRichBlocks(
		not_null<HistoryView::Element*> view,
		not_null<HistoryView::HistoryMessageRichPage*> rich,
		std::vector<Iv::Markdown::PreparedBlock> &blocks) {
	rich->teleCut = false;
	rich->teleNeedsFull = false;
	Track(view);
	const auto limit = Limit();
	const auto expanded = Expanded(view->data());
	if (!limit && !expanded) {
		return;
	}
	const auto partial = rich->page && rich->page->part;
	if (expanded) {
		rich->teleNeedsFull = partial;
		return;
	}
	const auto count = CountBlocks(blocks);
	if (count <= limit) {
		rich->teleNeedsFull = partial;
		return;
	}
	auto kept = 0;
	const auto from = ranges::find_if(blocks, [&](const auto &block) {
		return !Iv::Markdown::IsAnchorOnlyBlock(block) && (++kept > limit);
	});
	blocks.erase(from, end(blocks));
	rich->teleCut = true;
}

void LoadFullRichPage(
		not_null<const HistoryView::Element*> view,
		not_null<const HistoryView::HistoryMessageRichPage*> rich) {
	if (!rich->teleNeedsFull) {
		return;
	}
	const auto item = view->data();
	if (item->fullRichPage()) {
		return;
	}
	const auto session = &item->history()->session();
	auto &requested = ForSession(session).requested;
	if (!requested.emplace(item->fullId()).second) {
		return;
	}
	const auto itemId = item->fullId();
	Core::App().iv().resolveRichMessage(session, item, [=](
			std::shared_ptr<const Iv::RichPage> page) {
		if (!page) {
			ForSession(session).failed.emplace(itemId);
			return;
		}
		if (const auto item = session->data().message(itemId)) {
			Refresh(item);
		}
	});
}

RichButton RichViewButton(
		not_null<HistoryItem*> item,
		const HistoryView::HistoryMessageRichPage *rich) {
	const auto page = item->richPage();
	const auto partial = page && page->part;
	if (!rich || (!Limit() && RichShowMore().isEmpty())) {
		return partial ? RichButton::More : RichButton::None;
	}
	const auto shownPartial = rich->page && rich->page->part;
	if (Expanded(item)) {
		return shownPartial ? RichButton::More : RichButton::Less;
	}
	return (rich->teleCut || shownPartial)
		? RichButton::More
		: RichButton::None;
}

bool HandleRichShowMore(not_null<HistoryItem*> item) {
	const auto id = item->fullId();
	auto &state = ForSession(&item->history()->session());
	if (RichShowMore().isEmpty()
		|| state.failed.contains(id)
		|| item->translatedRichPage() != item->richPage()) {
		return false;
	}
	auto &expanded = state.expanded;
	if (!expanded.remove(id)) {
		expanded.emplace(id);
	}
	Refresh(item);
	return true;
}

QString RichMessageLengthLabel(const QString &value) {
	if (value.isEmpty()) {
		return Lower(u"Default"_q);
	} else if (value == u"all"_q) {
		return Lower(u"No limit"_q);
	}
	const auto blocks = value.toInt();
	return Lower(Plural(u"%1 block"_q, u"%1 blocks"_q, blocks)).arg(blocks);
}

void CustomRichMessageLengthBox(not_null<Ui::GenericBox*> box) {
	box->setTitle(rpl::single(Lower(u"Rich message length"_q)));
	const auto current = Limit();
	const auto wrap = box->addRow(object_ptr<Ui::FixedHeightWidget>(
		box,
		st::defaultInputField.heightMin));
	const auto field = Ui::CreateChild<Ui::NumberInput>(
		wrap,
		st::defaultInputField,
		rpl::single(Lower(u"Blocks"_q)),
		(current > 0 && current < kNoLimit)
			? QString::number(current)
			: QString(),
		kMaxRichMessageLength);
	wrap->widthValue() | rpl::on_next([=](int width) {
		field->move(0, 0);
		field->resize(width, field->height());
		wrap->resize(width, field->height());
	}, wrap->lifetime());
	field->selectAll();
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	const auto save = [=] {
		const auto value = field->getLastText().toInt();
		if (value < 1 || value > kMaxRichMessageLength) {
			field->showError();
			return;
		}
		SetRichMessageLength(QString::number(value));
		box->closeBox();
	};
	QObject::connect(field, &Ui::NumberInput::submitted, box, save);
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

void RichMessageLengthBox(not_null<Ui::GenericBox*> box) {
	auto values = std::vector<QString>{ QString() };
	for (const auto blocks : kPresets) {
		values.push_back(QString::number(blocks));
	}
	values.push_back(u"all"_q);
	auto options = std::vector<QString>();
	for (const auto &value : values) {
		options.push_back(RichMessageLengthLabel(value));
	}
	options.push_back(Lower(u"Custom"_q));
	const auto now = RichMessageLength();
	const auto i = ranges::find(values, now);
	const auto custom = (i == end(values));
	const auto show = box->uiShow();
	const auto openCustom = [=] {
		crl::on_main([=] {
			show->showBox(Box(CustomRichMessageLengthBox));
		});
	};
	SingleChoiceBox(box, {
		.title = rpl::single(Lower(u"Rich message length"_q)),
		.options = options,
		.initialSelection = custom ? int(values.size()) : int(i - begin(values)),
		.callback = [=](int index) {
			if (index == int(values.size())) {
				openCustom();
			} else {
				SetRichMessageLength(values[index]);
			}
		},
	});
	if (custom) {
		box->addLeftButton(rpl::single(Lower(u"Change"_q)), [=] {
			openCustom();
			box->closeBox();
		});
	}
}

} // namespace Tele

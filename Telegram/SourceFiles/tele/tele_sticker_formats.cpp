#include "tele/tele_sticker_formats.h"

#include "apiwrap.h"
#include "base/weak_qptr.h"
#include "boxes/stickers_box.h"
#include "chat_helpers/compose/compose_show.h"
#include "data/data_document.h"
#include "data/data_session.h"
#include "data/stickers/data_stickers.h"
#include "data/stickers/data_stickers_set.h"
#include "main/main_session.h"
#include "settings/settings_common.h"
#include "storage/storage_account.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_translations.h"
#include "ui/boxes/confirm_box.h"
#include "ui/controls/tabbed_search.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_media_player.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Tele {
namespace {

using SetFlag = Data::StickersSetFlag;

struct FormatName {
	StickerFormat format = StickerFormat::All;
	const char *name = nullptr;
};

constexpr auto kSetFormats = std::array{
	FormatName{ StickerFormat::All, "All" },
	FormatName{ StickerFormat::Static, "Static" },
	FormatName{ StickerFormat::Animated, "Animated" },
	FormatName{ StickerFormat::Video, "Video" },
	FormatName{ StickerFormat::Mixed, "Mixed" },
};

constexpr auto kSearchFormats = std::array{
	FormatName{ StickerFormat::All, "All" },
	FormatName{ StickerFormat::Static, "Static" },
	FormatName{ StickerFormat::Animated, "Animated" },
	FormatName{ StickerFormat::Video, "Video" },
};

[[nodiscard]] QString Name(StickerFormat format) {
	for (const auto &entry : kSetFormats) {
		if (entry.format == format) {
			return Lower(QString::fromLatin1(entry.name));
		}
	}
	return QString();
}

[[nodiscard]] QString SortName(StickerSetSort sort, bool emoji) {
	switch (sort) {
	case StickerSetSort::Upstream: return Lower(u"Upstream order"_q);
	case StickerSetSort::Format: return Lower(u"Format"_q);
	case StickerSetSort::Name: return Lower(u"Name"_q);
	case StickerSetSort::Count: return emoji
		? Lower(u"Emoji count"_q)
		: Lower(u"Sticker count"_q);
	}
	return QString();
}

template <typename List>
[[nodiscard]] StickerFormat FormatOf(const List &list) {
	auto result = StickerFormat::Unknown;
	for (const auto document : list) {
		const auto format = DocumentFormat(document);
		if (format == StickerFormat::Unknown) {
			continue;
		} else if (result == StickerFormat::Unknown) {
			result = format;
		} else if (result != format) {
			return StickerFormat::Mixed;
		}
	}
	return result;
}

[[nodiscard]] int Rank(StickerFormat format) {
	switch (format) {
	case StickerFormat::Static: return 0;
	case StickerFormat::Animated: return 1;
	case StickerFormat::Video: return 2;
	case StickerFormat::Mixed: return 3;
	case StickerFormat::All:
	case StickerFormat::Unknown: break;
	}
	return 4;
}

[[nodiscard]] int CompareNames(
		not_null<Data::StickersSet*> a,
		not_null<Data::StickersSet*> b) {
	return QString::localeAwareCompare(a->title.toLower(), b->title.toLower());
}

void PopupBelow(
		base::unique_qptr<Ui::PopupMenu> &menu,
		not_null<QWidget*> button) {
	menu->popup(button->mapToGlobal(QPoint(0, button->height())));
}

class StickerSetsBar final : public Ui::RpWidget {
public:
	StickerSetsBar(QWidget *parent, StickerSetsBarDescriptor &&descriptor);

protected:
	void paintEvent(QPaintEvent *e) override;

private:
	void refreshLabels();
	void layout(int outer);
	void showFormatMenu();
	void showSortMenu();
	void confirmRemove();

	const std::shared_ptr<ChatHelpers::Show> _show;
	const bool _emoji = false;
	const Fn<void(StickerSetView)> _changed;
	const Fn<int()> _shownCount;
	const Fn<void()> _removeShown;
	const not_null<Ui::LinkButton*> _format;
	const not_null<Ui::LinkButton*> _sort;
	const not_null<Ui::LinkButton*> _remove;
	base::unique_qptr<Ui::PopupMenu> _menu;
	StickerSetView _view;

};

StickerSetsBar::StickerSetsBar(
	QWidget *parent,
	StickerSetsBarDescriptor &&descriptor)
: RpWidget(parent)
, _show(std::move(descriptor.show))
, _emoji(descriptor.emoji)
, _changed(std::move(descriptor.changed))
, _shownCount(std::move(descriptor.shownCount))
, _removeShown(std::move(descriptor.removeShown))
, _format(Ui::CreateChild<Ui::LinkButton>(this, QString()))
, _sort(Ui::CreateChild<Ui::LinkButton>(this, QString()))
, _remove(Ui::CreateChild<Ui::LinkButton>(
	this,
	Lower(u"Remove all shown"_q))) {
	_format->setClickedCallback([=] { showFormatMenu(); });
	_sort->setClickedCallback([=] { showSortMenu(); });
	_remove->setClickedCallback([=] { confirmRemove(); });
	refreshLabels();

	const auto container = descriptor.parent;
	container->widthValue(
	) | rpl::on_next([=](int width) {
		layout(width);
	}, lifetime());
	show();
}

void StickerSetsBar::refreshLabels() {
	_format->setText(Lower(u"Format: %1"_q).arg(Name(_view.filter)));
	_sort->setText(Lower(u"Sort: %1"_q).arg(SortName(_view.sort, _emoji)));
	_remove->setVisible(_view.filter != StickerFormat::All);
	layout(width());
}

void StickerSetsBar::layout(int outer) {
	const auto padding = st::boxRowPadding;
	const auto skip = st::boxLittleSkip;
	resize(outer, _format->height() + 2 * skip + st::lineWidth);
	_format->moveToLeft(padding.left(), skip, outer);
	_sort->moveToLeft(
		padding.left() + _format->width() + 2 * skip,
		skip,
		outer);
	_remove->moveToRight(padding.right(), skip, outer);
}

void StickerSetsBar::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	p.fillRect(
		QRect(0, height() - st::lineWidth, width(), st::lineWidth),
		st::shadowFg);
}

void StickerSetsBar::showFormatMenu() {
	_menu = base::make_unique_q<Ui::PopupMenu>(
		_format.get(),
		st::popupMenuWithIcons);
	for (const auto &entry : kSetFormats) {
		const auto format = entry.format;
		_menu->addAction(Name(format), crl::guard(this, [=] {
			if (_view.filter != format) {
				_view.filter = format;
				refreshLabels();
				_changed(_view);
			}
		}), (_view.filter == format) ? &st::mediaPlayerMenuCheck : nullptr);
	}
	PopupBelow(_menu, _format);
}

void StickerSetsBar::showSortMenu() {
	_menu = base::make_unique_q<Ui::PopupMenu>(
		_sort.get(),
		st::popupMenuWithIcons);
	for (const auto sort : {
			StickerSetSort::Upstream,
			StickerSetSort::Format,
			StickerSetSort::Name,
			StickerSetSort::Count }) {
		_menu->addAction(SortName(sort, _emoji), crl::guard(this, [=] {
			if (_view.sort != sort) {
				_view.sort = sort;
				refreshLabels();
				_changed(_view);
			}
		}), (_view.sort == sort) ? &st::mediaPlayerMenuCheck : nullptr);
	}
	PopupBelow(_menu, _sort);
}

void StickerSetsBar::confirmRemove() {
	const auto count = _shownCount();
	if (!count) {
		_show->showToast(Lower(u"No sets to remove."_q));
		return;
	}
	const auto text = _emoji
		? Plural(u"Remove %1 set?"_q, u"Remove %1 sets?"_q, count)
		: Plural(
			u"Archive %1 set? You can add them back from Archived."_q,
			u"Archive %1 sets? You can add them back from Archived."_q,
			count);
	const auto weak = base::make_weak(this);
	_show->showBox(Ui::MakeConfirmBox({
		.text = Lower(text).arg(count),
		.confirmed = [=](Fn<void()> close) {
			close();
			if (weak) {
				_removeShown();
			}
		},
		.confirmText = Lower(_emoji ? u"Remove"_q : u"Archive"_q),
		.confirmStyle = _emoji ? &st::attentionBoxButton : nullptr,
	}));
}

[[nodiscard]] int &SaveGeneration(
		not_null<Main::Session*> session,
		Data::StickersType type) {
	static auto generations = base::flat_map<
		std::pair<Main::Session*, Data::StickersType>,
		int>();
	const auto key = std::make_pair(session.get(), type);
	if (!generations.contains(key)) {
		session->lifetime().add([=] {
			generations.remove(key);
		});
	}
	return generations[key];
}

struct ArchiveState {
	std::vector<MTPInputStickerSet> inputs;
	Fn<void()> done;
	int index = 0;
	bool failed = false;
	bool stickers = false;
	bool masks = false;
};

void SendArchive(
		not_null<Main::Session*> session,
		std::shared_ptr<ArchiveState> state) {
	if (state->index >= int(state->inputs.size())) {
		if (const auto done = base::take(state->done)) {
			done();
		}
		if (state->failed) {
			auto &stickers = session->data().stickers();
			if (state->stickers) {
				stickers.setLastUpdate(0);
				session->api().updateStickers();
			}
			if (state->masks) {
				stickers.setLastMasksUpdate(0);
				session->api().updateMasks();
			}
		}
		return;
	}
	const auto input = state->inputs[state->index++];
	session->api().request(MTPmessages_InstallStickerSet(
		input,
		MTP_boolTrue()
	)).done([=] {
		SendArchive(session, state);
	}).fail([=] {
		state->failed = true;
		SendArchive(session, state);
	}).send();
}

} // namespace

class SearchFormatButton final : public Ui::AbstractButton {
public:
	SearchFormatButton(
		QWidget *parent,
		not_null<Ui::RpWidget*> owner,
		not_null<Ui::TabbedSearch*> search,
		const style::EmojiPan &st,
		Fn<void()> changed);

	[[nodiscard]] StickerFormat format() const {
		return _format;
	}
	void setReserved(int reserved);

protected:
	void paintEvent(QPaintEvent *e) override;
	void onStateChanged(State was, StateChangeSource source) override;

private:
	void setShown(bool shown);
	void applyReserved();
	void updatePosition();
	void showMenu();
	[[nodiscard]] int skip() const;

	const not_null<Ui::RpWidget*> _parent;
	const not_null<Ui::TabbedSearch*> _search;
	const style::EmojiPan &_st;
	const Fn<void()> _changed;
	base::unique_qptr<Ui::PopupMenu> _menu;
	StickerFormat _format = StickerFormat::All;
	int _reserved = 0;
	bool _shown = false;

};

SearchFormatButton::SearchFormatButton(
	QWidget *parent,
	not_null<Ui::RpWidget*> owner,
	not_null<Ui::TabbedSearch*> search,
	const style::EmojiPan &st,
	Fn<void()> changed)
: AbstractButton(parent)
, _parent(owner)
, _search(search)
, _st(st)
, _changed(std::move(changed)) {
	resize(_st.search.height, _st.search.height);
	setCursor(style::cur_pointer);
	hide();
	setClickedCallback([=] { showMenu(); });

	rpl::combine(
		_search->queryValue(),
		StickerFormatsValue()
	) | rpl::on_next([=](const std::vector<QString> &query, bool on) {
		const auto searching = ranges::any_of(query, [](const QString &q) {
			return !q.trimmed().isEmpty();
		});
		const auto shown = on && searching;
		if (!shown && _format != StickerFormat::All) {
			_format = StickerFormat::All;
			if (searching) {
				_changed();
			}
		}
		setShown(shown);
	}, lifetime());

	_parent->widthValue(
	) | rpl::on_next([=](int) {
		updatePosition();
	}, lifetime());
}

int SearchFormatButton::skip() const {
	return _st.search.groupSkip;
}

void SearchFormatButton::setReserved(int reserved) {
	_reserved = reserved;
	applyReserved();
}

void SearchFormatButton::setShown(bool shown) {
	if (_shown == shown) {
		return;
	}
	_shown = shown;
	if (!shown) {
		_menu = nullptr;
	}
	setVisible(shown);
	applyReserved();
}

void SearchFormatButton::applyReserved() {
	_search->setRightReserved(_reserved
		+ (_shown ? (width() + skip()) : 0));
	updatePosition();
}

void SearchFormatButton::updatePosition() {
	move(
		_parent->width() - _st.searchMargin.right() - _reserved - width(),
		_st.searchMargin.top());
	raise();
}

void SearchFormatButton::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	auto hq = PainterHighQualityEnabler(p);
	const auto active = (_format != StickerFormat::All);
	p.setPen(Qt::NoPen);
	p.setBrush((active || isOver()) ? _st.search.bgActive : _st.search.bg);
	const auto radius = height() / 2.;
	p.drawRoundedRect(rect(), radius, radius);
	st::menuIconTagFilter.paintInCenter(
		p,
		rect(),
		(active ? _st.search.fgActive : _st.search.fg)->c);
}

void SearchFormatButton::onStateChanged(
		State was,
		StateChangeSource source) {
	update();
}

void SearchFormatButton::showMenu() {
	_menu = base::make_unique_q<Ui::PopupMenu>(
		this,
		st::popupMenuWithIcons);
	for (const auto &entry : kSearchFormats) {
		const auto format = entry.format;
		_menu->addAction(Name(format), crl::guard(this, [=] {
			if (_format != format) {
				_format = format;
				update();
				_changed();
			}
		}), (_format == format) ? &st::mediaPlayerMenuCheck : nullptr);
	}
	PopupBelow(_menu, this);
}

StickerFormat DocumentFormat(not_null<DocumentData*> document) {
	const auto sticker = document->sticker();
	if (!sticker) {
		return StickerFormat::Unknown;
	}
	switch (sticker->type) {
	case StickerType::Webp: return StickerFormat::Static;
	case StickerType::Tgs: return StickerFormat::Animated;
	case StickerType::Webm: return StickerFormat::Video;
	}
	return StickerFormat::Unknown;
}

StickerFormat SetFormat(not_null<Data::StickersSet*> set) {
	if ((set->flags & SetFlag::NotLoaded) || set->stickers.isEmpty()) {
		return StickerFormat::Unknown;
	}
	return FormatOf(set->stickers);
}

StickerFormat SearchSetFormat(not_null<Data::StickersSet*> set) {
	const auto result = SetFormat(set);
	return (result != StickerFormat::Unknown)
		? result
		: FormatOf(set->covers);
}

bool FormatMatches(StickerFormat filter, StickerFormat format) {
	return (filter == StickerFormat::All) || (filter == format);
}

bool SetSortedBefore(
		StickerSetSort sort,
		not_null<Data::StickersSet*> a,
		int aCount,
		not_null<Data::StickersSet*> b,
		int bCount) {
	switch (sort) {
	case StickerSetSort::Upstream: return false;
	case StickerSetSort::Name: return CompareNames(a, b) < 0;
	case StickerSetSort::Format: {
		const auto aRank = Rank(SetFormat(a));
		const auto bRank = Rank(SetFormat(b));
		return (aRank != bRank)
			? (aRank < bRank)
			: (CompareNames(a, b) < 0);
	}
	case StickerSetSort::Count:
		return (aCount != bCount)
			? (aCount > bCount)
			: (CompareNames(a, b) < 0);
	}
	return false;
}

Ui::RpWidget *CreateStickerSetsBar(StickerSetsBarDescriptor &&descriptor) {
	if (!StickerFormats()) {
		return nullptr;
	}
	return Ui::CreateChild<StickerSetsBar>(
		descriptor.parent.get(),
		std::move(descriptor));
}

void ArchiveStickerSets(
		not_null<Main::Session*> session,
		Data::StickersType saveType,
		const QList<uint64> &ids,
		Fn<void()> done) {
	auto &stickers = session->data().stickers();
	const auto &sets = stickers.sets();
	auto state = std::make_shared<ArchiveState>();
	const auto generation = ++SaveGeneration(session, saveType);
	state->done = [=] {
		if (SaveGeneration(session, saveType) == generation) {
			done();
		}
	};
	for (const auto id : ids) {
		const auto i = sets.find(id);
		if (i == end(sets)) {
			continue;
		}
		const auto set = i->second.get();
		const auto type = set->type();
		if (type == Data::StickersType::Emoji
			|| (set->flags & SetFlag::Archived)) {
			continue;
		}
		const auto masks = (type == Data::StickersType::Masks);
		auto &order = masks
			? stickers.maskSetsOrderRef()
			: stickers.setsOrderRef();
		order.removeAll(id);
		auto &archived = masks
			? stickers.archivedMaskSetsOrderRef()
			: stickers.archivedSetsOrderRef();
		if (!archived.contains(id)) {
			archived.push_front(id);
		}
		set->flags |= SetFlag::Archived;
		state->inputs.push_back(set->mtpInput());
		(masks ? state->masks : state->stickers) = true;
	}
	if (state->stickers) {
		session->local().writeInstalledStickers();
		session->local().writeArchivedStickers();
		stickers.notifyUpdated(Data::StickersType::Stickers);
	}
	if (state->masks) {
		session->local().writeInstalledMasks();
		session->local().writeArchivedMasks();
		stickers.notifyUpdated(Data::StickersType::Masks);
	}
	SendArchive(session, state);
}

SearchFormatButton *AddSearchFormatButton(
		not_null<Ui::RpWidget*> parent,
		not_null<Ui::TabbedSearch*> search,
		const style::EmojiPan &st,
		Fn<void()> changed) {
	return Ui::CreateChild<SearchFormatButton>(
		parent.get(),
		parent,
		search,
		st,
		std::move(changed));
}

void SetSearchFormatReserved(SearchFormatButton *button, int reserved) {
	if (button) {
		button->setReserved(reserved);
	}
}

StickerFormat SearchFormat(const SearchFormatButton *button) {
	return (button && StickerFormats())
		? button->format()
		: StickerFormat::All;
}

void AddEmojiSetsButton(
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller) {
	const auto wrap = container->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			container,
			object_ptr<Ui::VerticalLayout>(container)));
	const auto button = Settings::AddButtonWithIcon(
		wrap->entity(),
		rpl::single(Lower(u"Emoji sets you have"_q)),
		st::settingsButton,
		{ &st::menuIconEmoji });
	button->addClickHandler([=] {
		controller->show(Box<StickersBox>(
			controller->uiShow(),
			Data::StickersType::Emoji));
	});
	wrap->toggleOn(StickerFormatsValue());
	wrap->finishAnimating();
}

void AddEmojiSetsAction(
		not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<ChatHelpers::Show> show) {
	if (!StickerFormats()) {
		return;
	}
	menu->addAction(Lower(u"Manage emoji sets"_q), [=] {
		show->showBox(Box<StickersBox>(show, Data::StickersType::Emoji));
	}, &st::menuIconEmoji);
}

} // namespace Tele

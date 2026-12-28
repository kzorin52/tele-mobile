#include "settings/settings_tele.h"

#include "base/platform/base_platform_info.h"
#include "base/event_filter.h"
#include "base/options.h"
#include "base/timer.h"
#include "boxes/peer_list_controllers.h"
#include "core/application.h"
#include "core/deep_links/deep_links_settings.h"
#include "core/file_utilities.h"
#include "core/version.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "dialogs/ui/dialogs_bottom_button.h"
#include "history/history.h"
#include "info/profile/info_profile_actions.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "platform/platform_specific.h"
#include "settings/sections/settings_main.h"
#include "settings/settings_builder.h"
#include "settings/settings_common_session.h"
#ifdef DESKTOP_APP_MOBILE
#include "platform/platform_media_picker.h"
#endif // DESKTOP_APP_MOBILE
#include "tele/mobile/mobile_settings.h"
#include "tele/mobile/mobile_shell.h"
#include "tele/scripting/tele_script_manager.h"
#include "tele/tele_app_icon_box.h"
#include "tele/tele_app_icons.h"
#include "tele/tele_app_links.h"
#include "tele/tele_app_links_box.h"
#include "tele/tele_badges.h"
#include "tele/tele_build.h"
#include "tele/tele_changelog_history.h"
#include "tele/tele_chat_backgrounds.h"
#include "tele/tele_debug_logs.h"
#include "tele/tele_download_cleanup.h"
#include "tele/tele_drafts.h"
#include "tele/tele_drafts_box.h"
#include "tele/tele_ghost.h"
#include "tele/tele_ghost_preview.h"
#include "tele/tele_gift_grid.h"
#include "tele/tele_gift_studio.h"
#include "tele/tele_hidden_words.h"
#include "tele/tele_ignored.h"
#include "tele/tele_invisible.h"
#include "tele/tele_kept_store.h"
#include "tele/tele_online_notify.h"
#include "tele/tele_link_rewrites.h"
#include "tele/tele_link_rewrites_box.h"
#include "tele/tele_local_drafts.h"
#include "tele/tele_local_names.h"
#include "tele/tele_local_password.h"
#include "tele/tele_launch_flags.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_mascot.h"
#include "tele/tele_menu_editor.h"
#include "tele/tele_menu_registry.h"
#include "tele/tele_merge_messages.h"
#include "tele/tele_mtp_console.h"
#include "tele/tele_mtp_inspector.h"
#include "tele/tele_mtp_log.h"
#include "tele/tele_new_settings.h"
#include "tele/tele_options.h"
#include "tele/tele_profile_preview.h"
#include "tele/tele_reaction_editor.h"
#include "tele/tele_rich_length.h"
#include "tele/tele_server_notices.h"
#include "tele/tele_settings_io_box.h"
#include "tele/tele_support_app.h"
#include "tele/tele_title_box.h"
#include "tele/tele_translations.h"
#include "tele/tele_updater.h"
#include "tele/tele_username_aliases.h"
#include "tele/tele_volumes.h"
#include "tele/tele_window_corners.h"
#include "ui/boxes/confirm_box.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/controls/sub_tabs.h"
#include "ui/effects/animations.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "ui/wrap/padding_wrap.h"
#include "ui/text/format_values.h"
#include "ui/text/text_entity.h"
#include "ui/toast/toast.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/search_field_controller.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/shadow.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_dialogs.h"
#include "styles/style_dialogs_widget.h"
#include "styles/style_edit_peer_members.h"
#include "styles/style_info.h"
#include "styles/style_menu_icons.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QDir>
#include <QtCore/QRegularExpression>
#include <QtGui/QDesktopServices>

namespace Settings {
namespace {

using namespace Builder;

struct Category {
	QString path;
	QString title;
	const style::icon *icon = nullptr;
	QStringList keywords;
	Type id;
	void (*fill)(SectionBuilder&) = nullptr;
	std::unique_ptr<BuildHelper> helper;
};

const auto kNewId = u"tele-new"_q;

[[nodiscard]] const std::vector<Category> &Categories();

struct TeleSearchState {
	QString query;
};

class TeleSection final : public Section<TeleSection> {
public:
	TeleSection(
		QWidget *parent,
		not_null<Window::SessionController*> controller);

	[[nodiscard]] rpl::producer<QString> title() override;
	void showFinished() override;
	void setInnerFocus() override;
	void sectionSaveState(std::any &state) override;
	void sectionRestoreState(const std::any &state) override;
	[[nodiscard]] base::weak_qptr<Ui::RpWidget> createPinnedToTop(
		not_null<QWidget*> parent) override;

private:
	struct Result {
		SearchEntry entry;
		QStringList terms;
		QString subtitle;
		not_null<const style::icon*> icon;
	};

	void setupContent();
	void buildIndex();
	void applyQuery(const QString &query);

	Type _redirect;
	std::unique_ptr<Ui::SearchFieldController> _searchController;
	Ui::InputField *_searchField = nullptr;
	Ui::SlideWrap<Ui::VerticalLayout> *_main = nullptr;
	Ui::SlideWrap<Ui::VerticalLayout> *_results = nullptr;
	std::vector<Result> _index;
	Fn<void()> _openFirst;
	QString _pendingQuery;

};

struct NewPage {
	QString title;
	Type section;
	void (*fill)(SectionBuilder&) = nullptr;
	std::vector<QString> ids;
};

struct NewPages {
	std::vector<NewPage> list;
	base::flat_map<QString, base::flat_set<int>> where;
};

struct NewSectionState {
	int version = 0;
	QString query;
};

class NewSection final : public Section<NewSection> {
public:
	NewSection(
		QWidget *parent,
		not_null<Window::SessionController*> controller);

	[[nodiscard]] rpl::producer<QString> title() override;
	void showFinished() override;
	void setInnerFocus() override;
	void sectionSaveState(std::any &state) override;
	void sectionRestoreState(const std::any &state) override;
	[[nodiscard]] base::weak_qptr<Ui::RpWidget> createPinnedToTop(
		not_null<QWidget*> parent) override;

private:
	void setupContent();
	void refreshTabs();
	void pickVersion(int version);
	void setQuery(const QString &query);
	void rebuild();

	const NewPages _pages;
	std::unique_ptr<HighlightRegistry> _highlights;
	Ui::SlideWrap<Ui::RpWidget> *_header = nullptr;
	Fn<void()> _playHeader;
	Ui::VerticalLayout *_content = nullptr;
	Ui::SlideWrap<Ui::SubTabs> *_tabsWrap = nullptr;
	Ui::SubTabs *_tabs = nullptr;
	std::unique_ptr<Ui::SearchFieldController> _searchController;
	Ui::InputField *_searchField = nullptr;
	QString _query;
	int _version = 0;
	bool _versionPicked = false;

};

class CategorySection final : public AbstractSection {
public:
	CategorySection(
		QWidget *parent,
		not_null<Window::SessionController*> controller,
		int index);

	[[nodiscard]] Type id() const override;
	[[nodiscard]] rpl::producer<QString> title() override;
	void showFinished() override;

private:
	const int _index = 0;
	Type _redirect;

};

class CategoryFactory final : public AbstractSectionFactory {
public:
	explicit CategoryFactory(int index) : _index(index) {
	}

	object_ptr<AbstractSection> create(
			not_null<QWidget*> parent,
			not_null<Window::SessionController*> controller,
			not_null<Ui::ScrollArea*>,
			rpl::producer<Container>) const override {
		return object_ptr<CategorySection>(parent, controller, _index);
	}

private:
	const int _index = 0;

};

[[nodiscard]] AbstractSection *FindSection(not_null<QWidget*> widget) {
	for (auto parent = widget->parentWidget()
		; parent
		; parent = parent->parentWidget()) {
		if (const auto section = dynamic_cast<AbstractSection*>(parent)) {
			return section;
		}
	}
	return nullptr;
}

void SetupCopyLink(
		not_null<Ui::RpWidget*> widget,
		Type section,
		const QString &id) {
	const auto menu = widget->lifetime().make_state<
		base::unique_qptr<Ui::PopupMenu>>();
	base::install_event_filter(widget, [=](not_null<QEvent*> e) {
		if (e->type() != QEvent::ContextMenu) {
			return base::EventFilterResult::Continue;
		}
		const auto owner = FindSection(widget);
		const auto link = owner
			? Core::DeepLinks::SettingsDeepLink(
				section ? section : owner->id(),
				id)
			: QString();
		if (link.isEmpty()) {
			return base::EventFilterResult::Continue;
		}
		const auto controller = owner->controller();
		*menu = base::make_unique_q<Ui::PopupMenu>(
			widget,
			st::popupMenuWithIcons);
		(*menu)->addAction(tr::lng_context_copy_link(tr::now), [=] {
			TextUtilities::SetClipboardText(TextForMimeData::Simple(link));
			controller->showToast({
				.text = { tr::lng_channel_public_link_copied(tr::now) },
				.iconLottie = u"toast/voip_invite"_q,
				.iconLottieSize = st::toastLottieIconSize,
			});
		}, &st::menuIconLink);
		(*menu)->popup(QCursor::pos());
		return base::EventFilterResult::Cancel;
	}, widget->lifetime());
}

void SetupLink(not_null<Ui::RpWidget*> widget, const QString &id) {
	SetupCopyLink(widget, nullptr, id);
}

const base::flat_set<QString> *Picked = nullptr;

[[nodiscard]] bool Shown(const QString &id) {
	return ::Tele::Mobile::SettingShown(id)
		&& (!Picked || Picked->contains(id));
}

void ApplySubRow(
	not_null<Ui::RpWidget*> owner,
	Fn<void(std::optional<QColor>)> apply);
void BlockClicksWhenDisabled(not_null<Ui::AbstractButton*> button);

Button *AddButton(
		SectionBuilder &builder,
		SectionBuilder::ButtonArgs &&args,
		const QString &owner = QString()) {
	const auto button = Shown(owner.isEmpty() ? args.id : owner)
		? builder.addButton(std::move(args))
		: nullptr;
	if (button) {
		BlockClicksWhenDisabled(button);
		ApplySubRow(button, [=](std::optional<QColor> color) {
			button->setDisabled(color.has_value());
			button->setColorOverride(color);
		});
	}
	return button;
}

void AddSkip(SectionBuilder &builder) {
	if (!Picked) {
		builder.addSkip();
	}
}

using OptionValue = Fn<rpl::producer<bool>(not_null<::Main::Session*>)>;

struct Requirement {
	Requirement(const char *id) : id(id) {
	}
	Requirement(const char *id, OptionValue value)
	: id(id)
	, value(std::move(value)) {
	}

	const char *id = nullptr;
	bool off = false;
	OptionValue value;
};

[[nodiscard]] Requirement Off(const char id[]) {
	auto result = Requirement(id);
	result.off = true;
	return result;
}

struct Parent {
	Parent() = default;
	Parent(const char *id) {
		if (id) {
			list.emplace_back(id);
		}
	}
	Parent(std::initializer_list<Requirement> requirements)
	: list(requirements) {
	}

	std::vector<Requirement> list;
};

[[nodiscard]] base::flat_map<QString, Parent> &Parents() {
	static auto result = base::flat_map<QString, Parent>();
	return result;
}

[[nodiscard]] base::flat_set<QString> &SubRows() {
	static auto result = base::flat_set<QString>();
	return result;
}

struct OpenGroup {
	QString id;
	std::vector<const char*> toggles;
};

OpenGroup *CurrentGroup = nullptr;

[[nodiscard]] auto GroupChildren()
-> base::flat_map<QString, std::vector<const char*>> & {
	static auto result = base::flat_map<QString, std::vector<const char*>>();
	return result;
}

void TurnOnOption(const char id[]) {
	auto &option = base::options::lookup<bool>(id);
	option.set(true);
	const auto i = GroupChildren().find(option.id());
	if (i == end(GroupChildren())) {
		return;
	}
	const auto any = ranges::any_of(i->second, [](const char *child) {
		return base::options::lookup<bool>(child).value();
	});
	if (!any) {
		for (const auto child : i->second) {
			TurnOnOption(child);
		}
	}
}
const QString *CurrentSubRow = nullptr;

[[nodiscard]] bool Current(rpl::producer<bool> value) {
	auto result = false;
	auto lifetime = rpl::lifetime();
	std::move(value).start(
		[&](bool now) { result = now; },
		[](auto&&) {},
		[] {},
		lifetime);
	return result;
}

[[nodiscard]] rpl::producer<bool> OptionOnValue(const char id[]) {
	const auto option = &base::options::details::Lookup(id);
	return rpl::single(
		rpl::empty
	) | rpl::then(
		option->changes()
	) | rpl::map([=] {
		return v::match(option->value(), [](bool value) {
			return value;
		}, [](int value) {
			return (value != 0);
		}, [](const QString &value) {
			return !value.isEmpty();
		});
	});
}

[[nodiscard]] rpl::producer<bool> RequirementValue(
		not_null<::Main::Session*> session,
		const Requirement &requirement) {
	auto value = requirement.value
		? requirement.value(session)
		: OptionOnValue(requirement.id);
	return std::move(value) | rpl::map([off = requirement.off](bool on) {
		return (on != off);
	});
}

[[nodiscard]] rpl::producer<bool> ShownValue(
		not_null<::Main::Session*> session,
		const QString &id) {
	const auto i = Parents().find(id);
	if (i == end(Parents())) {
		return rpl::single(true);
	}
	const auto sub = SubRows().contains(id);
	auto list = std::vector<rpl::producer<bool>>();
	for (const auto &requirement : i->second.list) {
		if (!sub) {
			list.push_back(RequirementValue(session, requirement));
		}
		list.push_back(ShownValue(
			session,
			QString::fromLatin1(requirement.id)));
	}
	return rpl::combine(
		std::move(list)
	) | rpl::map([](const std::vector<bool> &values) {
		return ranges::all_of(values, [](bool value) { return value; });
	}) | rpl::distinct_until_changed();
}

[[nodiscard]] const Requirement *HiddenBy(
		not_null<::Main::Session*> session,
		const QString &id) {
	const auto i = Parents().find(id);
	if (i == end(Parents())) {
		return nullptr;
	}
	const auto sub = SubRows().contains(id);
	for (const auto &requirement : i->second.list) {
		const auto parent = QString::fromLatin1(requirement.id);
		if (const auto above = HiddenBy(session, parent)) {
			return above;
		} else if (!sub && !Current(RequirementValue(session, requirement))) {
			return &requirement;
		}
	}
	return nullptr;
}

[[nodiscard]] rpl::producer<bool> EnabledValue(const QString &id) {
	auto list = std::vector<rpl::producer<bool>>();
	for (auto current = id; SubRows().contains(current);) {
		const auto i = Parents().find(current);
		if (i == end(Parents()) || i->second.list.empty()) {
			break;
		}
		const auto parent = i->second.list.front().id;
		list.push_back(OptionOnValue(parent));
		current = QString::fromLatin1(parent);
	}
	if (list.empty()) {
		return rpl::single(true);
	}
	return rpl::combine(
		std::move(list)
	) | rpl::map([](const std::vector<bool> &values) {
		return ranges::all_of(values, [](bool value) { return value; });
	}) | rpl::distinct_until_changed();
}

void BlockClicksWhenDisabled(not_null<Ui::AbstractButton*> button) {
	if (!CurrentSubRow) {
		return;
	}
	base::install_event_filter(button, [=](not_null<QEvent*> e) {
		if (!button->isDisabled()) {
			return base::EventFilterResult::Continue;
		}
		switch (e->type()) {
		case QEvent::MouseButtonPress:
		case QEvent::MouseButtonRelease:
		case QEvent::MouseButtonDblClick:
			return (static_cast<QMouseEvent*>(e.get())->button()
				== Qt::RightButton)
				? base::EventFilterResult::Continue
				: base::EventFilterResult::Cancel;
		case QEvent::KeyPress:
		case QEvent::KeyRelease:
			switch (static_cast<QKeyEvent*>(e.get())->key()) {
			case Qt::Key_Space:
			case Qt::Key_Return:
			case Qt::Key_Enter:
				return base::EventFilterResult::Cancel;
			}
			break;
		}
		return base::EventFilterResult::Continue;
	});
}

void ApplySubRow(
		not_null<Ui::RpWidget*> owner,
		Fn<void(std::optional<QColor>)> apply) {
	if (!CurrentSubRow) {
		return;
	}
	rpl::combine(
		EnabledValue(*CurrentSubRow),
		rpl::single(rpl::empty) | rpl::then(style::PaletteChanged())
	) | rpl::on_next([=](bool enabled, rpl::empty_value) {
		apply(enabled
			? std::optional<QColor>()
			: std::make_optional(st::windowSubTextFg->c));
	}, owner->lifetime());
}

[[nodiscard]] std::optional<QColor> AboutColor(std::optional<QColor> color) {
	return color
		? std::make_optional(anim::with_alpha(*color, 0.5))
		: std::nullopt;
}

void AddAncestors(base::flat_set<QString> &ids, const QString &id) {
	const auto i = Parents().find(id);
	if (i == end(Parents())) {
		return;
	}
	for (const auto &requirement : i->second.list) {
		const auto parent = QString::fromLatin1(requirement.id);
		if (ids.emplace(parent).second) {
			AddAncestors(ids, parent);
		}
	}
}

void RedirectHighlight(
		not_null<Window::SessionController*> controller,
		const QString &id,
		const QString &name) {
	if (controller->highlightControlId() != id) {
		return;
	}
	const auto requirement = HiddenBy(&controller->session(), id);
	if (!requirement) {
		return;
	}
	const auto &option = base::options::details::Lookup(requirement->id);
	controller->setHighlightControlId(option.id());
	controller->showToast(::Tele::Lower(requirement->off
		? u"Turn off \"%1\" to see \"%2\"."_q
		: u"Turn on \"%1\" to see \"%2\"."_q).arg(
			::Tele::Lower(option.name()),
			name));
}

void WithParent(
		SectionBuilder &builder,
		const QString &id,
		const QString &name,
		Parent parent,
		FnMut<void()> add,
		const QString &owner = QString()) {
	if (parent.list.empty()) {
		add();
		return;
	}
	const auto &first = parent.list.front();
	const auto sub = CurrentGroup
		&& (parent.list.size() == 1)
		&& !first.off
		&& !first.value
		&& (CurrentGroup->id == QString::fromLatin1(first.id));
	Parents()[id] = std::move(parent);
	if (sub) {
		SubRows().emplace(id);
	}
	if (!Shown(owner.isEmpty() ? id : owner)) {
		return;
	}
	if (const auto controller = builder.controller()) {
		RedirectHighlight(controller, id, name);
	}
	if (sub) {
		const auto outer = std::exchange(CurrentSubRow, &id);
		add();
		CurrentSubRow = outer;
	} else {
		builder.scope(std::move(add), ShownValue(builder.session(), id));
	}
}

[[nodiscard]] Requirement GhostSwitches() {
	return Requirement(::Tele::kOptionGhost, [](
			not_null<::Main::Session*> session) {
		return rpl::combine(
			::Tele::GhostValue(),
			::Tele::GhostChatsCountValue(
				session,
				::Tele::GhostOverride::Always)
		) | rpl::map([](bool ghost, int always) {
			return ghost || (always > 0);
		});
	});
}

struct OptionRow {
	object_ptr<Ui::RpWidget> widget;
	not_null<Button*> button;
	Ui::FlatLabel *title = nullptr;
	Ui::FlatLabel *about = nullptr;
};

[[nodiscard]] OptionRow CreateOptionRow(
		not_null<QWidget*> parent,
		const QString &name,
		const QString &description) {
	if (description.isEmpty()) {
		auto result = object_ptr<Button>(
			parent,
			rpl::single(name),
			st::settingsButtonNoIcon);
		const auto button = result.data();
		return { std::move(result), button };
	}
	auto result = object_ptr<Ui::VerticalLayout>(parent);
	const auto raw = result.data();
	const auto button = Ui::CreateChild<Button>(
		raw,
		rpl::single(QString()),
		st::settingsButtonNoIcon);
	const auto title = raw->add(
		object_ptr<Ui::FlatLabel>(
			raw,
			name,
			st::settingsExperimentalTitle),
		st::settingsExperimentalTitlePadding);
	const auto about = raw->add(
		object_ptr<Ui::FlatLabel>(
			raw,
			description,
			st::settingsExperimentalAbout),
		st::settingsExperimentalAboutPadding);
	title->setAttribute(Qt::WA_TransparentForMouseEvents);
	about->setAttribute(Qt::WA_TransparentForMouseEvents);
	raw->sizeValue(
	) | rpl::on_next([=](QSize size) {
		button->resize(size);
	}, button->lifetime());
	button->show();
	return { std::move(result), button, title, about };
}

[[nodiscard]] Fn<void()> OptionRestarter(
		not_null<Ui::RpWidget*> owner,
		not_null<Window::SessionController*> controller,
		base::options::toggle &option) {
	if (!option.restartRequired()) {
		return nullptr;
	}
	const auto restarter = owner->lifetime().make_state<base::Timer>([=] {
		controller->show(Ui::MakeConfirmBox({
			.text = tr::lng_settings_need_restart(),
			.confirmed = [] { Core::Restart(); },
			.confirmText = tr::lng_settings_restart_now(),
			.cancelText = tr::lng_settings_restart_later(),
		}));
	});
	return [=] {
		restarter->callOnce(st::settingsButtonNoIcon.toggle.duration);
	};
}

void AddOptionToggleRow(
		SectionBuilder &builder,
		base::options::toggle &option,
		QStringList keywords) {
	if (!Shown(option.id())) {
		return;
	}
	const auto name = ::Tele::Lower(option.name());
	const auto description = ::Tele::Lower(option.description());
	builder.add([&](const WidgetContext &ctx) {
		const auto controller = ctx.controller;
		auto row = CreateOptionRow(ctx.container, name, description);
		const auto button = row.button;
		const auto title = row.title;
		const auto about = row.about;
		button->toggleOn(rpl::single(
			rpl::empty
		) | rpl::then(
			option.changes()
		) | rpl::map([&option] {
			return option.value();
		}));

		const auto restart = OptionRestarter(button, controller, option);
		button->toggledChanges(
		) | rpl::filter([&option](bool toggled) {
			return (toggled != option.value());
		}) | rpl::on_next([=, &option](bool toggled) {
			option.set(toggled);
			if (restart) {
				restart();
			}
		}, button->lifetime());
		BlockClicksWhenDisabled(button);
		ApplySubRow(button, [=](std::optional<QColor> color) {
			button->setDisabled(color.has_value());
			button->setColorOverride(color);
			if (title) {
				title->setTextColorOverride(color);
			}
			if (about) {
				about->setTextColorOverride(AboutColor(color));
			}
		});
		SetupLink(button, option.id());
		return SectionBuilder::WidgetToAdd{
			.widget = std::move(row.widget),
			.align = style::al_justify,
		};
	}, [&] {
		keywords.push_back(description);
		keywords.push_back(option.name());
		return SearchEntry{
			.id = option.id(),
			.title = name,
			.keywords = std::move(keywords),
		};
	});
}

struct GroupState {
	GroupState()
	: toggle(st::settingsButtonNoIcon.toggle, false, [this] {
		if (check) {
			check->update();
		}
	}) {
	}

	QPointer<Ui::RpWidget> check;
	QPointer<Ui::RpWidget> arrow;
	QPointer<Ui::SlideWrap<Ui::VerticalLayout>> wrap;
	Ui::ToggleView toggle;
	Ui::Animations::Simple animation;
	rpl::variable<QString> counter;
};

[[nodiscard]] std::shared_ptr<GroupState> AddOptionGroupRow(
		SectionBuilder &builder,
		base::options::toggle &option,
		QStringList keywords) {
	const auto name = ::Tele::Lower(option.name());
	const auto description = ::Tele::Lower(option.description());
	auto result = std::shared_ptr<GroupState>();
	builder.add([&](const WidgetContext &ctx) {
		const auto controller = ctx.controller;
		const auto state = std::make_shared<GroupState>();
		result = state;
		const auto &st = st::settingsButtonNoIcon;
		const auto right = st::rightsButtonToggleWidth
			+ st::permissionsExpandIcon.width()
			+ st::rightsButtonArrowSkip;
		auto text = state->counter.value(
		) | rpl::map([=](const QString &counter) {
			auto result = TextWithEntities::Simple(name);
			if (!counter.isEmpty()) {
				result.append(tr::bold(u"  "_q + counter));
			}
			return result;
		});
		auto widget = object_ptr<Ui::RpWidget>(nullptr);
		auto button = (Button*)nullptr;
		auto title = (Ui::FlatLabel*)nullptr;
		auto about = (Ui::FlatLabel*)nullptr;
		if (description.isEmpty()) {
			auto owned = object_ptr<Button>(
				ctx.container,
				std::move(text),
				st);
			button = owned.data();
			button->setPaddingOverride({
				st.padding.left(),
				st.padding.top(),
				right,
				st.padding.bottom(),
			});
			widget = std::move(owned);
		} else {
			auto owned = object_ptr<Ui::VerticalLayout>(ctx.container);
			const auto raw = owned.data();
			button = Ui::CreateChild<Button>(
				raw,
				rpl::single(QString()),
				st);
			const auto &padding = st::settingsExperimentalTitlePadding;
			title = raw->add(
				object_ptr<Ui::FlatLabel>(
					raw,
					std::move(text),
					st::settingsExperimentalTitle),
				{ padding.left(), padding.top(), right, padding.bottom() });
			about = raw->add(
				object_ptr<Ui::FlatLabel>(
					raw,
					description,
					st::settingsExperimentalAbout),
				st::settingsExperimentalAboutPadding);
			title->setAttribute(Qt::WA_TransparentForMouseEvents);
			about->setAttribute(Qt::WA_TransparentForMouseEvents);
			raw->sizeValue(
			) | rpl::on_next([=](QSize size) {
				button->resize(size);
			}, button->lifetime());
			button->show();
			widget = std::move(owned);
		}
		const auto root = widget.data();
		root->lifetime().add([state] {});

		const auto arrow = Ui::CreateChild<Ui::RpWidget>(root);
		state->arrow = arrow;
		arrow->resize(st::permissionsExpandIcon.size());
		arrow->setAttribute(Qt::WA_TransparentForMouseEvents);
		arrow->paintRequest(
		) | rpl::on_next([=] {
			auto p = QPainter(arrow);
			const auto &icon = st::permissionsExpandIcon;
			const auto wrap = state->wrap.data();
			const auto progress = state->animation.value(
				(wrap && wrap->toggled()) ? 1. : 0.);
			auto hq = std::optional<PainterHighQualityEnabler>();
			if (progress > 0.) {
				const auto center = QPointF(
					icon.width() / 2.,
					icon.height() / 2.);
				hq.emplace(p);
				p.translate(center);
				p.rotate(progress * 180.);
				p.translate(-center);
			}
			icon.paint(p, 0, 0, arrow->width());
		}, arrow->lifetime());

		const auto toggleButton = Ui::CreateChild<Button>(
			root,
			nullptr,
			st);
		const auto check = Ui::CreateChild<Ui::RpWidget>(toggleButton);
		state->check = check;
		check->resize(state->toggle.getSize());
		check->setAttribute(Qt::WA_TransparentForMouseEvents);
		check->paintRequest(
		) | rpl::on_next([=] {
			auto p = QPainter(check);
			state->toggle.paint(p, 0, 0, check->width());
		}, check->lifetime());
		const auto separator = Ui::CreateChild<Ui::RpWidget>(root);
		separator->paintRequest(
		) | rpl::on_next([=] {
			auto p = QPainter(separator);
			p.fillRect(
				separator->rect(),
				st::settingsButtonNoIcon.textBgOver);
		}, separator->lifetime());

		const auto reposition = [=] {
			const auto &st = st::settingsButtonNoIcon;
			const auto width = root->width();
			const auto height = root->height();
			const auto toggleWidth = st::rightsButtonToggleWidth;
			toggleButton->setGeometry(
				width - toggleWidth,
				0,
				toggleWidth,
				height);
			check->moveToRight(
				st.toggleSkip,
				(height - check->height()) / 2);
			const auto line = 2 * st.toggle.border + st.toggle.diameter;
			separator->setGeometry(
				toggleButton->x() - st::lineWidth,
				(height - line) / 2,
				st::lineWidth,
				line);
			const auto skip = st::rightsButtonArrowSkip;
			const auto limit = toggleButton->x() - skip - arrow->width();
			if (title) {
				const auto font = st::settingsExperimentalTitle.style.font;
				arrow->moveToLeft(
					std::min(
						title->x() + title->textMaxWidth() + skip,
						limit),
					title->y() + (font->height - arrow->height()) / 2);
			} else {
				arrow->moveToLeft(
					std::min(
						st.padding.left() + button->fullTextWidth() + skip,
						limit),
					(height - arrow->height()) / 2);
			}
		};
		auto titleMoves = title
			? rpl::producer<>(title->geometryValue() | rpl::to_empty)
			: rpl::producer<>(rpl::never<>());
		rpl::merge(
			root->sizeValue() | rpl::to_empty,
			state->counter.changes() | rpl::to_empty,
			std::move(titleMoves)
		) | rpl::on_next([=] {
			reposition();
		}, root->lifetime());

		rpl::single(
			rpl::empty
		) | rpl::then(
			option.changes()
		) | rpl::on_next([=, &option] {
			state->toggle.setChecked(option.value(), anim::type::normal);
		}, toggleButton->lifetime());
		state->toggle.finishAnimating();

		const auto restart = OptionRestarter(root, controller, option);
		toggleButton->setClickedCallback([=, &option] {
			if (option.value()) {
				option.set(false);
			} else {
				TurnOnOption(option.id().toUtf8().constData());
			}
			if (restart) {
				restart();
			}
		});
		button->setClickedCallback([=] {
			if (const auto wrap = state->wrap.data()) {
				wrap->toggle(!wrap->toggled(), anim::type::normal);
			}
		});
		BlockClicksWhenDisabled(toggleButton);
		ApplySubRow(root, [=](std::optional<QColor> color) {
			toggleButton->setDisabled(color.has_value());
			if (title) {
				title->setTextColorOverride(color);
			} else {
				button->setColorOverride(color);
			}
			if (about) {
				about->setTextColorOverride(AboutColor(color));
			}
		});
		SetupLink(button, option.id());
		SetupLink(toggleButton, option.id());
		return SectionBuilder::WidgetToAdd{
			.widget = std::move(widget),
			.align = style::al_justify,
		};
	}, [&] {
		keywords.push_back(description);
		keywords.push_back(option.name());
		return SearchEntry{
			.id = option.id(),
			.title = name,
			.keywords = std::move(keywords),
		};
	});
	return result;
}

void SetupGroup(
		SectionBuilder &builder,
		const std::shared_ptr<GroupState> &state,
		not_null<Ui::SlideWrap<Ui::VerticalLayout>*> wrap,
		const QString &id,
		const std::vector<const char*> &toggles) {
	state->wrap = wrap.get();
	const auto &padding = st::settingsButtonNoIcon.padding;
	wrap->entity()->add(
		object_ptr<Ui::PlainShadow>(wrap->entity()),
		QMargins(padding.left(), 0, padding.right(), 0));
	if (!toggles.empty()) {
		auto values = std::vector<rpl::producer<bool>>();
		for (const auto toggle : toggles) {
			values.push_back(OptionOnValue(toggle));
		}
		const auto total = int(toggles.size());
		state->counter = rpl::combine(
			std::move(values)
		) | rpl::map([=](const std::vector<bool> &values) {
			const auto on = ranges::count(values, true);
			return u"%1/%2"_q.arg(on).arg(total);
		});
	}
	auto expand = (Picked != nullptr);
	if (const auto controller = builder.controller(); !expand) {
		const auto highlight = controller
			? controller->highlightControlId()
			: QString();
		if (!highlight.isEmpty() && highlight != id) {
			auto ancestors = base::flat_set<QString>();
			AddAncestors(ancestors, highlight);
			expand = ancestors.contains(id);
		}
	}
	wrap->toggle(expand, anim::type::instant);
	wrap->toggledValue(
	) | rpl::skip(1) | rpl::on_next([=](bool toggled) {
		const auto raw = state.get();
		raw->animation.start(
			[=] {
				if (const auto arrow = raw->arrow.data()) {
					arrow->update();
				}
			},
			toggled ? 0. : 1.,
			toggled ? 1. : 0.,
			st::slideWrapDuration);
	}, wrap->lifetime());
}

void AddOptionGroup(
		SectionBuilder &builder,
		base::options::toggle &option,
		QStringList keywords,
		FnMut<void()> children) {
	if (!Shown(option.id())) {
		return;
	}
	const auto state = AddOptionGroupRow(builder, option, std::move(keywords));
	auto group = OpenGroup{ .id = option.id() };
	const auto outer = std::exchange(CurrentGroup, &group);
	auto wrap = (Ui::SlideWrap<Ui::VerticalLayout>*)nullptr;
	builder.scope(std::move(children), nullptr, [&](
			SectionBuilder::ToggledScopePtr scope) {
		wrap = scope;
	});
	CurrentGroup = outer;
	GroupChildren()[option.id()] = group.toggles;
	if (state && wrap) {
		SetupGroup(builder, state, wrap, option.id(), group.toggles);
	}
}

void AddOptionToggle(
		SectionBuilder &builder,
		const char id[],
		QStringList keywords = {},
		Parent parent = {},
		FnMut<void()> children = nullptr) {
	auto &option = base::options::lookup<bool>(id);
	const auto name = ::Tele::Lower(option.name());
	WithParent(builder, option.id(), name, std::move(parent), [&] {
		if (children) {
			AddOptionGroup(
				builder,
				option,
				std::move(keywords),
				std::move(children));
		} else {
			AddOptionToggleRow(builder, option, std::move(keywords));
		}
	});
	if (CurrentGroup && SubRows().contains(option.id())) {
		CurrentGroup->toggles.push_back(id);
	}
}

void AddAbout(
		SectionBuilder &builder,
		const QString &owner,
		const QString &text) {
	if (!Shown(owner)) {
		return;
	}
	builder.add([&](const WidgetContext &ctx) {
		auto label = object_ptr<Ui::FlatLabel>(
			ctx.container,
			text,
			st::settingsExperimentalAbout);
		const auto raw = label.data();
		ApplySubRow(raw, [=](std::optional<QColor> color) {
			raw->setTextColorOverride(AboutColor(color));
		});
		return SectionBuilder::WidgetToAdd{
			.widget = std::move(label),
			.margin = st::settingsExperimentalAboutPadding,
		};
	}, nullptr);
}

void AddGroupTitle(SectionBuilder &builder, const QString &title) {
	if (Picked) {
		return;
	}
	builder.addSubsectionTitle(rpl::single(::Tele::Lower(title)));
}

void AddGroupDivider(SectionBuilder &builder) {
	if (Picked) {
		return;
	}
	builder.addSkip();
	builder.addDivider();
	builder.addSkip();
}

[[nodiscard]] not_null<Button*> AddResultButton(
		not_null<Ui::VerticalLayout*> list,
		const QString &title,
		const QString &subtitle,
		const style::icon *icon) {
	const auto &st = st::settingsSearchResult;
	const auto button = list->add(CreateButtonWithIcon(
		list,
		rpl::single(title),
		st,
		{ icon }));
	const auto details = Ui::CreateChild<Ui::FlatLabel>(
		button,
		subtitle,
		st::settingsSearchResultDetails);
	details->show();
	button->sizeValue() | rpl::on_next([=](QSize size) {
		const auto available = size.width()
			- st.padding.left()
			- st.padding.right();
		details->resizeToWidth(std::min(details->textMaxWidth(), available));
		details->moveToLeft(
			st.padding.left(),
			size.height() - st.padding.bottom() - details->height());
	}, details->lifetime());
	details->setAttribute(Qt::WA_TransparentForMouseEvents);
	return button;
}

[[nodiscard]] QString BuildText() {
	return ::Tele::Lower(
		u"Telegram Desktop %1 with tele patches, build %2."_q).arg(
			QString::fromLatin1(AppVersionStr),
			::Tele::TitleLabel());
}

[[nodiscard]] QString UpdateStatusText(const ::Tele::UpdateStatus &status) {
	using State = ::Tele::UpdateState;
	switch (status.state) {
	case State::Disabled:
		return status.error.isEmpty()
			? ::Tele::Lower(u"Local builds don't update themselves."_q)
			: ::Tele::Lower(status.error);
	case State::Idle:
		return ::Tele::Lower(u"Not checked yet."_q);
	case State::Checking:
		return ::Tele::Lower(u"Checking for updates..."_q);
	case State::Latest:
		return ::Tele::Lower(u"You have the latest build."_q);
	case State::Downloading:
		return (status.total > 0)
			? ::Tele::Lower(u"Downloading %1: %2%"_q).arg(status.tag).arg(
				status.ready * 100 / status.total)
			: ::Tele::Lower(u"Downloading %1..."_q).arg(status.tag);
	case State::Ready:
		return ::Tele::Lower(u"%1 is ready, restart to update."_q).arg(
			status.tag);
	case State::Failed:
		return ::Tele::Lower(u"Update failed: %1"_q).arg(status.error);
	}
	return QString();
}

void AddUpdates(SectionBuilder &builder) {
	AddOptionToggle(builder, ::Tele::kOptionAutoUpdate);
	AddOptionToggle(builder, ::Tele::kOptionShowChangelog);
	AddOptionToggle(builder, ::Tele::kOptionClassicUpdateButton);
	const auto id = u"tele-check-updates"_q;
	if (Shown(id)) {
		builder.add([=](const WidgetContext &ctx) {
			auto result = object_ptr<Dialogs::BottomButton>(
				ctx.container,
				::Tele::UpdateButtonText(),
				st::dialogsUpdateButton,
				st::dialogsInstallUpdate,
				st::dialogsInstallUpdateOver,
				true);
			const auto button = result.data();
			::Tele::UpdateButtonTextValue(
			) | rpl::on_next([=](const QString &text) {
				button->setText(text);
				button->setAccessibleName(text);
			}, button->lifetime());
			const auto controller = ctx.controller;
			button->setClickedCallback([=] {
				if (::Tele::UpdatesOffForLaunch()) {
					controller->showToast(
						::Tele::Lower(u"Updates are off for this launch."_q));
				} else {
					::Tele::PressUpdateButton();
				}
			});
			SetupLink(button, id);
			return SectionBuilder::WidgetToAdd{
				.widget = std::move(result),
				.margin = QMargins(0, st::settingsCheckboxesSkip, 0, 0),
				.align = style::al_justify,
			};
		}, [=] {
			return SearchEntry{
				.id = id,
				.title = ::Tele::Lower(u"Check for updates"_q),
				.keywords = {
					u"version"_q,
					u"github"_q,
					u"Check for updates"_q,
				},
			};
		});
	}
	if (Picked) {
		return;
	}
	builder.addSkip();
	if constexpr (Platform::IsMobile()) {
		builder.addDividerText(rpl::single(BuildText()));
		return;
	}
	builder.addDividerText(::Tele::UpdateStatusValue(
	) | rpl::map([](const ::Tele::UpdateStatus &status) {
		return UpdateStatusText(status) + u"\n\n"_q + BuildText();
	}));
}

void ServerBox(not_null<Ui::GenericBox*> box) {
	box->setTitle(rpl::single(::Tele::Lower(u"tele server"_q)));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(::Tele::Lower(u"Server URL"_q)),
		::Tele::ServerUrl()));
	const auto save = [=] {
		const auto url = ::Tele::NormalizeServerUrl(field->getLastText());
		if (!url) {
			field->showError();
			return;
		}
		::Tele::SetServerUrl(*url);
		box->closeBox();
	};
	field->submits(
	) | rpl::on_next([=](Qt::KeyboardModifiers) {
		save();
	}, field->lifetime());
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
	box->addLeftButton(rpl::single(::Tele::Lower(u"Reset"_q)), [=] {
		::Tele::SetServerUrl(base::options::lookup<QString>(
			::Tele::kOptionServerUrl).defaultValue());
		box->closeBox();
	});
}

void AddServer(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionServerUrl);
	const auto controller = builder.controller();
	const auto description = ::Tele::Lower(option.description());
	const auto server = AddButton(builder, {
		.id = option.id(),
		.title = rpl::single(::Tele::Lower(u"Server"_q)),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::ServerUrlValue() | rpl::map([](const QString &url) {
			return ::Tele::ServerOffForLaunch()
				? ::Tele::Lower(u"off for this launch"_q)
				: url.isEmpty()
				? ::Tele::Lower(u"off"_q)
				: url;
		}),
		.onClick = [=] {
			controller->show(Box(ServerBox));
		},
		.keywords = {
			::Tele::Lower(option.name()),
			description,
			option.name(),
			u"Server"_q,
		},
	});
	if (server) {
		SetupLink(server, option.id());
	}
	const auto refreshId = u"tele-refresh-badges"_q;
	const auto refreshTitle = ::Tele::Lower(u"Refresh now"_q);
	WithParent(builder, refreshId, refreshTitle, ::Tele::kOptionServerUrl, [&] {
		const auto refresh = AddButton(builder, {
			.id = refreshId,
			.title = rpl::single(refreshTitle),
			.st = &st::settingsButtonNoIcon,
			.onClick = [=] {
				::Tele::RefreshBadges(crl::guard(controller, [=](
						QString text) {
					if (!::Tele::ServerNoticeToastRecent()) {
						controller->showToast(text);
					}
				}));
			},
			.keywords = {
				u"verification"_q,
				u"checkmarks"_q,
				u"badges"_q,
				u"Refresh now"_q,
			},
		}, option.id());
		if (refresh) {
			SetupLink(refresh, refreshId);
		}
	}, option.id());
	const auto clear = AddButton(builder, {
		.id = u"tele-clear-badges"_q,
		.title = rpl::single(::Tele::Lower(u"Clear cached data"_q)),
		.st = &st::settingsButtonNoIcon,
		.onClick = [=] {
			::Tele::ClearBadgesCache(crl::guard(controller, [=](QString text) {
				controller->showToast(text);
			}));
		},
		.keywords = {
			u"cache"_q,
			u"badges"_q,
			u"verification"_q,
			u"Clear cached data"_q,
		},
	}, option.id());
	if (clear) {
		SetupLink(clear, u"tele-clear-badges"_q);
	}
	AddAbout(builder, option.id(), description);
}

void AddTitle(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionTitleTemplate);
	const auto controller = builder.controller();
	const auto description = ::Tele::Lower(option.description());
	const auto button = AddButton(builder, {
		.id = option.id(),
		.title = rpl::single(::Tele::Lower(option.name())),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::TitleTemplateValue(
		) | rpl::map([](const QString &text) {
			return text.isEmpty() ? ::Tele::Lower(u"off"_q) : text;
		}),
		.onClick = [=] {
			controller->show(Box(
				::Tele::TitleTemplateBox,
				&controller->window(),
				false));
		},
		.keywords = { description, option.name() },
	});
	if (button) {
		SetupLink(button, option.id());
	}
	AddAbout(builder, option.id(), description);
	const auto &windowOption = base::options::lookup<QString>(
		::Tele::kOptionWindowTitleTemplate);
	const auto windowDescription = ::Tele::Lower(windowOption.description());
	const auto windowButton = AddButton(builder, {
		.id = windowOption.id(),
		.title = rpl::single(::Tele::Lower(windowOption.name())),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::WindowTitleTemplateValue(
		) | rpl::map([](const QString &text) {
			return text.isEmpty() ? ::Tele::Lower(u"Default"_q) : text;
		}),
		.onClick = [=] {
			controller->show(Box(
				::Tele::TitleTemplateBox,
				&controller->window(),
				true));
		},
		.keywords = { windowDescription, u"taskbar"_q, windowOption.name() },
	});
	if (windowButton) {
		SetupLink(windowButton, windowOption.id());
	}
	AddAbout(builder, windowOption.id(), windowDescription);
}

void AddFileNameTemplate(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionFileNameTemplate);
	const auto controller = builder.controller();
	const auto description = ::Tele::Lower(option.description());
	const auto button = AddButton(builder, {
		.id = option.id(),
		.title = rpl::single(::Tele::Lower(option.name())),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::FileNameTemplateValue(
		) | rpl::map([](const QString &text) {
			return text.isEmpty() ? ::Tele::Lower(u"off"_q) : text;
		}),
		.onClick = [=] {
			controller->show(Box(
				::Tele::FileNameTemplateBox,
				&controller->window()));
		},
		.keywords = {
			description,
			option.name(),
			u"download"_q,
			u"save"_q,
			u"folder"_q,
			u"rename"_q,
		},
	});
	if (button) {
		SetupLink(button, option.id());
	}
	AddAbout(builder, option.id(), description);
}

[[nodiscard]] QString MenuRowId(const QString &menu) {
	return u"tele-menu-"_q + menu;
}

[[nodiscard]] QString CurrentControlId(const QString &id) {
	return (id == QString::fromLatin1(::Tele::kOptionMessageMenuLegacy))
		? MenuRowId(u"message"_q)
		: id;
}

void AddMessageMenu(SectionBuilder &builder) {
	const auto controller = builder.controller();
	if (controller) {
		const auto was = controller->highlightControlId();
		if (const auto now = CurrentControlId(was); now != was) {
			controller->setHighlightControlId(now);
		}
	}
	for (const auto kind : ::Tele::MenuKinds()) {
		if (Platform::IsMobile() && kind == ::Tele::MenuKind::Tray) {
			continue;
		}
		const auto &info = ::Tele::LookupMenu(kind);
		const auto id = MenuRowId(info.id);
		const auto button = AddButton(builder, {
			.id = id,
			.title = rpl::single(info.name()),
			.st = &st::settingsButtonNoIcon,
			.label = ::Tele::MenuLayoutCustomValue(
				kind
			) | rpl::map([](bool custom) {
				return ::Tele::Lower(custom ? u"Custom"_q : u"Default"_q);
			}),
			.onClick = [=] {
				controller->show(Box(::Tele::MenuEditorBox, kind, -1));
			},
			.keywords = ((kind == ::Tele::MenuKind::Side)
				? QStringList{
					u"main menu"_q,
					u"hamburger"_q,
					u"reorder"_q,
					u"badge"_q,
				}
				: (kind == ::Tele::MenuKind::Tray)
				? QStringList{
					u"system tray"_q,
					u"tray"_q,
					u"reorder"_q,
				}
				: QStringList{
					u"context"_q,
					u"right-click"_q,
					u"reorder"_q,
					u"submenu"_q,
				}),
		}, ::Tele::kOptionMenuLayouts);
		if (button) {
			SetupLink(button, id);
		}
	}
}

struct ButtonChoice {
	QString value;
	QString label;
	QString option;
};

[[nodiscard]] std::vector<ButtonChoice> ShowHideChoices(const QString &ask) {
	return {
		{ QString(), u"Show"_q },
		{ u"hide"_q, u"Hide"_q },
		{ u"confirm"_q, u"Ask first"_q, ask },
	};
}

void AddButtonChoice(
		SectionBuilder &builder,
		const char id[],
		QString (*get)(),
		void (*set)(const QString&),
		rpl::producer<QString> (*value)(),
		std::vector<ButtonChoice> choices,
		QStringList keywords,
		Parent parent = {}) {
	const auto &option = base::options::lookup<QString>(id);
	const auto controller = builder.controller();
	const auto restart = option.restartRequired();
	const auto name = ::Tele::Lower(option.name());
	const auto description = ::Tele::Lower(option.description());
	keywords.push_front(option.name());
	keywords.push_front(description);
	auto values = std::vector<QString>();
	auto labels = std::vector<QString>();
	auto options = std::vector<QString>();
	for (const auto &choice : choices) {
		values.push_back(choice.value);
		labels.push_back(::Tele::Lower(choice.label));
		options.push_back(::Tele::Lower(choice.option.isEmpty()
			? choice.label
			: choice.option));
	}
	WithParent(builder, option.id(), name, std::move(parent), [&] {
		const auto button = AddButton(builder, {
			.id = option.id(),
			.title = rpl::single(name),
			.st = &st::settingsButtonNoIcon,
			.label = value() | rpl::map([=](const QString &now) {
				const auto i = ranges::find(values, now);
				return labels[(i != end(values))
					? int(i - begin(values))
					: 0];
			}),
			.onClick = [=] {
				controller->show(Box([=](not_null<Ui::GenericBox*> box) {
					const auto current = ranges::find(values, get());
					SingleChoiceBox(box, {
						.title = rpl::single(name),
						.options = options,
						.initialSelection = (current != end(values))
							? int(current - begin(values))
							: 0,
						.callback = [=](int index) {
							const auto changed = (values[index] != get());
							set(values[index]);
							if (restart && changed) {
								controller->show(Ui::MakeConfirmBox({
									.text = tr::lng_settings_need_restart(),
									.confirmed = [] { Core::Restart(); },
									.confirmText = tr::lng_settings_restart_now(),
									.cancelText = tr::lng_settings_restart_later(),
								}));
							}
						},
					});
				}));
			},
			.keywords = std::move(keywords),
		});
		if (button) {
			SetupLink(button, option.id());
		}
		AddAbout(builder, option.id(), description);
	});
}

void AddDownloadCleanup(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto id = u"tele-download-folder"_q;
	const auto button = AddButton(builder, {
		.id = id,
		.title = rpl::single(::Tele::Lower(u"Download folder"_q)),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::DownloadFolderLabel(),
		.onClick = [=] {
			::Tele::ShowDownloadFolderBox(controller);
		},
		.keywords = { u"download"_q, u"path"_q, u"location"_q },
	});
	if (button) {
		SetupLink(button, id);
	}
	AddButtonChoice(
		builder,
		::Tele::kOptionDownloadsMaxAge,
		::Tele::DownloadsMaxAge,
		::Tele::SetDownloadsMaxAge,
		::Tele::DownloadsMaxAgeValue,
		{
			{ QString(), u"Never"_q },
			{ u"1"_q, u"1 day"_q },
			{ u"7"_q, u"1 week"_q },
			{ u"14"_q, u"2 weeks"_q },
			{ u"30"_q, u"1 month"_q },
			{ u"90"_q, u"3 months"_q },
		},
		{ u"cleanup"_q, u"delete"_q, u"files"_q, u"age"_q });
	AddButtonChoice(
		builder,
		::Tele::kOptionDownloadsMaxSize,
		::Tele::DownloadsMaxSize,
		::Tele::SetDownloadsMaxSize,
		::Tele::DownloadsMaxSizeValue,
		{
			{ QString(), u"No limit"_q },
			{ u"1"_q, u"1 GB"_q },
			{ u"2"_q, u"2 GB"_q },
			{ u"5"_q, u"5 GB"_q },
			{ u"10"_q, u"10 GB"_q },
			{ u"20"_q, u"20 GB"_q },
			{ u"50"_q, u"50 GB"_q },
		},
		{ u"cleanup"_q, u"delete"_q, u"disk"_q, u"space"_q, u"storage"_q });
}

void AddReactionsMenu(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionReactionsStripCount);
	const auto controller = builder.controller();
	const auto description = ::Tele::Lower(option.description());
	const auto button = AddButton(builder, {
		.id = option.id(),
		.title = rpl::single(::Tele::Lower(option.name())),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::ReactionMenuLabelValue(),
		.onClick = [=] {
			controller->show(Box(::Tele::ReactionMenuBox, controller));
		},
		.keywords = {
			description,
			u"strip"_q,
			u"order"_q,
			u"pin"_q,
			u"favorite"_q,
			u"quick"_q,
			u"context menu"_q,
			u"stories"_q,
			u"media viewer"_q,
			option.name(),
		},
	});
	if (button) {
		SetupLink(button, option.id());
	}
	AddAbout(builder, option.id(), description);
}

void AddCallButtons(SectionBuilder &builder) {
	AddButtonChoice(
		builder,
		::Tele::kOptionCallButton,
		::Tele::CallButton,
		::Tele::SetCallButton,
		::Tele::CallButtonValue,
		ShowHideChoices(u"Ask before calling"_q),
		{ u"hide"_q, u"confirm"_q, u"video"_q });
	AddButtonChoice(
		builder,
		::Tele::kOptionGroupCallButton,
		::Tele::GroupCallButton,
		::Tele::SetGroupCallButton,
		::Tele::GroupCallButtonValue,
		ShowHideChoices(u"Ask before joining"_q),
		{ u"hide"_q, u"confirm"_q, u"group call"_q, u"live stream"_q });
}

class UnknownPeerRow final : public PeerListRow {
public:
	UnknownPeerRow(not_null<PeerData*> peer, QString name)
	: PeerListRow(peer)
	, _name(std::move(name)) {
	}

	QString generateName() override {
		return _name;
	}
	QString generateShortName() override {
		return _name;
	}

private:
	const QString _name;

};

class PickPeersController final : public ChatsListBoxController {
public:
	PickPeersController(
		not_null<Main::Session*> session,
		QString title,
		std::vector<not_null<PeerData*>> selected,
		Fn<bool(not_null<PeerData*>)> filter);

	Main::Session &session() const override;
	void rowClicked(not_null<PeerListRow*> row) override;

protected:
	void prepareViewHook() override;
	std::unique_ptr<Row> createRow(not_null<History*> history) override;

private:
	const not_null<Main::Session*> _session;
	const QString _title;
	const std::vector<not_null<PeerData*>> _selected;
	const Fn<bool(not_null<PeerData*>)> _filter;

};

PickPeersController::PickPeersController(
	not_null<Main::Session*> session,
	QString title,
	std::vector<not_null<PeerData*>> selected,
	Fn<bool(not_null<PeerData*>)> filter)
: ChatsListBoxController(session)
, _session(session)
, _title(std::move(title))
, _selected(std::move(selected))
, _filter(std::move(filter)) {
}

Main::Session &PickPeersController::session() const {
	return *_session;
}

void PickPeersController::prepareViewHook() {
	delegate()->peerListSetTitle(rpl::single(_title));
	auto loaded = std::vector<not_null<PeerData*>>();
	auto unknown = std::vector<std::unique_ptr<PeerListRow>>();
	for (const auto &peer : _selected) {
		if (peer->isMinimalLoaded()) {
			loaded.push_back(peer);
		} else {
			unknown.push_back(std::make_unique<UnknownPeerRow>(
				peer,
				(peer->isUser()
					? ::Tele::Lower(u"Unknown user"_q)
					: ::Tele::Lower(u"Unknown chat"_q))));
		}
	}
	delegate()->peerListAddSelectedPeers(loaded);
	if (!unknown.empty()) {
		auto rows = std::vector<not_null<PeerListRow*>>();
		for (const auto &row : unknown) {
			rows.push_back(row.get());
		}
		delegate()->peerListAddSelectedRows(rows);
	}
}

void PickPeersController::rowClicked(not_null<PeerListRow*> row) {
	const auto peer = row->peer();
	delegate()->peerListSetRowChecked(row, !row->checked());
	if (const auto channel = peer->asChannel()) {
		if (!channel->membersCountKnown()) {
			channel->updateFull();
		}
	}
}

auto PickPeersController::createRow(not_null<History*> history)
-> std::unique_ptr<Row> {
	const auto peer = history->peer;
	if (peer->isSelf()
		|| peer->isRepliesChat()
		|| peer->isVerifyCodes()
		|| !_filter(peer)) {
		return nullptr;
	}
	auto result = std::make_unique<Row>(history);
	if (const auto chat = peer->asChat()) {
		if (chat->count > 0) {
			result->setCustomStatus(tr::lng_chat_status_members(
				tr::now,
				lt_count_decimal,
				chat->count));
		}
	} else if (const auto channel = peer->asChannel()) {
		if (channel->membersCountKnown() && channel->membersCount() > 0) {
			result->setCustomStatus(channel->isBroadcast()
				? tr::lng_chat_status_subscribers(
					tr::now,
					lt_count_decimal,
					channel->membersCount())
				: tr::lng_chat_status_members(
					tr::now,
					lt_count_decimal,
					channel->membersCount()));
		}
	}
	return result;
}

void ShowPickPeersBox(
		not_null<Window::SessionController*> window,
		QString title,
		std::vector<not_null<PeerData*>> selected,
		Fn<bool(not_null<PeerData*>)> filter,
		Fn<void(std::vector<not_null<PeerData*>>)> save) {
	auto controller = std::make_unique<PickPeersController>(
		&window->session(),
		std::move(title),
		std::move(selected),
		std::move(filter));
	auto initBox = [=](not_null<PeerListBox*> box) {
		box->addButton(tr::lng_settings_save(), [=] {
			save(box->collectSelectedRows());
			box->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] {
			box->closeBox();
		});
	};
	window->show(
		Box<PeerListBox>(std::move(controller), std::move(initBox)));
}

void ShowIgnoredBox(not_null<Window::SessionController*> window) {
	const auto session = &window->session();
	auto selected = std::vector<not_null<PeerData*>>();
	for (const auto &id : ::Tele::IgnoredUsers(session)) {
		selected.push_back(session->data().user(id));
	}
	ShowPickPeersBox(
		window,
		::Tele::Lower(u"Ignored users"_q),
		std::move(selected),
		[](not_null<PeerData*> peer) {
			return peer->isUser() && !peer->isServiceUser();
		},
		[=](std::vector<not_null<PeerData*>> peers) {
			::Tele::SetIgnoredUsers(session, peers);
		});
}

void AddIgnoredUsers(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionIgnoredUsers);
	const auto controller = builder.controller();
	const auto description = ::Tele::Lower(option.description());
	const auto button = AddButton(builder, {
		.id = u"tele-ignored-users"_q,
		.title = rpl::single(::Tele::Lower(u"Ignored users"_q)),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::IgnoredCountValue(
			builder.session()
		) | rpl::map([](int count) {
			return count
				? QString::number(count)
				: ::Tele::Lower(u"none"_q);
		}),
		.onClick = [=] {
			ShowIgnoredBox(controller);
		},
		.keywords = { description, u"Ignored users"_q },
	});
	if (button) {
		SetupLink(button, u"tele-ignored-users"_q);
	}
	AddAbout(builder, u"tele-ignored-users"_q, description);
}

void AddHiddenWords(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto button = AddButton(builder, {
		.id = u"tele-hidden-words"_q,
		.title = rpl::single(::Tele::Lower(u"Hidden words"_q)),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::HiddenWordsCountValue(
		) | rpl::map([](int count) {
			return count
				? QString::number(count)
				: ::Tele::Lower(u"none"_q);
		}),
		.onClick = [=] {
			controller->show(Box(::Tele::HiddenWordsBox, nullptr));
		},
		.keywords = {
			u"keywords"_q,
			u"regex"_q,
			u"filter"_q,
			u"Hidden words"_q,
		},
	});
	if (button) {
		SetupLink(button, u"tele-hidden-words"_q);
	}
}

void ShowOnlineNotifyBox(not_null<Window::SessionController*> window) {
	const auto session = &window->session();
	auto selected = std::vector<not_null<PeerData*>>();
	for (const auto &id : ::Tele::OnlineWatched(session)) {
		selected.push_back(session->data().user(id));
	}
	ShowPickPeersBox(
		window,
		::Tele::Lower(u"Online notifications"_q),
		std::move(selected),
		[](not_null<PeerData*> peer) {
			const auto user = peer->asUser();
			return user && !user->isBot() && !user->isServiceUser();
		},
		[=](std::vector<not_null<PeerData*>> peers) {
			::Tele::SetOnlineWatched(session, peers);
		});
}

void AddOnlineNotify(SectionBuilder &builder) {
	AddOptionToggle(
		builder,
		::Tele::kOptionOnlineNotify,
		{ u"presence"_q, u"status"_q, u"watch"_q });
	const auto controller = builder.controller();
	const auto id = u"tele-online-notify-people"_q;
	const auto name = ::Tele::Lower(u"Online notifications"_q);
	WithParent(builder, id, name, ::Tele::kOptionOnlineNotify, [&] {
		const auto button = AddButton(builder, {
			.id = id,
			.title = rpl::single(name),
			.st = &st::settingsButtonNoIcon,
			.label = ::Tele::OnlineWatchedCountValue(
				builder.session()
			) | rpl::map([](int count) {
				return count
					? QString::number(count)
					: ::Tele::Lower(u"none"_q);
			}),
			.onClick = [=] {
				ShowOnlineNotifyBox(controller);
			},
			.keywords = {
				u"presence"_q,
				u"status"_q,
				u"watch"_q,
				u"Online notifications"_q,
			},
		});
		if (button) {
			SetupLink(button, id);
		}
	});
}

class GhostChatRow final : public PeerListRowWithLink {
public:
	explicit GhostChatRow(not_null<PeerData*> peer)
	: PeerListRowWithLink(peer) {
	}

	QString generateName() override {
		return peer()->isMinimalLoaded()
			? PeerListRowWithLink::generateName()
			: ::Tele::Lower(u"Unknown chat"_q);
	}

};

void ShowGhostChatsBox(
		not_null<Window::SessionController*> window,
		::Tele::GhostOverride mode) {
	const auto session = &window->session();
	ShowPickPeersBox(
		window,
		((mode == ::Tele::GhostOverride::Always)
			? ::Tele::Lower(u"Always ghost in"_q)
			: ::Tele::Lower(u"Never ghost in"_q)),
		::Tele::GhostChatPeers(session, mode),
		[](not_null<PeerData*>) { return true; },
		[=](std::vector<not_null<PeerData*>> peers) {
			::Tele::SetChatsGhostOverride(session, mode, peers);
		});
}

void AddGhostPreview(SectionBuilder &builder) {
	if (Picked) {
		return;
	}
	builder.add([](const WidgetContext &ctx) {
		return SectionBuilder::WidgetToAdd{
			.widget = ::Tele::CreateGhostPreview(
				ctx.container,
				ctx.controller),
			.align = style::al_justify,
		};
	});
}

void AddGhostChats(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionGhostChats);
	const auto controller = builder.controller();
	const auto description = ::Tele::Lower(option.description());
	const auto add = [&](
			const QString &id,
			const QString &title,
			::Tele::GhostOverride mode,
			Parent parent) {
		const auto name = ::Tele::Lower(title);
		WithParent(builder, id, name, std::move(parent), [&] {
			const auto button = AddButton(builder, {
				.id = id,
				.title = rpl::single(name),
				.st = &st::settingsButtonNoIcon,
				.label = ::Tele::GhostChatsCountValue(
					builder.session(),
					mode
				) | rpl::map([](int count) {
					return count
						? QString::number(count)
						: ::Tele::Lower(u"none"_q);
				}),
				.onClick = [=] {
					ShowGhostChatsBox(controller, mode);
				},
				.keywords = { description, title },
			}, option.id());
			if (button) {
				SetupLink(button, id);
			}
		}, option.id());
	};
	add(
		option.id(),
		u"Always ghost in"_q,
		::Tele::GhostOverride::Always,
		{});
	add(
		option.id() + u"-never"_q,
		u"Never ghost in"_q,
		::Tele::GhostOverride::Never,
		::Tele::kOptionGhost);
	AddAbout(builder, option.id(), description);
}

void AddLocalDrafts(SectionBuilder &builder) {
	AddOptionToggle(
		builder,
		::Tele::kOptionLocalDrafts,
		{ u"cloud"_q, u"sync"_q });
	const auto controller = builder.controller();
	const auto session = builder.session();
	const auto id = u"tele-clear-cloud-drafts"_q;
	const auto title = ::Tele::Lower(u"Clear drafts in the cloud"_q);
	const auto owner = QString::fromLatin1(::Tele::kOptionLocalDrafts);
	WithParent(builder, id, title, ::Tele::kOptionLocalDrafts, [&] {
		const auto button = AddButton(builder, {
			.id = id,
			.title = rpl::single(title),
			.st = &st::settingsButtonNoIcon,
			.onClick = [=] {
				controller->show(Ui::MakeConfirmBox({
					.text = ::Tele::Lower(u"Delete all drafts saved in the "
						"cloud? Other devices lose them, drafts on this "
						"device are kept."_q),
					.confirmed = [=](Fn<void()> close) {
						::Tele::ClearCloudDrafts(session, crl::guard(
								controller,
								[=](QString text) {
							controller->showToast(text);
						}));
						close();
					},
					.confirmText = ::Tele::Lower(u"Clear"_q),
					.confirmStyle = &st::attentionBoxButton,
				}));
			},
			.keywords = {
				u"cloud"_q,
				u"drafts"_q,
				u"delete"_q,
				u"Clear drafts in the cloud"_q,
			},
		}, owner);
		if (button) {
			SetupLink(button, id);
			::Tele::LocalDraftsValue(
			) | rpl::skip(1) | rpl::filter([](bool on) {
				return on;
			}) | rpl::on_next([] {
				::Tele::PersistLocalDrafts();
			}, button->lifetime());
		}
	}, owner);
}

class ChatBackgroundsController final : public PeerListController {
public:
	explicit ChatBackgroundsController(
		not_null<Window::SessionController*> window);

	Main::Session &session() const override;
	void prepare() override;
	void rowClicked(not_null<PeerListRow*> row) override;
	void rowRightActionClicked(not_null<PeerListRow*> row) override;

private:
	void refreshRows();

	const not_null<Window::SessionController*> _window;

};

ChatBackgroundsController::ChatBackgroundsController(
	not_null<Window::SessionController*> window)
: _window(window) {
}

Main::Session &ChatBackgroundsController::session() const {
	return _window->session();
}

void ChatBackgroundsController::prepare() {
	delegate()->peerListSetTitle(
		rpl::single(::Tele::Lower(u"Chat backgrounds"_q)));
	::Tele::ChatBackgroundsChanges(
	) | rpl::on_next([=] {
		refreshRows();
	}, lifetime());
	refreshRows();
}

void ChatBackgroundsController::refreshRows() {
	const auto chats = ::Tele::ChatBackgrounds(&session());
	auto keep = base::flat_set<PeerListRowId>();
	for (const auto &chat : chats) {
		keep.emplace(chat.id.value);
	}
	for (auto i = delegate()->peerListFullRowsCount(); i != 0;) {
		const auto row = delegate()->peerListRowAt(--i);
		if (!keep.contains(row->id())) {
			delegate()->peerListRemoveRow(row);
		}
	}
	for (const auto &chat : chats) {
		auto row = delegate()->peerListFindRow(chat.id.value);
		if (!row) {
			auto created = std::make_unique<GhostChatRow>(
				session().data().peer(chat.id));
			created->setActionLink(::Tele::Lower(u"Reset"_q));
			row = created.get();
			delegate()->peerListAppendRow(std::move(created));
		}
		row->setCustomStatus(chat.none
			? ::Tele::Lower(u"My default background"_q)
			: ::Tele::Lower(u"Chosen background"_q));
	}
	setDescriptionText(chats.empty()
		? ::Tele::Lower(u"No chats yet. Pick Background for me in a chat's "
			"menu."_q)
		: QString());
	delegate()->peerListRefreshRows();
}

void ChatBackgroundsController::rowClicked(not_null<PeerListRow*> row) {
	const auto peer = row->peer();
	if (!peer->isMinimalLoaded()) {
		return;
	}
	const auto window = _window;
	crl::on_main(window, [=] {
		window->showPeerHistory(peer);
	});
}

void ChatBackgroundsController::rowRightActionClicked(
		not_null<PeerListRow*> row) {
	const auto peer = row->peer();
	crl::on_main(_window, [=] {
		::Tele::ResetChatBackground(peer);
	});
}

void ShowChatBackgroundsBox(not_null<Window::SessionController*> window) {
	auto initBox = [=](not_null<PeerListBox*> box) {
		box->addButton(tr::lng_close(), [=] {
			box->closeBox();
		});
	};
	window->show(Box<PeerListBox>(
		std::make_unique<ChatBackgroundsController>(window),
		std::move(initBox)));
}

void AddChatBackgrounds(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionChatBackgrounds);
	const auto controller = builder.controller();
	const auto description = ::Tele::Lower(option.description());
	const auto button = AddButton(builder, {
		.id = option.id(),
		.title = rpl::single(::Tele::Lower(option.name())),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::ChatBackgroundsCountValue(
			builder.session()
		) | rpl::map([](int count) {
			return count
				? QString::number(count)
				: ::Tele::Lower(u"none"_q);
		}),
		.onClick = [=] {
			ShowChatBackgroundsBox(controller);
		},
		.keywords = { description, option.name() },
	});
	if (button) {
		SetupLink(button, option.id());
	}
	AddAbout(builder, option.id(), description);
}

class UsernameAliasRow final : public PeerListRowWithLink {
public:
	UsernameAliasRow(
		not_null<PeerData*> peer,
		PeerListRowId id,
		const QString &alias)
	: PeerListRowWithLink(peer, id)
	, _alias(alias) {
	}

	QString generateName() override {
		return '@' + _alias;
	}

	QString generateShortName() override {
		return generateName();
	}

	[[nodiscard]] const QString &alias() const {
		return _alias;
	}

private:
	const QString _alias;

};

class UsernameAliasesController final : public PeerListController {
public:
	explicit UsernameAliasesController(
		not_null<Window::SessionController*> window);

	Main::Session &session() const override;
	void prepare() override;
	void rowClicked(not_null<PeerListRow*> row) override;
	void rowRightActionClicked(not_null<PeerListRow*> row) override;

private:
	void refreshRows();

	const not_null<Window::SessionController*> _window;
	base::flat_map<std::pair<QString, PeerId>, PeerListRowId> _ids;

};

UsernameAliasesController::UsernameAliasesController(
	not_null<Window::SessionController*> window)
: _window(window) {
}

Main::Session &UsernameAliasesController::session() const {
	return _window->session();
}

void UsernameAliasesController::prepare() {
	delegate()->peerListSetTitle(
		rpl::single(::Tele::Lower(u"Username aliases"_q)));
	::Tele::UsernameAliasesChanges(
	) | rpl::on_next([=] {
		refreshRows();
	}, lifetime());
	refreshRows();
}

void UsernameAliasesController::refreshRows() {
	const auto aliases = ::Tele::UsernameAliases(&session());
	auto keep = base::flat_set<PeerListRowId>();
	for (const auto &entry : aliases) {
		const auto key = std::make_pair(entry.alias, entry.id);
		if (!_ids.contains(key)) {
			_ids.emplace(key, PeerListRowId(_ids.size() + 1));
		}
		keep.emplace(_ids[key]);
	}
	for (auto i = delegate()->peerListFullRowsCount(); i != 0;) {
		const auto row = delegate()->peerListRowAt(--i);
		if (!keep.contains(row->id())) {
			delegate()->peerListRemoveRow(row);
		}
	}
	for (const auto &entry : aliases) {
		const auto id = _ids[std::make_pair(entry.alias, entry.id)];
		if (delegate()->peerListFindRow(id)) {
			continue;
		}
		const auto peer = session().data().peer(entry.id);
		auto row = std::make_unique<UsernameAliasRow>(peer, id, entry.alias);
		row->setActionLink(::Tele::Lower(u"Remove"_q));
		row->setCustomStatus(peer->isMinimalLoaded()
			? peer->name()
			: ::Tele::Lower(u"Unknown chat"_q));
		delegate()->peerListAppendRow(std::move(row));
	}
	setDescriptionText(aliases.empty()
		? ::Tele::Lower(u"No aliases yet. Pick Add alias in a chat's "
			"menu."_q)
		: QString());
	delegate()->peerListRefreshRows();
}

void UsernameAliasesController::rowClicked(not_null<PeerListRow*> row) {
	const auto peer = row->peer();
	if (!peer->isMinimalLoaded()) {
		return;
	}
	const auto window = _window;
	crl::on_main(window, [=] {
		window->showPeerInfo(peer);
	});
}

void UsernameAliasesController::rowRightActionClicked(
		not_null<PeerListRow*> row) {
	const auto alias = static_cast<UsernameAliasRow*>(row.get())->alias();
	const auto session = &this->session();
	crl::on_main(_window, [=] {
		::Tele::RemoveUsernameAlias(session, alias);
	});
}

void ShowUsernameAliasesBox(not_null<Window::SessionController*> window) {
	auto initBox = [=](not_null<PeerListBox*> box) {
		box->addButton(tr::lng_close(), [=] {
			box->closeBox();
		});
	};
	window->show(Box<PeerListBox>(
		std::make_unique<UsernameAliasesController>(window),
		std::move(initBox)));
}

void AddUsernameAliases(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionUsernameAliases);
	const auto controller = builder.controller();
	const auto description = ::Tele::Lower(option.description());
	const auto button = AddButton(builder, {
		.id = option.id(),
		.title = rpl::single(::Tele::Lower(option.name())),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::UsernameAliasesCountValue(
			builder.session()
		) | rpl::map([](int count) {
			return count
				? QString::number(count)
				: ::Tele::Lower(u"none"_q);
		}),
		.onClick = [=] {
			ShowUsernameAliasesBox(controller);
		},
		.keywords = { description, u"mention"_q, option.name() },
	});
	if (button) {
		SetupLink(button, option.id());
	}
	AddAbout(builder, option.id(), description);
}

void AddSavedDrafts(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto session = builder.session();
	const auto description = ::Tele::Lower(u"Save one with Ctrl+S or a "
		"right-click on the send button."_q);
	AddButton(builder, {
		.id = u"tele-saved-drafts"_q,
		.title = rpl::single(::Tele::Lower(u"Saved drafts"_q)),
		.st = &st::settingsButtonNoIcon,
		.label = rpl::single(
			rpl::empty_value()
		) | rpl::then(
			::Tele::Drafts(session).changes()
		) | rpl::map([=] {
			const auto count = ::Tele::Drafts(session).savedCount();
			return count
				? QString::number(count)
				: ::Tele::Lower(u"none"_q);
		}),
		.onClick = [=] {
			::Tele::ShowAllDraftsBox(controller);
		},
		.keywords = {
			description,
			u"draft"_q,
			u"drafts"_q,
			u"local"_q,
			u"Saved drafts"_q,
		},
	});
	AddAbout(builder, u"tele-saved-drafts"_q, description);
}

void AddAppLinks(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionAppLinks);
	const auto controller = builder.controller();
	const auto button = AddButton(builder, {
		.id = option.id(),
		.title = rpl::single(::Tele::Lower(option.name())),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::AppLinksCountValue(
		) | rpl::map([](int count) {
			return count
				? QString::number(count)
				: ::Tele::Lower(u"off"_q);
		}),
		.onClick = [=] {
			controller->show(Box(::Tele::AppLinksBox));
		},
		.keywords = {
			u"browser"_q,
			u"spotify"_q,
			u"discord"_q,
			u"steam"_q,
			u"zoom"_q,
			u"maps"_q,
			u"location"_q,
			u"desktop app"_q,
			option.name(),
		},
	});
	if (button) {
		SetupLink(button, option.id());
	}
}

void AddLinkRewrites(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionLinkRewrites);
	const auto controller = builder.controller();
	const auto description = ::Tele::Lower(option.description());
	const auto button = AddButton(builder, {
		.id = option.id(),
		.title = rpl::single(::Tele::Lower(option.name())),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::LinkRewritesEnabledCountValue(
		) | rpl::map([](int count) {
			return count
				? QString::number(count)
				: ::Tele::Lower(u"off"_q);
		}),
		.onClick = [=] {
			controller->show(Box(::Tele::LinkRewritesBox));
		},
		.keywords = {
			description,
			u"paste"_q,
			u"twitter"_q,
			u"fixupx"_q,
			u"embed"_q,
			option.name(),
		},
	});
	if (button) {
		SetupLink(button, option.id());
	}
	AddAbout(builder, option.id(), description);
	AddOptionToggle(
		builder,
		::Tele::kOptionRewritePreviewOnly,
		{ u"link preview"_q, u"embed"_q },
		::Tele::kOptionLinkRewrites);
}

class LocalNameRow final : public PeerListRowWithLink {
public:
	LocalNameRow(not_null<PeerData*> peer, const QString &name)
	: PeerListRowWithLink(peer)
	, _name(name) {
	}

	QString generateName() override {
		return _name;
	}

	QString generateShortName() override {
		return _name;
	}

	[[nodiscard]] const QString &name() const {
		return _name;
	}

private:
	const QString _name;

};

class LocalNamesController final : public PeerListController {
public:
	explicit LocalNamesController(
		not_null<Window::SessionController*> window);

	Main::Session &session() const override;
	void prepare() override;
	void rowClicked(not_null<PeerListRow*> row) override;
	void rowRightActionClicked(not_null<PeerListRow*> row) override;

private:
	void refreshRows();

	const not_null<Window::SessionController*> _window;

};

LocalNamesController::LocalNamesController(
	not_null<Window::SessionController*> window)
: _window(window) {
}

Main::Session &LocalNamesController::session() const {
	return _window->session();
}

void LocalNamesController::prepare() {
	delegate()->peerListSetTitle(
		rpl::single(::Tele::Lower(u"Custom names"_q)));
	::Tele::LocalNamesChanges(
	) | rpl::on_next([=] {
		refreshRows();
	}, lifetime());
	refreshRows();
}

void LocalNamesController::refreshRows() {
	const auto names = ::Tele::LocalNames(&session());
	auto keep = base::flat_map<PeerListRowId, QString>();
	for (const auto &entry : names) {
		keep.emplace(entry.id.value, entry.name);
	}
	for (auto i = delegate()->peerListFullRowsCount(); i != 0;) {
		const auto row = delegate()->peerListRowAt(--i);
		const auto j = keep.find(row->id());
		if (j == end(keep)
			|| static_cast<LocalNameRow*>(row.get())->name() != j->second) {
			delegate()->peerListRemoveRow(row);
		}
	}
	for (const auto &entry : names) {
		if (delegate()->peerListFindRow(entry.id.value)) {
			continue;
		}
		const auto peer = session().data().peer(entry.id);
		const auto user = peer->asUser();
		auto row = std::make_unique<LocalNameRow>(peer, entry.name);
		row->setActionLink(::Tele::Lower(u"Remove"_q));
		row->setCustomStatus((user && user->isMinimalLoaded())
			? ::Tele::LocalRealName(user)
			: ::Tele::Lower(u"Unknown user"_q));
		delegate()->peerListAppendRow(std::move(row));
	}
	setDescriptionText(names.empty()
		? ::Tele::Lower(u"No custom names yet. Pick Set a name for me in "
			"a user's menu."_q)
		: QString());
	delegate()->peerListRefreshRows();
}

void LocalNamesController::rowClicked(not_null<PeerListRow*> row) {
	const auto peer = row->peer();
	if (!peer->isMinimalLoaded()) {
		return;
	}
	const auto window = _window;
	crl::on_main(window, [=] {
		window->showPeerInfo(peer);
	});
}

void LocalNamesController::rowRightActionClicked(
		not_null<PeerListRow*> row) {
	const auto id = row->peer()->id;
	const auto session = &this->session();
	crl::on_main(_window, [=] {
		::Tele::RemoveLocalName(session, id);
	});
}

void ShowLocalNamesBox(not_null<Window::SessionController*> window) {
	auto initBox = [=](not_null<PeerListBox*> box) {
		box->addButton(tr::lng_close(), [=] {
			box->closeBox();
		});
	};
	window->show(Box<PeerListBox>(
		std::make_unique<LocalNamesController>(window),
		std::move(initBox)));
}

void AddLocalNames(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionLocalNames);
	const auto controller = builder.controller();
	const auto description = ::Tele::Lower(option.description());
	const auto button = AddButton(builder, {
		.id = option.id(),
		.title = rpl::single(::Tele::Lower(option.name())),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::LocalNamesCountValue(
			builder.session()
		) | rpl::map([](int count) {
			return count
				? QString::number(count)
				: ::Tele::Lower(u"none"_q);
		}),
		.onClick = [=] {
			ShowLocalNamesBox(controller);
		},
		.keywords = { description, option.name() },
	});
	if (button) {
		SetupLink(button, option.id());
	}
	AddAbout(builder, option.id(), description);
}

void InvisibleNamesPhraseBox(
		not_null<Ui::GenericBox*> box,
		not_null<::Main::Session*> session) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionInvisibleNamesPhrase);
	box->setTitle(rpl::single(::Tele::Lower(option.name())));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(::Tele::DefaultInvisibleNamesPhrase()),
		::Tele::InvisibleNamesPhrase()));
	box->addRow(
		::Tele::CreateInvisibleNamesPreview(
			box,
			session,
			rpl::single(
				rpl::empty
			) | rpl::then(field->changes()) | rpl::map([=] {
				return field->getLastText();
			})),
		style::margins(
			st::boxRowPadding.left() - st::defaultDialogRow.padding.left(),
			0,
			0,
			0));
	const auto save = [=] {
		const auto phrase = ::Tele::NormalizeInvisibleNamesPhrase(
			field->getLastText());
		if (phrase.isEmpty()) {
			field->showError();
			return;
		}
		::Tele::SetInvisibleNamesPhrase(phrase);
		box->closeBox();
	};
	field->submits(
	) | rpl::on_next([=](Qt::KeyboardModifiers) {
		save();
	}, field->lifetime());
	box->setFocusCallback([=] {
		field->setFocusFast();
		field->selectAll();
	});
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
	box->addLeftButton(rpl::single(::Tele::Lower(u"Reset"_q)), [=] {
		::Tele::SetInvisibleNamesPhrase(QString());
		box->closeBox();
	});
}

void AddInvisibleNamesPhrase(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionInvisibleNamesPhrase);
	const auto controller = builder.controller();
	const auto name = ::Tele::Lower(option.name());
	WithParent(builder, option.id(), name, {
		::Tele::kOptionInvisibleNames,
		Off(::Tele::kOptionInvisibleNamesFallback),
	}, [&] {
		const auto button = AddButton(builder, {
			.id = option.id(),
			.title = rpl::single(name),
			.st = &st::settingsButtonNoIcon,
			.label = ::Tele::InvisibleNamesPhraseValue(
			) | rpl::map([](const QString &phrase) {
				return phrase.isEmpty()
					? ::Tele::DefaultInvisibleNamesPhrase()
					: phrase;
			}),
			.onClick = [=] {
				controller->show(Box(
					InvisibleNamesPhraseBox,
					&controller->session()));
			},
			.keywords = {
				u"unknown name"_q,
				u"placeholder"_q,
				option.name(),
			},
		});
		if (button) {
			SetupLink(button, option.id());
		}
	});
}

void AddInvisibleNamesPreview(SectionBuilder &builder) {
	if (Picked) {
		return;
	}
	builder.add([&](const WidgetContext &ctx) {
		return SectionBuilder::WidgetToAdd{
			.widget = ::Tele::CreateInvisibleNamesPreview(
				ctx.container,
				&ctx.controller->session(),
				::Tele::InvisibleNamesPhraseValue()),
			.margin = style::margins(
				(st::settingsButtonNoIcon.padding.left()
					- st::defaultDialogRow.padding.left()),
				0,
				0,
				0),
		};
	}, nullptr);
}

void AddHiddenCharsPreview(SectionBuilder &builder) {
	if (Picked) {
		return;
	}
	builder.add([&](const WidgetContext &ctx) {
		return SectionBuilder::WidgetToAdd{
			.widget = ::Tele::CreateHiddenCharsPreview(
				ctx.container,
				st::settingsExperimentalAboutPadding),
		};
	}, nullptr);
}

void AddGiftStudio(SectionBuilder &builder) {
	const auto id = u"tele-gift-studio"_q;
	const auto controller = builder.controller();
	const auto offline = ::Tele::OfflineForLaunch();
	const auto description = ::Tele::Lower(offline
		? u"Off for this launch: it downloads the parts from api.changes.tg."_q
		: u"Downloads the parts from api.changes.tg."_q);
	const auto button = AddButton(builder, {
		.id = id,
		.title = rpl::single(::Tele::Lower(u"Gift studio"_q)),
		.st = &st::settingsButtonNoIcon,
		.onClick = [=] {
			if (!::Tele::OfflineForLaunch()) {
				::Tele::ShowGiftStudio(controller);
			}
		},
		.keywords = {
			u"studio"_q,
			u"model"_q,
			u"backdrop"_q,
			u"symbol"_q,
			u"render"_q,
			description,
			u"Gift studio"_q,
		},
	});
	if (button) {
		SetupLink(button, id);
		if (offline) {
			rpl::single(rpl::empty) | rpl::then(
				style::PaletteChanged()
			) | rpl::on_next([=] {
				button->setDisabled(true);
				button->setColorOverride(st::windowSubTextFg->c);
			}, button->lifetime());
		}
	}
	AddAbout(builder, id, description);
}

void AddGiftGrid(SectionBuilder &builder) {
	const auto id = u"tele-gift-grid"_q;
	const auto controller = builder.controller();
	const auto offline = ::Tele::OfflineForLaunch();
	const auto button = AddButton(builder, {
		.id = id,
		.title = rpl::single(::Tele::Lower(u"Gift grid"_q)),
		.st = &st::settingsButtonNoIcon,
		.onClick = [=] {
			if (!::Tele::OfflineForLaunch()) {
				::Tele::ShowGiftGrid(controller, nullptr);
			}
		},
		.keywords = {
			u"grid"_q,
			u"profile"_q,
			u"gifts"_q,
			u"studio"_q,
			u"Gift grid"_q,
		},
	});
	if (button) {
		SetupLink(button, id);
		if (offline) {
			rpl::single(rpl::empty) | rpl::then(
				style::PaletteChanged()
			) | rpl::on_next([=] {
				button->setDisabled(true);
				button->setColorOverride(st::windowSubTextFg->c);
			}, button->lifetime());
		}
	}
	if (offline) {
		AddAbout(
			builder,
			id,
			::Tele::Lower(u"Off for this launch: it downloads the parts "
				"from api.changes.tg."_q));
	}
}

void ChooseIconFile(
		not_null<Window::SessionController*> controller,
		::Tele::IconSlot slot) {
	FileDialog::GetOpenPath(
		Core::App().getFileDialogParent(),
		::Tele::Lower(u"Choose an image"_q),
		FileDialog::ImagesOrAllFilter(),
		crl::guard(controller, [=](const FileDialog::OpenResult &result) {
			if (result.paths.isEmpty() && result.remoteContent.isEmpty()) {
				return;
			}
			const auto path = result.paths.isEmpty()
				? QString()
				: result.paths.front();
			if (!::Tele::SetCustomIcon(slot, path, result.remoteContent)) {
				controller->showToast(
					::Tele::Lower(u"Couldn't read this image."_q));
			}
		}));
}

void AddIconButton(
		SectionBuilder &builder,
		const char id[],
		rpl::producer<QString> label,
		Fn<void(not_null<Ui::PopupMenu*>)> fill) {
	const auto &option = base::options::lookup<QString>(id);
	const auto description = ::Tele::Lower(option.description());
	const auto button = AddButton(builder, {
		.id = option.id(),
		.title = rpl::single(::Tele::Lower(option.name())),
		.st = &st::settingsButtonNoIcon,
		.label = std::move(label),
		.keywords = { description, u"logo"_q, u"image"_q, option.name() },
	});
	if (button) {
		const auto menu = button->lifetime().make_state<
			base::unique_qptr<Ui::PopupMenu>>();
		button->addClickHandler([=] {
			*menu = base::make_unique_q<Ui::PopupMenu>(
				button,
				st::popupMenuWithIcons);
			fill(menu->get());
			(*menu)->popup(QCursor::pos());
		});
		SetupLink(button, option.id());
	}
	if constexpr (!Platform::IsMobile()) {
		AddAbout(builder, option.id(), description);
	}
}

void AddAppIcons(SectionBuilder &builder) {
	using Slot = ::Tele::IconSlot;
	const auto controller = builder.controller();
	const auto custom = u"custom"_q;
	AddIconButton(
		builder,
		::Tele::kOptionAppIcon,
		::Tele::AppIconValue() | rpl::map([=](const QString &value) {
			return ::Tele::Lower((value == custom)
				? u"Custom"_q
				: ::Tele::ParseIconPreset(value)
				? u"Built-in"_q
				: u"Default"_q);
		}),
		[=](not_null<Ui::PopupMenu*> menu) {
			menu->addAction(
				::Tele::Lower(u"Choose from tele's icons..."_q),
				[=] { controller->show(Box(::Tele::AppIconBox)); },
				&st::menuIconPalette);
			if constexpr (!Platform::IsMobile()) {
				menu->addAction(::Tele::Lower(u"Choose an image..."_q), [=] {
					ChooseIconFile(controller, Slot::App);
				}, &st::menuIconPhoto);
			}
			if (!::Tele::AppIcon().isEmpty()) {
				menu->addAction(::Tele::Lower(u"Reset to default"_q), [] {
					::Tele::ResetIcon(Slot::App);
				}, &st::menuIconRestore);
			}
		});
	if constexpr (Platform::IsMobile()) {
		return;
	}
	AddIconButton(
		builder,
		::Tele::kOptionTrayIcon,
		::Tele::TrayIconValue() | rpl::map([=](const QString &value) {
			return ::Tele::Lower((value == custom)
				? u"Custom"_q
				: (value == u"default"_q)
				? u"Default"_q
				: u"Same as app"_q);
		}),
		[=](not_null<Ui::PopupMenu*> menu) {
			const auto tray = ::Tele::TrayIcon();
			menu->addAction(::Tele::Lower(u"Choose an image..."_q), [=] {
				ChooseIconFile(controller, Slot::Tray);
			}, &st::menuIconPhoto);
			if (!tray.isEmpty()) {
				menu->addAction(
					::Tele::Lower(u"Same as the app icon"_q),
					[] { ::Tele::SetTraySameAsApp(); },
					&st::menuIconPhotoSet);
			}
			if (tray != u"default"_q && ::Tele::AppIcon() == custom) {
				menu->addAction(::Tele::Lower(u"Reset to default"_q), [] {
					::Tele::ResetIcon(Slot::Tray);
				}, &st::menuIconRestore);
			}
		});
}

void PlaybackVolumesBox(not_null<Ui::GenericBox*> box) {
	box->setTitle(rpl::single(::Tele::Lower(u"Volumes"_q)));
	using Category = ::Tele::PlaybackCategory;
	for (const auto &[category, name] : std::array{
			std::pair{ Category::Music, u"Music"_q },
			std::pair{ Category::Video, u"Videos"_q },
			std::pair{ Category::Voice, u"Voice messages"_q },
			std::pair{ Category::Round, u"Round videos"_q } }) {
		const auto title = ::Tele::Lower(name);
		box->addRow(object_ptr<Ui::FlatLabel>(box, rpl::single(title), st::boxLabel));
		auto control = MakeSliderWithLabel(
			box,
			st::settingsScale,
			st::settingsScaleLabel,
			st::normalFont->spacew * 2,
			st::settingsScaleLabel.style.font->width("100%"),
			true);
		const auto slider = control.slider;
		const auto label = control.label;
		slider->setAccessibleName(title);
		slider->setAlwaysDisplayMarker(true);
		slider->setAdjustCallback([](float64 value) {
			return base::SafeRound(value * 100.) / 100.;
		});
		const auto changed = [=](float64 value) {
			::Tele::SetPlaybackVolume(category, value);
		};
		slider->setChangeProgressCallback(changed);
		slider->setChangeFinishedCallback(changed);
		::Tele::PlaybackVolumeValue(category
		) | rpl::on_next([=](float64 value) {
			slider->setValue(value);
			label->setText(QString::number(int(base::SafeRound(value * 100.))) + '%');
		}, slider->lifetime());
		box->addRow(std::move(control.widget));
		box->addSkip(st::boxLittleSkip);
	}
	box->addButton(tr::lng_close(), [=] { box->closeBox(); });
}

void AddPlaybackVolumes(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto id = u"tele-volumes"_q;
	const auto button = AddButton(builder, {
		.id = id,
		.title = rpl::single(::Tele::Lower(u"Volumes"_q)),
		.st = &st::settingsButtonNoIcon,
		.onClick = [=] {
			controller->show(Box(PlaybackVolumesBox));
		},
		.keywords = {
			u"volume"_q, u"music"_q, u"video"_q, u"voice"_q, u"round"_q,
		},
	});
	if (button) {
		SetupLink(button, id);
	}
}

void FillInterface(SectionBuilder &builder) {
	AddSkip(builder);
	if constexpr (!Platform::IsMobile()) {
		AddGroupTitle(builder, u"Title bar"_q);
		AddTitle(builder);
		if (::Tele::RoundedWindowCornersSupported()) {
			AddOptionToggle(
				builder,
				::Tele::kOptionRoundedWindowCorners,
				{ u"round"_q, u"radius"_q, u"frame"_q });
		}
		AddGroupDivider(builder);
	}
	AddGroupTitle(builder, u"App icon"_q);
	AddAppIcons(builder);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Avatars"_q);
	AddButtonChoice(
		builder,
		::Tele::kOptionAvatarShape,
		::Tele::AvatarShapeSetting,
		::Tele::SetAvatarShapeSetting,
		::Tele::AvatarShapeSettingValue,
		{
			{ QString(), u"Circle"_q },
			{ u"rounded"_q, u"Rounded square"_q },
			{ u"square"_q, u"Square"_q },
		},
		{ u"userpic"_q, u"profile photo"_q, u"round"_q, u"corners"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Scale"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionScaleOnePercent,
		{ u"zoom"_q, u"size"_q, u"interface"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionSmallWindow,
		{ u"window"_q, u"resize"_q, u"minimum"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Animations"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionReduceMotion,
		{ u"effects"_q, u"reactions"_q, u"power"_q, u"battery"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionSnow,
		{ u"winter"_q, u"snowflakes"_q, u"christmas"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Loading placeholders"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionChatListPlaceholder,
		{ u"loading"_q, u"placeholder"_q, u"skeleton"_q, u"shimmer"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionFoldersPlaceholder,
		{ u"loading"_q, u"placeholder"_q, u"skeleton"_q, u"shimmer"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionPackPlaceholders,
		{ u"loading"_q, u"placeholder"_q, u"skeleton"_q, u"shimmer"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionLinkPreviewShine,
		{ u"loading"_q, u"placeholder"_q, u"skeleton"_q, u"shimmer"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionPeopleListPlaceholders,
		{ u"loading"_q, u"placeholder"_q, u"skeleton"_q, u"shimmer"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionLoadingPlaceholders,
		{ u"loading"_q, u"placeholder"_q, u"skeleton"_q, u"shimmer"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Text"_q);
	AddOptionToggle(builder, ::Tele::kOptionLowercase);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Scrolling"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionListKeys,
		{ u"page up"_q, u"page down"_q, u"keyboard"_q, u"misclick"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionSmoothScroll,
		{ u"wheel"_q, u"mouse"_q, u"animation"_q, u"scroll"_q });
	AddGroupDivider(builder);
	if constexpr (!Platform::IsMobile()) {
		AddGroupTitle(builder, u"Media viewer"_q);
		AddOptionToggle(
			builder,
			::Tele::kOptionScrollZoom,
			{ u"trackpad"_q, u"touchpad"_q, u"wheel"_q, u"photo"_q });
		AddOptionToggle(
			builder,
			::Tele::kOptionViewerMouseBack,
			{ u"mouse 4"_q, u"side button"_q, u"photo"_q, u"video"_q });
		AddGroupDivider(builder);
	}
	AddGroupTitle(builder, u"Playback"_q);
	AddPlaybackVolumes(builder);
	AddOptionToggle(
		builder,
		::Tele::kOptionMusicQuality,
		{ u"audio"_q, u"quality"_q, u"clipping"_q, u"crackling"_q, u"flac"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionShortMediaPosition,
		{ u"resume"_q, u"position"_q, u"voice"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Chat list"_q);
	AddOptionToggle(builder, ::Tele::kOptionHideAllChats);
	AddOptionToggle(builder, ::Tele::kOptionHideCommunities);
	AddOptionToggle(
		builder,
		::Tele::kOptionLocalPins,
		{ u"pinned"_q, u"limit"_q });
	AddOptionToggle(builder, ::Tele::kOptionStaticUserpicsList);
	AddOptionToggle(
		builder,
		::Tele::kOptionHideListPreviews,
		{ u"compact"_q, u"dense"_q });
	AddOptionToggle(builder, ::Tele::kOptionChatListNoReorderAnimation);
	AddOptionToggle(builder, ::Tele::kOptionLocalFolders);
	AddOptionToggle(builder, ::Tele::kOptionUnsortedFolder, { u"tab"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionCompactFolders,
		{ u"filters"_q, u"icons"_q, u"sidebar"_q, u"tabs"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionSelectChats,
		{ u"multiple"_q, u"bulk"_q, u"archive"_q, u"mute"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionFullChatPreview,
		{ u"peek"_q, u"read-only"_q, u"hold"_q, u"userpic"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Lists"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionListDates,
		{ u"calendar"_q, u"range"_q, u"transactions"_q, u"media"_q, u"gifts"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionStarsTools,
		{ u"csv"_q, u"filter"_q, u"ton"_q, u"history"_q, u"stars"_q });
	AddSkip(builder);
}

void FillChats(SectionBuilder &builder) {
	AddSkip(builder);
	AddGroupTitle(builder, u"Chats and profiles"_q);
	AddOptionToggle(builder, ::Tele::kOptionBubbleBadges);
	AddOptionToggle(
		builder,
		::Tele::kOptionOnlineInBigGroups,
		{ u"members"_q, u"status"_q });
	AddOptionToggle(builder, ::Tele::kOptionStaticUserpicsChats);
	AddOptionToggle(
		builder,
		::Tele::kOptionHideMentionsButton,
		{ u"unread"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionHideReactionsButton,
		{ u"unread"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionStickerCaptionsShow,
		{ u"text"_q, u"message"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionHideBirthdays,
		{ u"birthday"_q, u"confetti"_q, u"cake"_q, u"gift"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Panels"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionEmojiPanelClick,
		{ u"hover"_q, u"stickers"_q, u"gifs"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionAttachMenuClick,
		{ u"hover"_q, u"paperclip"_q });
	AddOptionToggle(builder, ::Tele::kOptionPinSets, { u"sticker"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionStickerZip,
		{ u"sticker"_q, u"emoji"_q, u"pack"_q, u"archive"_q, u"export"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionMediaPastLimit,
		{ u"favorites"_q, u"faved"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionStickerFormats,
		{ u"static"_q, u"animated"_q, u"video"_q, u"archive"_q, u"sort"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Reactions"_q);
	AddReactionsMenu(builder);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Gestures"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionNoGestures,
		{ u"swipe"_q, u"trackpad"_q, u"touchscreen"_q },
		{},
		[&] {
			AddOptionToggle(
				builder,
				::Tele::kOptionNoSwipeReply,
				{ u"gesture"_q },
				::Tele::kOptionNoGestures);
			AddOptionToggle(
				builder,
				::Tele::kOptionNoSwipeBack,
				{ u"gesture"_q, u"navigation"_q },
				::Tele::kOptionNoGestures);
		});
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Call buttons"_q);
	AddCallButtons(builder);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Similar channels"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionHideSimilar,
		{ u"recommendations"_q, u"recommended"_q },
		{},
		[&] {
			AddOptionToggle(
				builder,
				::Tele::kOptionHideSimilarJoin,
				{},
				::Tele::kOptionHideSimilar);
			AddOptionToggle(
				builder,
				::Tele::kOptionHideSimilarProfile,
				{},
				::Tele::kOptionHideSimilar);
		});
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Chat features"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionNoAi,
		{ u"cocoon"_q, u"summary"_q, u"compose"_q, u"style"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionNoMoney,
		{ u"wallet"_q, u"ton"_q, u"gram"_q, u"crypto"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionMoneyHideBalances,
		{ u"wallet"_q, u"balance"_q, u"earnings"_q, u"walt"_q },
		{ Off(::Tele::kOptionNoMoney) });
	AddOptionToggle(
		builder,
		::Tele::kOptionIncomingTransfersNotify,
		{ u"wallet"_q, u"grams"_q, u"received"_q },
		{ Off(::Tele::kOptionNoMoney) });
	AddOptionToggle(
		builder,
		::Tele::kOptionIncomingTransfersBadge,
		{ u"wallet"_q, u"grams"_q, u"received"_q, u"counter"_q },
		{ Off(::Tele::kOptionNoMoney) });
	AddOptionToggle(
		builder,
		::Tele::kOptionHideStakingOffer,
		{ u"wallet"_q, u"staking"_q, u"earn"_q, u"grams"_q },
		{ Off(::Tele::kOptionNoMoney) });
	AddOptionToggle(
		builder,
		::Tele::kOptionNoWidgets,
		{ u"html"_q, u"widget"_q, u"bot"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionNoNews,
		{ u"feed"_q, u"channels"_q, u"posts"_q, u"recommended"_q });
	AddOptionToggle(builder, ::Tele::kOptionGroupQuickReplies);
	AddOptionToggle(
		builder,
		::Tele::kOptionQuickRepliesByName,
		{ u"shortcut"_q, u"macro"_q, u"business"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionRegexSearch,
		{ u"regular expression"_q, u"pattern"_q, u"find"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionSearchTypes,
		{ u"photos"_q, u"videos"_q, u"files"_q, u"media"_q, u"links"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionPlainSearchCalendar,
		{ u"calendar"_q, u"thumbnails"_q, u"date"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionCalendarFirstMessage,
		{ u"calendar"_q, u"beginning"_q, u"start"_q, u"date"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionTranslitGlobalSearch,
		{ u"transliteration"_q, u"cyrillic"_q, u"latin"_q, u"people"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionPinnedBarMenu,
		{ u"pinned messages"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionSelectMany,
		{ u"selection"_q, u"limit"_q, u"bulk"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Files"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionQuickView,
		{ u"json"_q, u"csv"_q, u"log"_q, u"code"_q, u"preview"_q, u"markdown"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionSaveSelected,
		{ u"zip"_q, u"download"_q, u"selection"_q, u"bulk"_q, u"archive"_q });
	AddFileNameTemplate(builder);
	AddDownloadCleanup(builder);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Ads"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionHideSponsored,
		{ u"ads"_q, u"news"_q, u"sponsored"_q });
	AddOptionToggle(builder, ::Tele::kOptionHideProxySponsor);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Chat backgrounds"_q);
	AddChatBackgrounds(builder);
	AddOptionToggle(
		builder,
		::Tele::kOptionBackgroundMenu,
		{ u"wallpaper"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Username aliases"_q);
	AddUsernameAliases(builder);
	AddOptionToggle(
		builder,
		::Tele::kOptionAliasMenu,
		{ u"username"_q });
	AddSkip(builder);
}

[[nodiscard]] Requirement SavedHistorySwitches() {
	return Requirement(::Tele::kOptionKeepDeletedPersist, [](
			not_null<::Main::Session*> session) {
		return rpl::combine(
			::Tele::KeepDeletedPersistValue(),
			::Tele::EditHistoryPersistValue()
		) | rpl::map(rpl::mappers::_1 || rpl::mappers::_2);
	});
}

void AddSavedHistory(SectionBuilder &builder) {
	AddButtonChoice(
		builder,
		::Tele::kOptionSavedHistoryPeriod,
		::Tele::SavedHistoryPeriod,
		::Tele::SetSavedHistoryPeriod,
		::Tele::SavedHistoryPeriodValue,
		{
			{ u"1"_q, u"1 day"_q },
			{ QString(), u"7 days"_q },
			{ u"30"_q, u"30 days"_q },
			{ u"forever"_q, u"Forever"_q },
		},
		{ u"restart"_q, u"retention"_q, u"days"_q },
		{ SavedHistorySwitches() });
	const auto controller = builder.controller();
	const auto session = builder.session();
	const auto id = u"tele-clear-saved-history"_q;
	const auto name = ::Tele::Lower(u"Clear saved history"_q);
	WithParent(builder, id, name, { SavedHistorySwitches() }, [&] {
		const auto button = AddButton(builder, {
			.id = id,
			.title = rpl::single(name),
			.st = &st::settingsButtonNoIcon,
			.label = ::Tele::SavedHistorySizeValue(
				session
			) | rpl::map([](int64 size) {
				return size ? Ui::FormatSizeText(size) : QString();
			}),
			.onClick = [=] {
				controller->show(Ui::MakeConfirmBox({
					.text = ::Tele::Lower(u"Clear deleted messages and edit "
						"history saved for this account? Ones already shown "
						"stay until tele restarts."_q),
					.confirmed = [=](Fn<void()> close) {
						::Tele::ClearSavedHistory(session);
						close();
					},
					.confirmText = ::Tele::Lower(u"Clear"_q),
					.confirmStyle = &st::attentionBoxButton,
				}));
			},
			.keywords = {
				u"delete"_q,
				u"remove"_q,
				u"deleted"_q,
				u"Clear saved history"_q,
			},
		});
		if (button) {
			SetupLink(button, id);
		}
	});
}

void AddMergeSeparator(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionMergeSeparator);
	const auto controller = builder.controller();
	const auto name = ::Tele::Lower(option.name());
	WithParent(builder, option.id(), name, ::Tele::kOptionMergeMessages, [&] {
		const auto button = AddButton(builder, {
			.id = option.id(),
			.title = rpl::single(name),
			.st = &st::settingsButtonNoIcon,
			.label = rpl::combine(
				::Tele::MergeSeparatorValue(),
				::Tele::MergeCustomSeparatorValue()
			) | rpl::map([](const QString &separator, const QString &custom) {
				return ::Tele::MergeSeparatorLabel(separator, custom);
			}),
			.onClick = [=] {
				controller->show(Box(::Tele::MergeSeparatorBox));
			},
			.keywords = {
				u"delimiter"_q,
				u"new line"_q,
				u"space"_q,
				option.name(),
			},
		});
		if (button) {
			SetupLink(button, option.id());
		}
	});
}

void AddRichMessageLength(SectionBuilder &builder) {
	const auto &option = base::options::lookup<QString>(
		::Tele::kOptionRichMessageLength);
	const auto controller = builder.controller();
	const auto button = AddButton(builder, {
		.id = option.id(),
		.title = rpl::single(::Tele::Lower(option.name())),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::RichMessageLengthValue(
		) | rpl::map(::Tele::RichMessageLengthLabel),
		.onClick = [=] {
			controller->show(Box(::Tele::RichMessageLengthBox));
		},
		.keywords = {
			option.name(),
			u"show more"_q,
			u"blocks"_q,
			u"long"_q,
			u"article"_q,
		},
	});
	if (button) {
		SetupLink(button, option.id());
	}
}

void FillMessages(SectionBuilder &builder) {
	AddSkip(builder);
	AddGroupTitle(builder, u"Messages"_q);
	AddOptionToggle(builder, ::Tele::kOptionMessageSeconds);
	AddOptionToggle(builder, ::Tele::kOptionEditTime, { u"edited"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionForwardOriginalDate,
		{ u"forward"_q, u"original"_q });
	AddOptionToggle(builder, ::Tele::kOptionEditHistory);
	AddOptionToggle(
		builder,
		::Tele::kOptionEditHistoryPersist,
		{ u"restart"_q, u"save"_q },
		::Tele::kOptionEditHistory);
	AddOptionToggle(
		builder,
		::Tele::kOptionReadLog,
		{ u"seen"_q, u"read receipt"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionKeepDeleted,
		{},
		{},
		[&] {
			AddOptionToggle(
				builder,
				::Tele::kOptionKeepDeletedBots,
				{},
				::Tele::kOptionKeepDeleted);
			AddOptionToggle(
				builder,
				::Tele::kOptionKeepDeletedSaved,
				{},
				::Tele::kOptionKeepDeleted);
			AddOptionToggle(
				builder,
				::Tele::kOptionKeepDeletedOwn,
				{ u"own"_q, u"yourself"_q },
				::Tele::kOptionKeepDeleted);
			AddOptionToggle(
				builder,
				::Tele::kOptionKeepDeletedChats,
				{ u"chat"_q, u"topic"_q, u"removed"_q, u"banned"_q },
				::Tele::kOptionKeepDeleted);
			AddOptionToggle(
				builder,
				::Tele::kOptionRecoverForwarded,
				{ u"forward"_q, u"channel"_q, u"post"_q, u"recover"_q },
				::Tele::kOptionKeepDeleted);
			AddOptionToggle(
				builder,
				::Tele::kOptionKeepDeletedPersist,
				{ u"restart"_q, u"save"_q },
				::Tele::kOptionKeepDeleted);
			AddOptionToggle(
				builder,
				::Tele::kOptionDeletedIcon,
				{},
				::Tele::kOptionKeepDeleted);
			AddOptionToggle(
				builder,
				::Tele::kOptionDeletedOutOfLists,
				{ u"unread"_q, u"counter"_q, u"chats list"_q, u"preview"_q },
				::Tele::kOptionKeepDeleted);
			AddButtonChoice(
				builder,
				::Tele::kOptionDeletedReply,
				::Tele::DeletedReply,
				::Tele::SetDeletedReply,
				::Tele::DeletedReplyValue,
				{
					{ QString(), u"Skip them"_q },
					{ u"quote"_q, u"Quote them"_q },
				},
				{ u"reply"_q, u"quote"_q, u"deleted"_q },
				::Tele::kOptionKeepDeleted);
			AddButtonChoice(
				builder,
				::Tele::kOptionDeletedQuoteName,
				::Tele::DeletedQuoteName,
				::Tele::SetDeletedQuoteName,
				::Tele::DeletedQuoteNameValue,
				{
					{ QString(), u"Bold"_q },
					{ u"link"_q, u"Link"_q },
					{ u"mention"_q, u"Mention"_q },
				},
				{ u"username"_q, u"author"_q, u"deleted"_q },
				{ ::Tele::kOptionKeepDeleted, ::Tele::kOptionDeletedReply });
		});
	AddSavedHistory(builder);
	AddOptionToggle(builder, ::Tele::kOptionCopyProtected);
	AddOptionToggle(
		builder,
		::Tele::kOptionRichQuote,
		{ u"reply"_q, u"blockquote"_q, u"selection"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionMultiQuote,
		{ u"reply"_q, u"blockquote"_q, u"several"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionPromoteReplyQuotes,
		{ u"reply"_q, u"blockquote"_q, u"rich"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Bubbles"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionHideBubbleTails,
		{ u"tail"_q, u"corner"_q },
		{},
		[&] {
			AddOptionToggle(
				builder,
				::Tele::kOptionBubblePadding,
				{ u"padding"_q, u"materialgram"_q, u"spacing"_q },
				::Tele::kOptionHideBubbleTails);
		});
	AddOptionToggle(
		builder,
		::Tele::kOptionNoEmojiOutline,
		{ u"emoji"_q, u"stroke"_q, u"border"_q, u"white"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Video messages"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionBiggerRoundVideos,
		{ u"round"_q, u"circle"_q, u"enlarge"_q, u"size"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionRoundSeekAnywhere,
		{ u"round"_q, u"circle"_q, u"seek"_q, u"rewind"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Bookmarks"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionBookmarks,
		{ u"mark"_q, u"jump"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionReturnPoint,
		{ u"jump"_q, u"scroll"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionReturnAfterJumps,
		{ u"jump"_q, u"pinned"_q, u"search"_q, u"calendar"_q, u"back"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Rich messages"_q);
	AddRichMessageLength(builder);
	AddButtonChoice(
		builder,
		::Tele::kOptionRichShowMore,
		::Tele::RichShowMore,
		::Tele::SetRichShowMore,
		::Tele::RichShowMoreValue,
		{
			{ QString(), u"In a window"_q },
			{ u"chat"_q, u"In the chat"_q },
		},
		{ u"show more"_q, u"expand"_q, u"instant view"_q, u"article"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Code blocks"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionCodeLineNumbers,
		{ u"pre"_q, u"monospace"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Composer"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionWrapSelectedText,
		{ u"selection"_q, u"quotes"_q, u"markdown"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionAutoCloseBrackets,
		{ u"pairs"_q, u"parentheses"_q, u"backticks"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionKeepIndentation,
		{ u"newline"_q, u"spaces"_q, u"tabs"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionIndentSelectedLines,
		{ u"selection"_q, u"tab"_q, u"spaces"_q },
		{},
		[&] {
			AddButtonChoice(
				builder,
				::Tele::kOptionComposerIndentation,
				::Tele::ComposerIndentation,
				::Tele::SetComposerIndentation,
				::Tele::ComposerIndentationValue,
				{
					{ u"2"_q, u"2 spaces"_q },
					{ u"4"_q, u"4 spaces"_q },
					{ u"tab"_q, u"Tab"_q },
				},
				{ u"tab"_q, u"spaces"_q },
				::Tele::kOptionIndentSelectedLines);
		});
	AddOptionToggle(
		builder,
		::Tele::kOptionCycleCodeFormatting,
		{ u"monospace"_q, u"pre"_q, u"ctrl+shift+m"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionMergeMessages,
		{ u"edit"_q, u"combine"_q, u"join"_q, u"append"_q },
		{},
		[&] {
			AddButtonChoice(
				builder,
				::Tele::kOptionMergeWindow,
				::Tele::MergeWindow,
				::Tele::SetMergeWindow,
				::Tele::MergeWindowValue,
				{
					{ u"30"_q, u"30 seconds"_q },
					{ u"60"_q, u"1 minute"_q },
					{ u"120"_q, u"2 minutes"_q },
					{ u"300"_q, u"5 minutes"_q },
					{ u"600"_q, u"10 minutes"_q },
				},
				{ u"time"_q, u"minutes"_q },
				::Tele::kOptionMergeMessages);
			AddMergeSeparator(builder);
		});
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Spoilers"_q);
	AddOptionToggle(builder, ::Tele::kOptionRevealSpoilers);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Disappearing media"_q);
	AddOptionToggle(builder, ::Tele::kOptionKeepSecretMedia);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Links"_q);
	AddOptionToggle(builder, ::Tele::kOptionNoLinkWarning);
	AddOptionToggle(builder, ::Tele::kOptionCleanOpenedLinks);
	AddOptionToggle(builder, ::Tele::kOptionCleanSentLinks);
	AddOptionToggle(
		builder,
		::Tele::kOptionRemoveInvisibleCopyLinks,
		{ u"clipboard"_q, u"spaces"_q, u"hidden"_q });
	AddButtonChoice(
		builder,
		::Tele::kOptionLinkPreviews,
		::Tele::LinkPreviews,
		::Tele::SetLinkPreviews,
		::Tele::LinkPreviewsValue,
		{
			{ QString(), u"For all links"_q },
			{ u"pasted"_q, u"Not for pasted links"_q },
			{ u"added"_q, u"Only ones you add"_q },
		},
		{ u"preview"_q, u"paste"_q, u"webpage"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionLinkPreviewMenu,
		{ u"webpage"_q, u"right click"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionSettingsLinkPreviews,
		{ u"tg://settings"_q, u"card"_q, u"highlight"_q, u"version"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionTonSitesInBrowser,
		{ u"ton"_q, u"tonsite"_q, u"magic.org"_q, u"ton.run"_q });
	AddButtonChoice(
		builder,
		::Tele::kOptionTonAddressExplorer,
		::Tele::TonAddressExplorer,
		::Tele::SetTonAddressExplorer,
		::Tele::TonAddressExplorerValue,
		{
			{ QString(), u"Money"_q },
			{ u"tonviewer"_q, u"Tonviewer"_q },
			{ u"tonscan"_q, u"Tonscan"_q },
			{ u"gram"_q, u"gram.org"_q },
		},
		{ u"wallet"_q, u"address"_q, u"explorer"_q, u"ton"_q });
	AddAppLinks(builder);
	AddLinkRewrites(builder);
	AddSkip(builder);
}

void FillSending(SectionBuilder &builder) {
	AddSkip(builder);
	AddGroupTitle(builder, u"Sending order"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionQueueBehindMedia,
		{ u"upload"_q, u"order"_q },
		{},
		[&] {
			AddOptionToggle(
				builder,
				::Tele::kOptionSendOlderReplies,
				{ u"reply"_q, u"queue"_q },
				::Tele::kOptionQueueBehindMedia);
			AddOptionToggle(
				builder,
				::Tele::kOptionDoubleEnterSend,
				{ u"queue"_q },
				::Tele::kOptionQueueBehindMedia);
		});
	AddOptionToggle(builder, ::Tele::kOptionSentToBottom);
	AddOptionToggle(builder, ::Tele::kOptionNoTextSendingAnimation);
	AddOptionToggle(
		builder,
		::Tele::kOptionForwardOneByOne,
		{ u"batch"_q, u"separately"_q, u"share"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Uploads"_q);
	AddOptionToggle(builder, ::Tele::kOptionParallelUploads);
	AddOptionToggle(builder, ::Tele::kOptionHdPhotos);
	AddOptionToggle(
		builder,
		::Tele::kOptionPadPhotos,
		{ u"narrow"_q, u"wide"_q, u"aspect"_q, u"padding"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionPhotoQuality,
		{ u"jpeg"_q, u"compression"_q, u"quality"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionThinBrush,
		{ u"draw"_q, u"paint"_q, u"pen"_q, u"size"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionGifVideo,
		{ u"animation"_q, u"resend"_q },
		{},
		[&] {
			AddButtonChoice(
				builder,
				::Tele::kOptionSilentVideoAs,
				::Tele::SilentVideoAs,
				::Tele::SetSilentVideoAs,
				::Tele::SilentVideoAsValue,
				{
					{ QString(), u"GIF"_q },
					{ u"video"_q, u"Video"_q },
				},
				{ u"gif"_q, u"animation"_q, u"silent"_q, u"sound"_q },
				::Tele::kOptionGifVideo);
		});
	AddOptionToggle(
		builder,
		::Tele::kOptionAudioVoice,
		{ u"voice message"_q, u"music"_q, u"mp3"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Message field"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionDockedAttachments,
		{ u"docked"_q, u"tray"_q, u"attach"_q, u"send box"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionResizableField,
		{ u"height"_q, u"size"_q, u"drag"_q, u"send box"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionNoRichPastePrompt,
		{ u"formatted"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionLiveMarkdown,
		{ u"markdown"_q, u"bold"_q, u"italic"_q, u"code block"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionHideGiftButton,
		{ u"gift"_q, u"premium"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionVoiceQuality,
		{ u"bitrate"_q, u"record"_q, u"audio"_q, u"opus"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionCalcmula,
		{},
		{},
		[&] {
			AddOptionToggle(
				builder,
				::Tele::kOptionCalcmulaPreview,
				{},
				::Tele::kOptionCalcmula);
			AddOptionToggle(
				builder,
				::Tele::kOptionCalcmulaInline,
				{},
				::Tele::kOptionCalcmula);
		});
	AddOptionToggle(
		builder,
		::Tele::kOptionTranslateOut,
		{ u"language"_q, u"translation"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionStickerCaptionsSend,
		{ u"text"_q, u"edit"_q, u"message"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionChainMentions,
		{ u"mention"_q, u"tag"_q, u"username"_q, u"tab"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Confirmations"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionConfirmSend,
		{ u"accidental"_q, u"double click"_q, u"twice"_q },
		{},
		[&] {
			AddOptionToggle(
				builder,
				::Tele::kOptionConfirmStickers,
				{ u"suggestions"_q, u"emoji"_q },
				::Tele::kOptionConfirmSend);
			AddOptionToggle(
				builder,
				::Tele::kOptionConfirmGifs,
				{ u"inline"_q },
				::Tele::kOptionConfirmSend);
			AddOptionToggle(
				builder,
				::Tele::kOptionConfirmVoice,
				{ u"record"_q, u"round"_q, u"preview"_q },
				::Tele::kOptionConfirmSend);
		});
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Scheduled messages"_q);
	AddOptionToggle(builder, ::Tele::kOptionPunctualScheduled);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Drafts"_q);
	AddSavedDrafts(builder);
	AddOptionToggle(
		builder,
		::Tele::kOptionDraftsMenu,
		{ u"save"_q, u"discarded"_q });
	if constexpr (!Platform::IsMobile()) {
		AddGroupDivider(builder);
		AddGroupTitle(builder, u"Downloads"_q);
		AddOptionToggle(
			builder,
			::Tele::kOptionDownloadsPerChat,
			{ u"directory"_q, u"path"_q, u"files"_q });
	}
	AddSkip(builder);
}

void FillNotifications(SectionBuilder &builder) {
	AddSkip(builder);
	AddGroupTitle(builder, u"Notification centre"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionNotices,
		{ u"notices"_q, u"history"_q, u"toasts"_q },
		{},
		[&] {
			AddOptionToggle(
				builder,
				::Tele::kOptionNoticesLogLimits,
				{ u"flood"_q, u"wait"_q, u"history"_q },
				::Tele::kOptionNotices);
			AddOptionToggle(
				builder,
				::Tele::kOptionNoticesTeleToasts,
				{ u"notices"_q, u"history"_q },
				::Tele::kOptionNotices);
			AddOptionToggle(
				builder,
				::Tele::kOptionNoticesCopies,
				{ u"copy"_q, u"clipboard"_q, u"history"_q },
				::Tele::kOptionNotices);
			AddOptionToggle(
				builder,
				::Tele::kOptionNoticesMentions,
				{ u"mention"_q, u"reply"_q, u"notices"_q, u"history"_q },
				::Tele::kOptionNotices);
			AddOptionToggle(
				builder,
				::Tele::kOptionNoticesScripts,
				{ u"scripts"_q, u"plugins"_q, u"notices"_q, u"history"_q },
				::Tele::kOptionNotices);
		});
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Rate limits"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionNoticesLimits,
		{ u"flood"_q, u"wait"_q, u"countdown"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Unread counters"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionHideCounters,
		{ u"badge"_q, u"unread"_q },
		{},
		[&] {
			AddOptionToggle(
				builder,
				::Tele::kOptionHideFolderCounters,
				{ u"filters"_q },
				::Tele::kOptionHideCounters);
			AddOptionToggle(
				builder,
				::Tele::kOptionHideAppCounter,
				{ u"dock"_q, u"icon"_q },
				::Tele::kOptionHideCounters);
			AddOptionToggle(
				builder,
				::Tele::kOptionCounterSkipArchive,
				{ u"archived"_q },
				::Tele::kOptionHideCounters);
		});
	AddOptionToggle(
		builder,
		::Tele::kOptionCounterAccounts,
		{ u"unread"_q, u"badge"_q, u"multiple accounts"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Online notifications"_q);
	AddOnlineNotify(builder);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Muting"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionSilenceChats,
		{ u"mute"_q, u"notifications"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionMuteFolders,
		{ u"filters"_q, u"notifications"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Silent messages"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionSilentPerChat,
		{ u"sound"_q, u"notification"_q, u"silent"_q });
	AddSkip(builder);
}

void FillMenus(SectionBuilder &builder) {
	AddSkip(builder);
	AddGroupTitle(builder, u"Menus"_q);
	AddMessageMenu(builder);
	AddOptionToggle(
		builder,
		::Tele::kOptionSideMenuRightClick,
		{ u"main menu"_q, u"hamburger"_q, u"rename"_q, u"hide"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Menu items"_q);
	AddOptionToggle(builder, ::Tele::kOptionJumpToFirst);
	AddOptionToggle(
		builder,
		::Tele::kOptionRemoveMyMessages,
		{ u"delete"_q, u"clear"_q });
	AddOptionToggle(builder, ::Tele::kOptionMessageIdMenu);
	AddOptionToggle(builder, ::Tele::kOptionViewAsTl);
	AddOptionToggle(builder, ::Tele::kOptionCopyEmojiId);
	AddOptionToggle(
		builder,
		::Tele::kOptionCopyFilePath,
		{ u"path"_q, u"folder"_q, u"download"_q });
	AddOptionToggle(builder, ::Tele::kOptionCopyMarkdown);
	AddOptionToggle(
		builder,
		::Tele::kOptionRestrictMenu,
		{ u"mute"_q, u"ban"_q, u"permissions"_q, u"admin"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionRmbBesideBubble,
		{ u"right click"_q, u"context"_q });
	AddOptionToggle(builder, ::Tele::kOptionShot);
	AddSkip(builder);
}

void AddLocalPasswordAction(SectionBuilder &builder, const char id[]) {
	auto &option = base::options::lookup<bool>(id);
	const auto name = ::Tele::Lower(option.name());
	WithParent(builder, option.id(), name, ::Tele::kOptionLocalPassword, [&] {
		if (!Shown(option.id())) {
			return;
		}
		builder.add([&](const WidgetContext &ctx) {
			const auto controller = ctx.controller;
			auto result = object_ptr<Button>(
				ctx.container,
				rpl::single(name),
				st::settingsButtonNoIcon);
			const auto button = result.data();
			const auto reverts = button->lifetime().make_state<
				rpl::event_stream<bool>>();
			button->toggleOn(rpl::merge(
				rpl::single(
					rpl::empty
				) | rpl::then(
					option.changes()
				) | rpl::map([&option] {
					return option.value();
				}),
				reverts->events()));
			button->toggledChanges(
			) | rpl::filter([&option](bool toggled) {
				return (toggled != option.value());
			}) | rpl::on_next([=, &option](bool toggled) {
				if (toggled) {
					option.set(true);
					return;
				}
				reverts->fire(true);
				::Tele::ConfirmLocalPassword(controller->uiShow(), [&option] {
					option.set(false);
				});
			}, button->lifetime());
			SetupLink(button, option.id());
			return SectionBuilder::WidgetToAdd{
				.widget = std::move(result),
				.align = style::al_justify,
			};
		}, [&] {
			return SearchEntry{
				.id = option.id(),
				.title = name,
				.keywords = { u"local password"_q, option.name() },
			};
		});
	});
}

void AddLocalPassword(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto id = QString::fromLatin1(::Tele::kOptionLocalPassword);
	const auto description = ::Tele::Lower(u"Asked before stars are spent "
		"or gifts leave your account, kept on this device only."_q);
	const auto button = AddButton(builder, {
		.id = id,
		.title = rpl::single(::Tele::Lower(u"Local password"_q)),
		.st = &st::settingsButtonNoIcon,
		.label = ::Tele::LocalPasswordSetValue(
		) | rpl::map([](bool set) {
			return ::Tele::Lower(set ? u"on"_q : u"off"_q);
		}),
		.onClick = [=] {
			controller->show(
				Box(::Tele::LocalPasswordBox, controller->uiShow()));
		},
		.keywords = {
			description,
			u"pin"_q,
			u"passcode"_q,
			u"2fa"_q,
			u"lock"_q,
			u"Local password"_q,
		},
	});
	if (button) {
		SetupLink(button, id);
	}
	AddAbout(builder, id, description);
	for (const auto option : {
		::Tele::kOptionLocalPasswordTransfer,
		::Tele::kOptionLocalPasswordConvert,
		::Tele::kOptionLocalPasswordSell,
		::Tele::kOptionLocalPasswordUpgrade,
		::Tele::kOptionLocalPasswordBuy,
		::Tele::kOptionLocalPasswordSend,
		::Tele::kOptionLocalPasswordReactions,
		::Tele::kOptionLocalPasswordPaidMedia,
		::Tele::kOptionLocalPasswordPaidMessages,
		::Tele::kOptionLocalPasswordSubscriptions,
		::Tele::kOptionLocalPasswordBotPayments,
		::Tele::kOptionLocalPasswordStaking,
		::Tele::kOptionLocalPasswordGrams,
	}) {
		AddLocalPasswordAction(builder, option);
	}
}

void FillPrivacy(SectionBuilder &builder) {
	AddSkip(builder);
	AddGroupTitle(builder, u"Ghost mode"_q);
	AddGhostPreview(builder);
	AddOptionToggle(builder, ::Tele::kOptionGhost);
	AddOptionToggle(
		builder,
		::Tele::kOptionGhostRead,
		{},
		{ GhostSwitches() },
		[&] {
			AddOptionToggle(
				builder,
				::Tele::kOptionGhostReadOnReply,
				{},
				::Tele::kOptionGhostRead);
		});
	AddOptionToggle(
		builder,
		::Tele::kOptionGhostTyping,
		{},
		{ GhostSwitches() });
	AddOptionToggle(
		builder,
		::Tele::kOptionGhostOnline,
		{},
		::Tele::kOptionGhost);
	AddOptionToggle(
		builder,
		::Tele::kOptionGhostSchedule,
		{},
		{ GhostSwitches() },
		[&] {
			AddOptionToggle(
				builder,
				::Tele::kOptionGhostSchedulePending,
				{ u"pending"_q, u"send now"_q, u"cancel"_q },
				::Tele::kOptionGhostSchedule);
		});
	AddOptionToggle(builder, ::Tele::kOptionGhostStories, {}, {
		::Tele::kOptionGhost,
		Off(::Tele::kOptionHideStories),
		Off(::Tele::kOptionInvisibleStories),
	});
	AddOptionToggle(builder, ::Tele::kOptionGhostInMenu);
	AddGhostChats(builder);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Statistics"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionNoReadMetrics,
		{ u"metrics"_q, u"analytics"_q, u"views"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Stories"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionHideStories,
		{ u"rings"_q, u"userpics"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionInvisibleStories,
		{},
		{ Off(::Tele::kOptionHideStories) });
	AddOptionToggle(
		builder,
		::Tele::kOptionHideBotPreviews,
		{ u"bots"_q, u"screenshots"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Drafts"_q);
	AddLocalDrafts(builder);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Ignoring"_q);
	AddIgnoredUsers(builder);
	AddHiddenWords(builder);
	AddOptionToggle(builder, ::Tele::kOptionHideIgnored);
	AddOptionToggle(
		builder,
		::Tele::kOptionMuteIgnored,
		{ u"notifications"_q, u"silent"_q, u"hidden words"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionIgnoreInMenu,
		{ u"right click"_q, u"block"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Screen capture"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionAllowScreenCapture,
		{ u"screenshot"_q, u"recording"_q, u"sharing"_q, u"obs"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionScreenshotSecretMedia,
		{},
		{ Off(::Tele::kOptionAllowScreenCapture) });
	AddOptionToggle(
		builder,
		::Tele::kOptionStreamerMode,
		{ u"obs"_q, u"stream"_q, u"notifications"_q, u"phone"_q });
	if (!Platform::ScreenshotProtectionSupported()) {
		AddAbout(
			builder,
			::Tele::kOptionStreamerMode,
			::Tele::Lower(
				u"Screen capture can't be blocked on this system."_q));
	}
	AddOptionToggle(builder, ::Tele::kOptionStreamerModeInMenu);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Local password"_q);
	AddLocalPassword(builder);
	AddSkip(builder);
}

void AddProfilePreview(SectionBuilder &builder) {
	if (Picked) {
		return;
	}
	builder.add([&](const WidgetContext &ctx) {
		const auto &padding = st::settingsButtonNoIcon.padding;
		return SectionBuilder::WidgetToAdd{
			.widget = ::Tele::CreateProfilePreview(
				ctx.container,
				ctx.controller),
			.margin = { padding.left(), 0, padding.right(), 0 },
			.align = style::al_justify,
		};
	});
	builder.addSkip();
}

void FillProfiles(SectionBuilder &builder) {
	AddSkip(builder);
	AddGroupTitle(builder, u"Peer IDs"_q);
	AddProfilePreview(builder);
	AddOptionToggle(
		builder,
		::Info::Profile::kOptionShowPeerIdBelowAbout,
		{},
		{},
		[&] {
			AddOptionToggle(
				builder,
				::Tele::kOptionPeerIdsWithoutSpaces,
				{},
				::Info::Profile::kOptionShowPeerIdBelowAbout);
			AddOptionToggle(
				builder,
				::Tele::kOptionBotApiPeerIds,
				{},
				::Info::Profile::kOptionShowPeerIdBelowAbout);
		});
	AddOptionToggle(
		builder,
		::Tele::kOptionStickerSetOwner,
		{ u"sticker"_q, u"emoji"_q, u"author"_q, u"creator"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Profiles"_q);
	AddOptionToggle(builder, ::Tele::kOptionShowDc, { u"dc"_q });
	AddOptionToggle(builder, ::Tele::kOptionMergeIdDc, {}, {
		::Tele::kOptionShowDc,
		::Info::Profile::kOptionShowPeerIdBelowAbout,
	});
	AddOptionToggle(
		builder,
		::Tele::kOptionMediaUploadDate,
		{ u"date"_q, u"forward"_q, u"original"_q, u"media viewer"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionMutualContactMark,
		{ u"contact"_q, u"mutual"_q, u"friend"_q });
	AddOptionToggle(builder, ::Tele::kOptionNoPhoneInHeader);
	AddOptionToggle(
		builder,
		::Tele::kOptionHidePhoneInProfile,
		{ u"mobile"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionPeekLastSeen,
		{ u"last seen"_q, u"online"_q, u"status"_q, u"privacy"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionObservedActivity,
		{ u"last seen"_q, u"online"_q, u"status"_q, u"activity"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionTypingHiddenLastSeen,
		{ u"typing"_q, u"last seen"_q, u"chat list"_q });
	AddOptionToggle(builder, ::Tele::kOptionNftPurchasePrice);
	AddLocalNames(builder);
	AddOptionToggle(
		builder,
		::Tele::kOptionLocalNameMenu,
		{ u"custom name"_q, u"nickname"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionInvisibleNames,
		{ u"blank name"_q, u"empty name"_q, u"invisible"_q, u"username"_q },
		{},
		[&] {
			AddButtonChoice(
				builder,
				::Tele::kOptionInvisibleNamesFallback,
				::Tele::InvisibleNamesFallback,
				::Tele::SetInvisibleNamesFallback,
				::Tele::InvisibleNamesFallbackValue,
				{
					{ QString(), u"Phrase"_q },
					{ u"id"_q, u"ID"_q },
				},
				{ u"no username"_q, u"unknown name"_q },
				::Tele::kOptionInvisibleNames);
			AddInvisibleNamesPhrase(builder);
			AddInvisibleNamesPreview(builder);
		});
	AddOptionToggle(
		builder,
		::Tele::kOptionShowHiddenChars,
		{ u"invisible"_q, u"unicode"_q, u"zero width"_q, u"blank"_q });
	AddHiddenCharsPreview(builder);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Appearance"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionProfilePhotoBg,
		{ u"blur"_q, u"avatar"_q, u"cover"_q, u"background"_q },
		{},
		[&] {
			AddOptionToggle(
				builder,
				::Tele::kOptionProfilePhotoBgWhole,
				{ u"color"_q, u"colour"_q, u"sections"_q, u"shared media"_q },
				::Tele::kOptionProfilePhotoBg);
		});
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Gifts"_q);
	AddOptionToggle(builder, ::Tele::kOptionShowGiftIds);
	AddOptionToggle(builder, ::Tele::kOptionShowRegularGiftIds);
	AddOptionToggle(
		builder,
		::Tele::kOptionGiftQuantity,
		{ u"quantity"_q, u"multiple"_q, u"bulk"_q });
	AddOptionToggle(builder, ::Tele::kOptionSeeTgButton);
	AddOptionToggle(
		builder,
		::Tele::kOptionGiftSearch,
		{ u"filter"_q, u"model"_q, u"backdrop"_q, u"symbol"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionNoCollectibleTooltip,
		{ u"gift"_q, u"emoji status"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionGiftHiddenDim,
		{ u"unsaved"_q, u"profile"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionGiftSelect,
		{ u"bulk"_q, u"hide"_q, u"transfer"_q, u"pin"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionHideGiftOffers,
		{ u"offer"_q, u"grams"_q, u"on-chain"_q });
	AddGiftStudio(builder);
	AddGiftGrid(builder);
	AddOptionToggle(
		builder,
		::Tele::kOptionGiftStudioMenu,
		{ u"open in gift studio"_q, u"menu"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionGiftStudioMainMenu,
		{ u"sidebar"_q, u"left menu"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionGiftFakeUpgrade,
		{ u"upgrade"_q, u"roll"_q, u"simulator"_q });
	AddSkip(builder);
}

void FillBots(SectionBuilder &builder) {
	AddSkip(builder);
	AddOptionToggle(builder, ::Tele::kOptionButtonPayloads);
	AddOptionToggle(
		builder,
		::Tele::kOptionCopyButtonData,
		{ u"callback"_q, u"clipboard"_q });
	AddOptionToggle(builder, ::Tele::kOptionInlineWithoutVia);
	AddOptionToggle(
		builder,
		::Tele::kOptionInlineAsText,
		{ u"inline bot"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionStartParam,
		{ u"deep link"_q, u"payload"_q, u"referral"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionHideBotEdited,
		{ u"edited"_q, u"bot"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionTrustedAppLinks,
		{ u"mini app"_q, u"terms"_q, u"confirm"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionWebAppsNoFullscreen,
		{ u"mini app"_q, u"web app"_q, u"fullscreen"_q });
	AddSkip(builder);
}

void OpenFolder(
		not_null<Window::SessionController*> controller,
		const QString &path) {
#ifdef DESKTOP_APP_MOBILE
	if (const auto files = ::Tele::DebugLogsToShare(); !files.isEmpty()) {
		Platform::MediaPicker::Share(files);
#else // DESKTOP_APP_MOBILE
	if (QDir(path).exists()) {
		QDesktopServices::openUrl(QUrl::fromLocalFile(path));
#endif // DESKTOP_APP_MOBILE
	} else {
		controller->showToast(::Tele::Lower(
			u"There are no debug logs yet, turn them on first."_q));
	}
}

void AddDebugLogs(SectionBuilder &builder) {
	if (!Shown(u"tele-debug-logs"_q)) {
		return;
	}
	const auto name = ::Tele::Lower(u"Debug logs"_q);
	const auto description = ::Tele::Lower(
		u"Turning them off restarts the app."_q);
	builder.add([&](const WidgetContext &ctx) {
		const auto controller = ctx.controller;
		auto row = CreateOptionRow(ctx.container, name, description);
		const auto button = row.button;
		const auto state = button->lifetime().make_state<
			rpl::variable<bool>>(Logs::DebugEnabled());
		button->toggleOn(state->value());
		button->toggledChanges(
		) | rpl::filter([](bool toggled) {
			return (toggled != Logs::DebugEnabled());
		}) | rpl::on_next([=] {
			const auto text = Logs::DebugEnabled()
				? u"Do you want to disable DEBUG logs?"_q
				: u"Do you want to enable DEBUG logs?\n\n"
					"All network events will be logged."_q;
			auto box = Ui::MakeConfirmBox({
				.text = ::Tele::Lower(text),
				.confirmed = [](Fn<void()> close) {
					Core::App().switchDebugMode();
					close();
				},
			});
			const auto weak = base::make_weak(button);
			box->boxClosing() | rpl::on_next([=] {
				if (weak) {
					state->force_assign(Logs::DebugEnabled());
				}
			}, box->lifetime());
			controller->show(std::move(box));
		}, button->lifetime());
		SetupLink(button, u"tele-debug-logs"_q);
		return SectionBuilder::WidgetToAdd{
			.widget = std::move(row.widget),
			.align = style::al_justify,
		};
	}, [&] {
		return SearchEntry{
			.id = u"tele-debug-logs"_q,
			.title = name,
			.keywords = {
				description,
				u"debugmode"_q,
				u"network"_q,
				u"debuglogs"_q,
				u"Debug logs"_q,
			},
		};
	});
}

void AddLogFolders(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto logs = AddButton(builder, {
		.id = u"tele-open-logs"_q,
		.title = rpl::single(::Tele::Lower(u"Open the logs folder"_q)),
		.st = &st::settingsButtonNoIcon,
		.onClick = [=] {
			OpenFolder(controller, ::Tele::DebugLogsFolder());
		},
		.keywords = {
			u"viewlogs"_q,
			u"debuglogs"_q,
			u"mtp"_q,
			u"Open the logs folder"_q,
		},
	});
	if (logs) {
		SetupLink(logs, u"tele-open-logs"_q);
	}
	const auto folder = AddButton(builder, {
		.id = u"tele-open-folder"_q,
		.title = rpl::single(::Tele::Lower(u"Open the tele folder"_q)),
		.st = &st::settingsButtonNoIcon,
		.onClick = [=] {
			OpenFolder(controller, cWorkingDir());
		},
		.keywords = {
			u"tdata"_q,
			u"working"_q,
			u"log.txt"_q,
			u"Open the tele folder"_q,
		},
	});
	if (folder) {
		SetupLink(folder, u"tele-open-folder"_q);
	}
}

void AddClearLogs(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto button = AddButton(builder, {
		.id = u"tele-clear-logs"_q,
		.title = rpl::single(::Tele::Lower(u"Clear logs"_q)),
		.st = &st::settingsButtonNoIcon,
		.label = rpl::single(rpl::empty_value()) | rpl::then(
			::Tele::DebugLogsCleared()
		) | rpl::map([] {
			return ::Tele::DebugLogsLabel(::Tele::CountDebugLogs());
		}),
		.onClick = [=] {
			const auto info = ::Tele::CountDebugLogs();
			if (!info.files) {
				controller->showToast(::Tele::NothingToClearText(info));
				return;
			}
			controller->show(Ui::MakeConfirmBox({
				.text = ::Tele::ClearDebugLogsQuestion(info),
				.confirmed = [=](Fn<void()> close) {
					::Tele::ClearDebugLogs(crl::guard(controller, [=](
							QString text) {
						controller->showToast(text);
					}));
					close();
				},
				.confirmText = ::Tele::Lower(u"Clear"_q),
				.confirmStyle = &st::attentionBoxButton,
			}));
		},
		.keywords = {
			u"delete"_q,
			u"remove"_q,
			u"debuglogs"_q,
			u"Clear logs"_q,
		},
	});
	if (button) {
		SetupLink(button, u"tele-clear-logs"_q);
	}
}

void AddMtpInspector(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto entries = ::Tele::MtpLog::kMaxEntries;
	const auto description = ::Tele::Lower(::Tele::Plural(
		u"Reads the newest %1 MB of mtp logs, up to %2 entry."_q,
		u"Reads the newest %1 MB of mtp logs, up to %2 entries."_q,
		entries)
	).arg(::Tele::MtpLog::kMaxBytes / (1024 * 1024)).arg(entries);
	const auto button = AddButton(builder, {
		.id = u"tele-mtp-inspector"_q,
		.title = rpl::single(::Tele::Lower(u"MTProto inspector"_q)),
		.st = &st::settingsButtonNoIcon,
		.label = rpl::single(rpl::empty_value()) | rpl::then(
			::Tele::DebugLogsCleared()
		) | rpl::map([] {
			const auto count = ::Tele::CountMtpLogFiles();
			return count
				? ::Tele::Lower(::Tele::Plural(
					u"%1 file"_q,
					u"%1 files"_q,
					count)).arg(count)
				: ::Tele::Lower(u"No logs"_q);
		}),
		.onClick = [=] {
			if (::Tele::CountMtpLogFiles()) {
				::Tele::ShowMtpInspector(controller->uiShow());
			} else {
				controller->showToast(::Tele::Lower(u"There are no mtproto "
					"logs yet, turn on debug logs and use the app for a bit."_q));
			}
		},
		.keywords = {
			description,
			u"mtp"_q,
			u"tl"_q,
			u"schema"_q,
			u"requests"_q,
			u"MTProto inspector"_q,
		},
	});
	if (button) {
		SetupLink(button, u"tele-mtp-inspector"_q);
	}
	AddAbout(builder, u"tele-mtp-inspector"_q, description);
}

void AddMtpConsole(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto description = ::Tele::Lower(u"Calls any API method as this "
		"account, Ctrl+Alt+M opens it from any window."_q);
	const auto button = AddButton(builder, {
		.id = u"tele-mtp-console"_q,
		.title = rpl::single(::Tele::Lower(u"MTProto console"_q)),
		.st = &st::settingsButtonNoIcon,
		.onClick = [=] {
			::Tele::ShowMtpConsole(controller->uiShow());
		},
		.keywords = {
			description,
			u"mtp"_q,
			u"tl"_q,
			u"api"_q,
			u"invoke"_q,
			u"methods"_q,
			u"requests"_q,
			u"MTProto console"_q,
		},
	});
	if (button) {
		SetupLink(button, u"tele-mtp-console"_q);
	}
	AddAbout(builder, u"tele-mtp-console"_q, description);
}

void AddScripts(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto button = builder.addButton({
		.id = u"tele-scripts"_q,
		.title = rpl::single(::Tele::Lower(u"Scripts"_q) + u" \u03B2"_q),
		.icon = { &st::menuIconBotCommands },
		.onClick = [=] {
			::Tele::Scripting::ShowScriptsManager(controller);
		},
		.keywords = {
			u"scripts"_q,
			u"plugins"_q,
			u"javascript"_q,
			u"typescript"_q,
			u"js"_q,
			u"ts"_q,
			u"beta"_q,
		},
	});
	if (button) {
		SetupLink(button, u"tele-scripts"_q);
	}
}

void FillDebug(SectionBuilder &builder) {
	AddSkip(builder);
	AddGroupTitle(builder, u"Logs"_q);
	AddDebugLogs(builder);
	AddLogFolders(builder);
	AddClearLogs(builder);
	AddOptionToggle(
		builder,
		::Tele::kOptionScrollStats,
		{ u"fps"_q, u"frame rate"_q, u"smooth scroll"_q, u"wheel"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"MTProto"_q);
	AddMtpInspector(builder);
	AddMtpConsole(builder);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Fonts"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionClassicOpenSans,
		{ u"font"_q, u"open sans"_q, u"letters"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionFontFix,
		{ u"font family"_q, u"cut off"_q, u"directwrite"_q, u"google sans"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Experimental"_q);
	AddOptionToggle(
		builder,
		::Tele::kOptionForceWallet,
		{ u"money"_q, u"ton"_q, u"crypto"_q, u"gram"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionWalletRotate,
		{ u"wallet"_q, u"recovery phrase"_q, u"key rotation"_q, u"words"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionWalletPrivateKeys,
		{ u"wallet"_q, u"private key"_q, u"hex"_q, u"vanity"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionWalletCopyWords,
		{ u"wallet"_q, u"secret words"_q, u"copy"_q, u"recovery phrase"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionWalletKeepOld,
		{ u"wallet"_q, u"old wallet"_q, u"switch now"_q, u"parked"_q });
	AddOptionToggle(
		builder,
		::Tele::kOptionSecretChats,
		{ u"secret chat"_q, u"encrypted"_q, u"e2e"_q, u"freshgram"_q });
	AddSkip(builder);
}

void AddBackup(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto add = [&](
			const QString &id,
			const QString &title,
			void (*box)(not_null<Ui::GenericBox*>),
			QStringList keywords) {
		keywords.push_back(title);
		const auto button = AddButton(builder, {
			.id = id,
			.title = rpl::single(::Tele::Lower(title)),
			.st = &st::settingsButtonNoIcon,
			.onClick = [=] {
				controller->show(Box(box));
			},
			.keywords = std::move(keywords),
		});
		if (button) {
			SetupLink(button, id);
		}
	};
	add(
		u"tele-export-settings"_q,
		u"Export settings..."_q,
		::Tele::ExportSettingsBox,
		{ u"backup"_q, u"share"_q, u"save"_q, u"file"_q });
	add(
		u"tele-import-settings"_q,
		u"Import settings..."_q,
		::Tele::ImportSettingsBox,
		{ u"backup"_q, u"restore"_q, u"load"_q, u"file"_q });
}

[[nodiscard]] int LowercaseHeight(const style::font &font) {
	return -QFontMetrics(font->f).tightBoundingRect(u"x"_q).top();
}

[[nodiscard]] not_null<Ui::RpWidget*> CreateNewPill(
		not_null<Ui::RpWidget*> parent) {
	const auto &st = st::settingsPremiumNewBadge;
	const auto &base = st::settingsPremiumNewBadgePadding;
	const auto font = st.style.font;
	const auto vertical = base.top() + base.bottom();
	const auto shift = font->height
		- 2 * font->ascent
		+ LowercaseHeight(font);
	const auto top = std::clamp((vertical + shift) / 2, 0, vertical);
	const auto padding = style::margins(
		base.left(),
		top,
		base.right(),
		vertical - top);
	const auto badge = Ui::CreateChild<Ui::PaddingWrap<Ui::FlatLabel>>(
		parent.get(),
		object_ptr<Ui::FlatLabel>(
			parent,
			::Tele::Lower(u"NEW"_q),
			st),
		padding);
	badge->show();
	badge->setAttribute(Qt::WA_TransparentForMouseEvents);
	badge->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(badge);
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBgActive);
		const auto radius = base.left();
		p.drawRoundedRect(badge->rect(), radius, radius);
	}, badge->lifetime());
	return badge;
}

[[nodiscard]] int NewPillTop(
		const style::font &font,
		int lineTop,
		not_null<Ui::RpWidget*> pill) {
	return lineTop
		+ font->ascent
		- (LowercaseHeight(font) + pill->height()) / 2;
}

void AddNewBadge(not_null<Button*> button, const QString &title) {
	const auto badge = CreateNewPill(button);
	rpl::combine(
		button->widthValue(),
		::Tele::NewSettingsSeenValue()
	) | rpl::on_next([=](int width, bool seen) {
		const auto &st = st::settingsButton;
		const auto left = st.padding.left()
			+ st.style.font->width(title)
			+ st.style.font->spacew;
		const auto available = width - left - st.padding.right();
		badge->setVisible(!seen && available >= badge->width());
		if (!badge->isHidden()) {
			const auto top = NewPillTop(
				st.style.font,
				st.padding.top(),
				badge);
			badge->moveToLeft(left, top, width);
		}
	}, badge->lifetime());
}

void AddNewEntry(SectionBuilder &builder) {
	const auto showOther = builder.showOther();
	const auto title = ::Tele::Lower(u"What's new"_q);
	const auto button = builder.addButton({
		.id = kNewId,
		.title = rpl::single(title),
		.icon = { &st::menuIconStar },
		.onClick = [=] {
			showOther(NewSection::Id());
		},
		.keywords = {
			u"what's new"_q,
			u"changelog"_q,
			u"new"_q,
			u"update"_q,
			u"features"_q,
		},
	});
	if (button) {
		if (!::Tele::NewSettings().empty()) {
			AddNewBadge(button, title);
		}
		SetupCopyLink(button, NewSection::Id(), QString());
	}
	AddGroupDivider(builder);
}

void AddSupport(SectionBuilder &builder) {
	const auto controller = builder.controller();
	const auto id = u"tele-support"_q;
	AddSkip(builder);
	const auto button = AddButton(builder, {
		.id = id,
		.title = rpl::single(::Tele::Lower(u"Support"_q)),
		.icon = { &st::menuIconFaq },
		.onClick = [=] {
			::Tele::OpenSupportApp(controller);
		},
		.keywords = {
			u"support"_q,
			u"help"_q,
			u"bug"_q,
			u"report"_q,
			u"feedback"_q,
			u"question"_q,
		},
	});
	if (button) {
		SetupLink(button, id);
	}
	AddSkip(builder);
}

void FillRoot(SectionBuilder &builder) {
	if (!Picked) {
		builder.addSkip();
		AddNewEntry(builder);
		for (const auto &category : Categories()) {
			const auto button = builder.addSectionButton({
				.title = rpl::single(::Tele::Lower(category.title)),
				.targetSection = category.id,
				.icon = { category.icon },
				.keywords = category.keywords,
			});
			if (button) {
				SetupCopyLink(button, category.id, QString());
			}
		}
		AddScripts(builder);
	}
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Server"_q);
	AddServer(builder);
	AddOptionToggle(
		builder,
		::Tele::kOptionServerUsernames,
		{},
		::Tele::kOptionServerUrl);
	AddOptionToggle(
		builder,
		::Tele::kOptionNoticesServer,
		{},
		::Tele::kOptionServerUrl);
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Backup"_q);
	AddBackup(builder);
	AddOptionToggle(
		builder,
		::Tele::kOptionBigExport,
		{ u"export"_q, u"html"_q, u"download"_q });
	AddGroupDivider(builder);
	AddGroupTitle(builder, u"Updates"_q);
	AddUpdates(builder);
	AddSupport(builder);
}

[[nodiscard]] std::vector<Category> MakeCategories() {
	auto result = std::vector<Category>();
	const auto add = [&](
			QString path,
			QString title,
			const style::icon &icon,
			QStringList keywords,
			void (*fill)(SectionBuilder&)) {
		const auto id = Type(std::make_shared<CategoryFactory>(
			int(result.size())));
		auto meta = SectionMeta{
			.id = id,
			.parentId = TeleSection::Id(),
			.icon = &icon,
			.titleText = [=] { return ::Tele::Lower(title); },
		};
		keywords.push_back(title);
		result.push_back({
			.path = std::move(path),
			.title = std::move(title),
			.icon = &icon,
			.keywords = std::move(keywords),
			.id = id,
			.fill = fill,
			.helper = std::make_unique<BuildHelper>(std::move(meta), fill),
		});
	};
	add(
		u"interface"_q,
		u"Interface"_q,
		st::menuIconPalette,
		{ u"title"_q, u"lowercase"_q, u"scale"_q, u"chat list"_q },
		FillInterface);
	add(
		u"chats"_q,
		u"Chats"_q,
		st::menuIconChats,
		{ u"badges"_q, u"userpics"_q, u"sponsored"_q, u"gestures"_q },
		FillChats);
	add(
		u"messages"_q,
		u"Messages"_q,
		st::menuIconChatBubble,
		{ u"deleted"_q, u"edited"_q, u"bookmarks"_q, u"links"_q },
		FillMessages);
	add(
		u"sending"_q,
		u"Sending"_q,
		st::menuIconSend,
		{ u"uploads"_q, u"drafts"_q, u"scheduled"_q, u"confirm"_q },
		FillSending);
	add(
		u"notifications"_q,
		u"Notifications"_q,
		st::menuIconNotifications,
		{ u"unread"_q, u"counters"_q, u"online"_q, u"mute"_q },
		FillNotifications);
	add(
		u"menus"_q,
		u"Menus"_q,
		st::menuIconReorder,
		{ u"context"_q, u"right click"_q, u"message menu"_q },
		FillMenus);
	add(
		u"privacy"_q,
		u"Privacy"_q,
		st::menuIconStealth,
		{ u"ghost"_q, u"stories"_q, u"ignore"_q, u"online"_q },
		FillPrivacy);
	add(
		u"profiles"_q,
		u"Profiles and IDs"_q,
		st::menuIconProfile,
		{ u"id"_q, u"dc"_q, u"gifts"_q },
		FillProfiles);
	add(
		u"bots"_q,
		u"Bots"_q,
		st::menuIconBot,
		{ u"buttons"_q, u"callback"_q },
		FillBots);
	add(
		u"debug"_q,
		u"Debug"_q,
		st::menuIconExperimental,
		{ u"logs"_q, u"mtproto"_q, u"network"_q },
		FillDebug);
	return result;
}

const std::vector<Category> &Categories() {
	static const auto result = MakeCategories();
	return result;
}

[[nodiscard]] Type CategoryOf(
		not_null<::Main::Session*> session,
		const QString &id) {
	if (id.isEmpty()) {
		return nullptr;
	}
	const auto target = CurrentControlId(id);
	for (const auto &category : Categories()) {
		for (const auto &entry : category.helper->index(session)) {
			if (entry.id == target) {
				return category.id;
			}
		}
	}
	return nullptr;
}

const auto kMeta = BuildHelper({
	.id = TeleSection::Id(),
	.parentId = MainId(),
	.icon = &st::menuIconCustomize,
	.titleText = [] { return u"tele"_q; },
}, FillRoot);

[[maybe_unused]] const auto kCategoriesCount = Categories().size();

[[nodiscard]] QString CategoryId(const Category &category) {
	return u"tele/"_q + category.path;
}

void AddNewGroupDivider(SectionBuilder &builder, bool &first) {
	if (base::take(first)) {
		return;
	}
	builder.addSkip();
	builder.addDivider();
	builder.addSkip();
}

[[nodiscard]] NewPages CollectNewPages(not_null<::Main::Session*> session) {
	auto result = NewPages();
	const auto add = [&](
			const QString &title,
			Type section,
			const BuildHelper &helper,
			void (*fill)(SectionBuilder&)) {
		const auto index = int(result.list.size());
		auto page = NewPage{
			.title = title,
			.section = section,
			.fill = fill,
		};
		for (const auto &entry : helper.index(session)) {
			if (!entry.id.isEmpty()) {
				page.ids.push_back(entry.id);
				result.where[entry.id].emplace(index);
			}
		}
		result.list.push_back(std::move(page));
	};
	for (const auto &category : Categories()) {
		add(category.title, category.id, *category.helper, category.fill);
	}
	add(u"tele"_q, TeleSection::Id(), kMeta, FillRoot);
	return result;
}

[[nodiscard]] bool HasRelease(int version) {
	return ranges::contains(
		::Tele::ChangelogHistory(),
		version,
		&::Tele::ChangelogHistoryRelease::version);
}

[[nodiscard]] int DefaultNewVersion() {
	const auto build = ::Tele::BuildNumber();
	if (build > 0 && HasRelease(build)) {
		return build;
	}
	const auto &list = ::Tele::ChangelogHistory();
	return list.empty() ? 0 : list.front().version;
}

[[nodiscard]] int ReleaseWithOption(const QString &id) {
	if (id.isEmpty()) {
		return 0;
	}
	for (const auto &release : ::Tele::ChangelogHistory()) {
		for (const auto &item : release.items) {
			if (ranges::contains(item.options, id)) {
				return release.version;
			}
		}
	}
	return 0;
}

[[nodiscard]] QStringList QueryWords(const QString &query) {
	static const auto spaces = QRegularExpression(u"\\s+"_q);
	return query.split(spaces, Qt::SkipEmptyParts);
}

[[nodiscard]] bool NewMatches(
		const ::Tele::ChangelogHistoryItem &item,
		const QStringList &words) {
	const auto haystack = item.text
		+ '\n'
		+ item.where
		+ '\n'
		+ item.category;
	return ranges::all_of(words, [&](const QString &word) {
		return haystack.contains(word, Qt::CaseInsensitive);
	});
}

[[nodiscard]] TextWithEntities Highlighted(
		const QString &text,
		const QStringList &words) {
	auto found = std::vector<std::pair<int, int>>();
	for (const auto &word : words) {
		auto from = 0;
		while (true) {
			const auto index = text.indexOf(word, from, Qt::CaseInsensitive);
			if (index < 0) {
				break;
			}
			from = index + int(word.size());
			found.emplace_back(index, from);
		}
	}
	ranges::sort(found);
	auto result = TextWithEntities{ text };
	auto start = -1;
	auto till = -1;
	const auto flush = [&] {
		if (start < 0) {
			return;
		}
		const auto length = till - start;
		result.entities.push_back(
			EntityInText(EntityType::Semibold, start, length));
		result.entities.push_back(
			EntityInText(EntityType::Colorized, start, length));
	};
	for (const auto &[from, to] : found) {
		if (start >= 0 && from <= till) {
			till = std::max(till, to);
		} else {
			flush();
			start = from;
			till = to;
		}
	}
	flush();
	return result;
}

void AddSubRows(base::flat_set<QString> &ids, const QString &id) {
	for (const auto &[child, parent] : Parents()) {
		if (!parent.list.empty()
			&& SubRows().contains(child)
			&& QString::fromLatin1(parent.list.front().id) == id
			&& ids.emplace(child).second) {
			AddSubRows(ids, child);
		}
	}
}

[[nodiscard]] base::flat_set<QString> NewPicked(
		const std::vector<QString> &options) {
	auto result = base::flat_set<QString>(begin(options), end(options));
	for (const auto &id : options) {
		AddAncestors(result, id);
		AddSubRows(result, id);
	}
	return result;
}

void AddNewRows(
		SectionBuilder &builder,
		const NewPages &pages,
		const base::flat_set<QString> &picked) {
	auto indices = base::flat_set<int>();
	for (const auto &id : picked) {
		const auto i = pages.where.find(id);
		if (i != end(pages.where)) {
			for (const auto index : i->second) {
				indices.emplace(index);
			}
		}
	}
	Picked = &picked;
	for (const auto index : indices) {
		pages.list[index].fill(builder);
	}
	Picked = nullptr;
}

void AddNewText(
		SectionBuilder &builder,
		const TextWithEntities &text,
		const style::FlatLabel &st,
		QMargins margin,
		bool fresh) {
	builder.add([&](const WidgetContext &ctx) {
		auto result = object_ptr<Ui::VerticalLayout>(ctx.container);
		const auto raw = result.data();
		const auto label = raw->add(
			object_ptr<Ui::FlatLabel>(raw, st),
			margin);
		label->setMarkedText(text);
		if (fresh) {
			const auto badge = CreateNewPill(raw);
			rpl::combine(
				label->geometryValue(),
				raw->widthValue()
			) | rpl::on_next([=](QRect geometry, int outer) {
				const auto &st = st::settingsButtonNoIcon;
				const auto toggle = 2 * st.toggle.border
					+ st.toggle.diameter
					+ st.toggle.width;
				const auto center = outer - st.toggleSkip - toggle / 2;
				badge->moveToLeft(
					center - badge->width() / 2,
					NewPillTop(label->st().style.font, geometry.y(), badge),
					outer);
			}, badge->lifetime());
		}
		return SectionBuilder::WidgetToAdd{
			.widget = std::move(result),
			.align = style::al_justify,
		};
	}, nullptr);
}

struct NewBlock {
	std::vector<QString> options;
	std::vector<not_null<const ::Tele::ChangelogHistoryItem*>> items;
};

void AddNewRelease(
		SectionBuilder &builder,
		const NewPages &pages,
		const ::Tele::ChangelogHistoryRelease &release,
		const QStringList &words,
		const base::flat_set<QString> &fresh,
		base::flat_set<QString> &covered,
		bool &first) {
	auto blocks = std::vector<NewBlock>();
	auto plain = std::vector<not_null<const ::Tele::ChangelogHistoryItem*>>();
	for (const auto &item : release.items) {
		if (!NewMatches(item, words)) {
			continue;
		}
		auto options = std::vector<QString>();
		for (const auto &id : item.options) {
			if (pages.where.contains(id)) {
				options.push_back(id);
			}
		}
		if (options.empty()) {
			plain.push_back(&item);
			continue;
		}
		ranges::sort(options);
		options.erase(ranges::unique(options), end(options));
		const auto i = ranges::find(blocks, options, &NewBlock::options);
		if (i != end(blocks)) {
			i->items.push_back(&item);
		} else {
			blocks.push_back({ std::move(options), { &item } });
		}
	}
	const auto addTitle = [&](const QString &text) {
		AddNewGroupDivider(builder, first);
		const auto title = ::Tele::Lower(text);
		builder.addSubsectionTitle(rpl::single(words.isEmpty()
			? title
			: ::Tele::Lower(u"tele %1, %2"_q).arg(release.version).arg(title)));
	};
	if (!blocks.empty()) {
		addTitle(u"Settings"_q);
		for (const auto &block : blocks) {
			const auto picked = NewPicked(block.options);
			AddNewRows(builder, pages, picked);
			for (const auto &id : picked) {
				covered.emplace(id);
			}
			auto badge = ranges::any_of(block.options, [&](
					const QString &id) {
				return fresh.contains(id);
			});
			for (const auto item : block.items) {
				AddNewText(
					builder,
					Highlighted(::Tele::Lower(item->text), words),
					st::settingsExperimentalAbout,
					st::settingsExperimentalAboutPadding,
					base::take(badge));
			}
		}
	}
	if (!plain.empty()) {
		addTitle(u"Always on"_q);
		const auto &padding = st::settingsExperimentalAboutPadding;
		const auto margin = QMargins(
			padding.left(),
			padding.bottom() / 2,
			padding.left(),
			padding.bottom() / 2);
		for (const auto item : plain) {
			AddNewText(
				builder,
				Highlighted(::Tele::Lower(item->text), words),
				st::settingsExperimentalTitle,
				margin,
				false);
		}
	}
}

void AddFreshSettings(
		SectionBuilder &builder,
		const NewPages &pages,
		const base::flat_set<QString> &ids,
		bool &first) {
	if (ids.empty()) {
		return;
	}
	const auto controller = builder.controller();
	const auto showOther = builder.showOther();
	if (ids.contains(u"tele/messages"_q)) {
		AddNewGroupDivider(builder, first);
		builder.addSubsectionTitle(rpl::single(::Tele::Lower(u"Moved"_q)));
		builder.add([&](const WidgetContext &ctx) {
			return SectionBuilder::WidgetToAdd{
				.widget = object_ptr<Ui::FlatLabel>(
					ctx.container,
					::Tele::Lower(u"Chats and messages is now Chats, "
						"Messages, Sending, Notifications and Menus. Chat "
						"and profile options moved from Interface to Chats, "
						"unread counters to Notifications."_q),
					st::settingsExperimentalAbout),
				.margin = st::settingsExperimentalAboutPadding,
			};
		}, nullptr);
	}
	auto categories = std::vector<not_null<const Category*>>();
	for (const auto &category : Categories()) {
		if (ids.contains(CategoryId(category))) {
			categories.push_back(&category);
		}
	}
	if (!categories.empty()) {
		AddNewGroupDivider(builder, first);
		builder.addSubsectionTitle(rpl::single(
			::Tele::Lower(u"New pages"_q)));
		for (const auto &category : categories) {
			const auto button = builder.addSectionButton({
				.title = rpl::single(::Tele::Lower(category->title)),
				.targetSection = category->id,
				.icon = { category->icon },
			});
			if (button) {
				SetupCopyLink(button, category->id, QString());
			}
		}
	}
	for (const auto &page : pages.list) {
		auto picked = base::flat_set<QString>();
		auto highlight = QString();
		for (const auto &id : page.ids) {
			if (ids.contains(id)) {
				if (highlight.isEmpty()) {
					highlight = id;
				}
				picked.emplace(id);
			}
		}
		if (picked.empty()) {
			continue;
		}
		const auto children = std::vector<QString>(begin(picked), end(picked));
		for (const auto &id : children) {
			AddAncestors(picked, id);
		}
		AddNewGroupDivider(builder, first);
		builder.addSubsectionTitle(rpl::single(
			::Tele::Lower(u"New in %1"_q).arg(::Tele::Lower(page.title))));
		Picked = &picked;
		page.fill(builder);
		Picked = nullptr;
		const auto section = page.section;
		builder.addButton({
			.title = rpl::single(
				::Tele::Lower(u"Open %1"_q).arg(::Tele::Lower(page.title))),
			.st = &st::settingsButtonLightNoIcon,
			.onClick = [=] {
				controller->setHighlightControlId(highlight);
				showOther(section);
			},
		});
	}
}

void FillNew(
		SectionBuilder &builder,
		const NewPages &pages,
		int version,
		const QString &query) {
	const auto words = QueryWords(query);
	const auto &fresh = ::Tele::NewSettings();
	const auto freshIds = base::flat_set<QString>(begin(fresh), end(fresh));
	auto covered = base::flat_set<QString>();
	auto first = true;
	builder.addSkip();
	for (const auto &release : ::Tele::ChangelogHistory()) {
		if (words.isEmpty() && release.version != version) {
			continue;
		}
		AddNewRelease(
			builder,
			pages,
			release,
			words,
			freshIds,
			covered,
			first);
	}
	if (words.isEmpty() && version == DefaultNewVersion()) {
		auto rest = base::flat_set<QString>();
		for (const auto &id : fresh) {
			if (!covered.contains(id)) {
				rest.emplace(id);
			}
		}
		AddFreshSettings(builder, pages, rest, first);
	}
	if (first) {
		builder.add([&](const WidgetContext &ctx) {
			return SectionBuilder::WidgetToAdd{
				.widget = ::Tele::MakeMascotEmptyState(
					ctx.container,
					(words.isEmpty()
						? ::Tele::MascotFace::Look
						: ::Tele::MascotFace::Confused),
					(words.isEmpty()
						? rpl::producer<QString>(rpl::single(::Tele::Lower(
							u"No release notes yet."_q)))
						: tr::lng_search_tab_no_results()),
					st::settingsSearchNoResults),
				.margin = st::settingsSearchNoResultsPadding,
			};
		}, nullptr);
	}
	builder.addSkip();
}

NewSection::NewSection(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller)
, _pages(CollectNewPages(&controller->session())) {
	setupContent();
}

rpl::producer<QString> NewSection::title() {
	return rpl::single(::Tele::Lower(u"What's new"_q));
}

void NewSection::showFinished() {
	Section<NewSection>::showFinished();
	::Tele::MarkNewSettingsSeen();
	_playHeader();
	if (!_highlights) {
		return;
	}
	for (const auto &[id, entry] : *_highlights) {
		if (entry.widget) {
			controller()->checkHighlightControl(
				id,
				entry.widget,
				base::duplicate(entry.args));
		}
	}
}

void NewSection::setInnerFocus() {
	if (_searchField
		&& !Tele::Mobile::SkipAutoFocus(
			Ui::InFocusChain(_searchField))) {
		_searchField->setFocus();
	} else {
		setFocus();
	}
}

void NewSection::sectionSaveState(std::any &state) {
	state = NewSectionState{
		.version = _versionPicked ? _version : 0,
		.query = _query,
	};
}

void NewSection::sectionRestoreState(const std::any &state) {
	const auto saved = std::any_cast<NewSectionState>(&state);
	if (!saved) {
		return;
	}
	if (saved->version && HasRelease(saved->version)) {
		_version = saved->version;
		_versionPicked = true;
		if (_tabs) {
			_tabs->setActiveTab(QString::number(_version));
		}
	}
	_query = saved->query;
	if (_searchField) {
		_searchField->setText(_query);
	}
	if (_tabsWrap) {
		_tabsWrap->toggle(_query.isEmpty(), anim::type::instant);
	}
	_header->toggle(_query.isEmpty(), anim::type::instant);
	rebuild();
}

base::weak_qptr<Ui::RpWidget> NewSection::createPinnedToTop(
		not_null<QWidget*> parent) {
	const auto wrap = Ui::CreateChild<Ui::VerticalLayout>(parent.get());
	const auto skip = st::boxRowPadding.left() / 2;
	_tabsWrap = wrap->add(object_ptr<Ui::SlideWrap<Ui::SubTabs>>(
		wrap,
		object_ptr<Ui::SubTabs>(
			wrap,
			st::defaultSubTabs,
			Ui::SubTabs::Options{ .centered = true }),
		QMargins(0, skip, 0, skip)));
	_tabs = _tabsWrap->entity();
	refreshTabs();
	_tabsWrap->toggle(_query.isEmpty(), anim::type::instant);
	_tabs->activated(
	) | rpl::on_next([=](const QString &id) {
		pickVersion(id.toInt());
	}, _tabs->lifetime());
	auto search = CreateSectionSearchRow(wrap, _query);
	_searchController = std::move(search.controller);
	_searchField = search.field;
	const auto row = search.row;
	wrap->add(object_ptr<Ui::RpWidget>::fromRaw(row));
	_searchController->queryValue(
	) | rpl::on_next([=](const QString &query) {
		setQuery(query);
	}, row->lifetime());
	wrap->paintRequest(
	) | rpl::on_next([=](QRect clip) {
		QPainter(wrap).fillRect(clip, st::windowBg);
	}, wrap->lifetime());
	return base::make_weak(static_cast<Ui::RpWidget*>(wrap));
}

void NewSection::setupContent() {
	const auto root = Ui::CreateChild<Ui::VerticalLayout>(this);
	auto header = ::Tele::MakeHappyMascotHeader(root);
	_playHeader = std::move(header.play);
	_header = root->add(object_ptr<Ui::SlideWrap<Ui::RpWidget>>(
		root,
		std::move(header.widget)));
	_header->toggle(_query.isEmpty(), anim::type::instant);
	_content = root->add(object_ptr<Ui::VerticalLayout>(root));
	if (const auto version = ReleaseWithOption(
			controller()->highlightControlId())) {
		_version = version;
		_versionPicked = true;
	} else {
		_version = DefaultNewVersion();
	}
	::Tele::ChangelogHistoryChanges(
	) | rpl::on_next([=] {
		const auto was = _version;
		if (!_versionPicked) {
			_version = DefaultNewVersion();
		}
		refreshTabs();
		if (_version != was || !_query.isEmpty()) {
			rebuild();
		}
	}, lifetime());
	::Tele::RefreshChangelogHistory();
	rebuild();
	Ui::ResizeFitChild(this, root);
}

void NewSection::refreshTabs() {
	if (!_tabs) {
		return;
	}
	auto tabs = std::vector<Ui::SubTabs::Tab>();
	for (const auto &release : ::Tele::ChangelogHistory()) {
		tabs.push_back({
			.id = QString::number(release.version),
			.text = { ::Tele::Lower(u"tele %1"_q).arg(release.version) },
		});
	}
	_tabs->setTabs(std::move(tabs));
	if (HasRelease(_version)) {
		_tabs->setActiveTab(QString::number(_version));
	}
}

void NewSection::pickVersion(int version) {
	_versionPicked = true;
	if (_tabs) {
		_tabs->setActiveTab(QString::number(version));
	}
	if (_version != version) {
		_version = version;
		rebuild();
	}
}

void NewSection::setQuery(const QString &query) {
	const auto now = query.trimmed();
	if (_query == now) {
		return;
	}
	_query = now;
	if (_tabsWrap) {
		_tabsWrap->toggle(_query.isEmpty(), anim::type::normal);
	}
	_header->toggle(_query.isEmpty(), anim::type::instant);
	rebuild();
}

void NewSection::rebuild() {
	_highlights = std::make_unique<HighlightRegistry>();
	_content->clear();
	auto builder = SectionBuilder(WidgetContext{
		.container = _content,
		.controller = controller(),
		.showOther = showOtherMethod(),
		.isPaused = Window::PausedIn(
			controller(),
			Window::GifPauseReason::Layer),
		.highlights = _highlights.get(),
	});
	FillNew(builder, _pages, _version, _query);
	_content->resizeToWidth(width());
}

CategorySection::CategorySection(
	QWidget *parent,
	not_null<Window::SessionController*> controller,
	int index)
: AbstractSection(parent, controller)
, _index(index)
, _redirect(CategoryOf(
	&controller->session(),
	controller->highlightControlId())) {
	if (_redirect == Categories()[_index].id) {
		_redirect = nullptr;
	}
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, Categories()[_index].helper->build);
	Ui::ResizeFitChild(this, content);
}

Type CategorySection::id() const {
	return Categories()[_index].id;
}

rpl::producer<QString> CategorySection::title() {
	return rpl::single(::Tele::Lower(Categories()[_index].title));
}

void CategorySection::showFinished() {
	AbstractSection::showFinished();
	if (const auto target = base::take(_redirect)) {
		crl::on_main(this, [=] {
			showOther(target);
		});
	}
}

TeleSection::TeleSection(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller)
, _redirect(CategoryOf(
	&controller->session(),
	controller->highlightControlId())) {
	setupContent();
}

rpl::producer<QString> TeleSection::title() {
	return rpl::single(u"tele"_q);
}

void TeleSection::showFinished() {
	Section<TeleSection>::showFinished();
	if (const auto target = base::take(_redirect)) {
		crl::on_main(this, [=] {
			showOther(target);
		});
	}
}

void TeleSection::setInnerFocus() {
	if (_searchField
		&& !Tele::Mobile::SkipAutoFocus(
			Ui::InFocusChain(_searchField))) {
		_searchField->setFocus();
	} else {
		setFocus();
	}
}

void TeleSection::sectionSaveState(std::any &state) {
	const auto query = _searchController
		? _searchController->query()
		: _pendingQuery;
	if (!query.isEmpty()) {
		state = TeleSearchState{ query };
	}
}

void TeleSection::sectionRestoreState(const std::any &state) {
	const auto saved = std::any_cast<TeleSearchState>(&state);
	if (!saved || saved->query.isEmpty()) {
		return;
	} else if (_searchField) {
		_searchField->setText(saved->query);
	} else {
		_pendingQuery = saved->query;
	}
}

base::weak_qptr<Ui::RpWidget> TeleSection::createPinnedToTop(
		not_null<QWidget*> parent) {
	auto search = CreateSectionSearchRow(parent, base::take(_pendingQuery));
	_searchController = std::move(search.controller);
	_searchField = search.field;
	const auto row = search.row;
	_searchController->queryValue(
	) | rpl::on_next([=](const QString &query) {
		applyQuery(query);
	}, row->lifetime());
	_searchField->submits(
	) | rpl::on_next([=](Qt::KeyboardModifiers) {
		if (const auto open = _openFirst) {
			open();
		}
	}, row->lifetime());
	return base::make_weak(row);
}

void TeleSection::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	_main = content->add(object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
		content,
		object_ptr<Ui::VerticalLayout>(content)));
	_results = content->add(object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
		content,
		object_ptr<Ui::VerticalLayout>(content)));
	_results->hide(anim::type::instant);
	build(_main->entity(), kMeta.build);
	Ui::ResizeFitChild(this, content);
}

void TeleSection::buildIndex() {
	const auto session = &controller()->session();
	const auto push = [&](
			SearchEntry &&entry,
			const QString &subtitle,
			not_null<const style::icon*> icon) {
		auto text = entry.title;
		for (const auto &keyword : entry.keywords) {
			text += ' ' + keyword;
		}
		_index.push_back({
			.entry = std::move(entry),
			.terms = SearchWords(text),
			.subtitle = subtitle,
			.icon = icon,
		});
	};
	for (const auto &category : Categories()) {
		const auto add = [&](SearchEntry &&entry) {
			push(
				std::move(entry),
				::Tele::Lower(category.title),
				category.icon);
		};
		add({
			.title = ::Tele::Lower(category.title),
			.keywords = category.keywords,
			.section = category.id,
		});
		for (auto &entry : category.helper->index(session)) {
			add(std::move(entry));
		}
	}
	for (auto &entry : kMeta.index(session)) {
		if (entry.id == kNewId) {
			entry.id = QString();
			entry.section = NewSection::Id();
			push(std::move(entry), u"tele"_q, &st::menuIconStar);
		} else if (!entry.id.isEmpty()) {
			push(std::move(entry), u"tele"_q, &st::menuIconCustomize);
		}
	}
}

void TeleSection::applyQuery(const QString &query) {
	const auto words = SearchWords(query);
	const auto searching = !words.isEmpty();
	_main->toggle(!searching, anim::type::instant);
	_results->toggle(searching, anim::type::instant);
	const auto list = _results->entity();
	list->clear();
	_openFirst = nullptr;
	if (!searching) {
		return;
	} else if (_index.empty()) {
		buildIndex();
	}
	for (const auto &result : _index) {
		if (!MatchesWords(result.terms, words)) {
			continue;
		}
		const auto &entry = result.entry;
		const auto button = AddResultButton(
			list,
			entry.title,
			(entry.id.isEmpty() ? u"tele"_q : result.subtitle),
			result.icon);
		const auto id = entry.id;
		const auto section = entry.section;
		const auto open = [=] {
			if (!id.isEmpty()) {
				controller()->setHighlightControlId(id);
			}
			showOther(section);
		};
		button->addClickHandler(open);
		SetupCopyLink(button, section, id);
		if (!_openFirst) {
			_openFirst = open;
		}
	}
	if (!_openFirst) {
		list->add(
			::Tele::MakeMascotEmptyState(
				list,
				::Tele::MascotFace::Confused,
				tr::lng_search_tab_no_results(),
				st::settingsSearchNoResults),
			st::settingsSearchNoResultsPadding);
	}
	list->resizeToWidth(list->width());
}

struct WherePage {
	Type id;
	QString title;
	QString path;
	std::vector<SearchEntry> entries;
};

[[nodiscard]] QStringList WhereSegments(const QString &where) {
	auto result = QStringList();
	for (const auto &part : where.section(QChar(','), 0, 0).split(
			QChar(0x2192))) {
		result.push_back(part.trimmed());
	}
	return result;
}

[[nodiscard]] const SearchEntry *FindWhereEntry(
		const std::vector<SearchEntry> &entries,
		const QString &segment) {
	static const auto separators = QRegularExpression(u"[^a-z0-9]+"_q);
	const auto slug = segment.toLower().split(
		separators,
		Qt::SkipEmptyParts).join(QChar('-'));
	if (slug.isEmpty()) {
		return nullptr;
	}
	const auto id = u"tele-"_q + slug;
	const auto translated = ::Tele::Lower(segment.left(1).toUpper()
		+ segment.mid(1));
	const auto i = ranges::find_if(entries, [&](const SearchEntry &entry) {
		return (entry.id == id)
			|| !entry.title.compare(segment, Qt::CaseInsensitive)
			|| !entry.title.compare(translated, Qt::CaseInsensitive);
	});
	return (i != end(entries)) ? &*i : nullptr;
}

[[nodiscard]] QString WhereLink(
		const std::vector<WherePage> &pages,
		const std::vector<QString> &options,
		const QString &where) {
	const auto segments = WhereSegments(where);
	if (segments.front().compare(u"tele"_q, Qt::CaseInsensitive)) {
		return QString();
	}
	const auto optionOn = [&](const WherePage &page) {
		for (const auto &option : options) {
			const auto id = CurrentControlId(option);
			if (ranges::contains(page.entries, id, &SearchEntry::id)) {
				return Core::DeepLinks::SettingsDeepLink(page.id, id);
			}
		}
		return QString();
	};
	const auto category = (segments.size() > 1)
		? ranges::find_if(pages, [&](const WherePage &page) {
			return !page.path.isEmpty()
				&& (!page.title.compare(segments[1], Qt::CaseInsensitive)
					|| !page.path.compare(segments[1], Qt::CaseInsensitive));
		})
		: end(pages);
	const auto found = (category != end(pages));
	const auto &page = found ? *category : pages.back();
	if (auto link = optionOn(page); !link.isEmpty()) {
		return link;
	}
	for (auto i = int(segments.size()) - 1; i >= (found ? 2 : 1); --i) {
		if (const auto entry = FindWhereEntry(page.entries, segments[i])) {
			return Core::DeepLinks::SettingsDeepLink(page.id, entry->id);
		}
	}
	for (const auto &other : pages) {
		if (auto link = optionOn(other); !link.isEmpty()) {
			return link;
		}
	}
	return Core::DeepLinks::SettingsDeepLink(page.id, QString());
}

} // namespace

std::vector<std::pair<QString, Type>> TeleSettingsPaths() {
	auto result = std::vector<std::pair<QString, Type>>{
		{ u"tele"_q, TeleSection::Id() },
	};
	for (const auto &category : Categories()) {
		result.emplace_back(u"tele/"_q + category.path, category.id);
	}
	result.emplace_back(u"tele/new"_q, NewSection::Id());
	result.emplace_back(u"tele/server"_q, TeleSection::Id());
	result.emplace_back(u"tele/backup"_q, TeleSection::Id());
	result.emplace_back(u"tele/updates"_q, TeleSection::Id());
	return result;
}

std::vector<TeleSettingsPage> TeleSettingsPages() {
	auto result = std::vector<TeleSettingsPage>{
		{ u"tele"_q, u"tele"_q, &st::menuIconCustomize, TeleSection::Id() },
	};
	for (const auto &category : Categories()) {
		result.push_back({
			u"tele/"_q + category.path,
			category.title,
			category.icon,
			category.id,
		});
	}
	return result;
}

Type TeleNewSectionId() {
	return NewSection::Id();
}

TeleWhereLink TeleWhereLinks(not_null<::Main::Session*> session) {
	auto pages = std::vector<WherePage>();
	for (const auto &category : Categories()) {
		pages.push_back({
			.id = category.id,
			.title = category.title,
			.path = category.path,
			.entries = category.helper->index(session),
		});
	}
	pages.push_back({
		.id = TeleSection::Id(),
		.title = u"tele"_q,
		.entries = kMeta.index(session),
	});
	const auto shared = std::make_shared<std::vector<WherePage>>(
		std::move(pages));
	return [=](const std::vector<QString> &options, const QString &where) {
		return WhereLink(*shared, options, where);
	};
}

std::vector<QString> TeleCategoryIds() {
	auto result = std::vector<QString>();
	for (const auto &category : Categories()) {
		result.push_back(CategoryId(category));
	}
	return result;
}

void AddTeleSectionButton(Builder::SectionBuilder &builder) {
	builder.addSkip();
	builder.addDivider();
	builder.addSkip();
	const auto button = builder.addSectionButton({
		.title = rpl::single(u"tele"_q),
		.targetSection = TeleSection::Id(),
		.icon = { &::Tele::MascotSettingsIcon() },
		.keywords = { u"tele"_q, u"fork"_q },
	});
	if (button) {
		SetupCopyLink(button, TeleSection::Id(), QString());
	}
}

} // namespace Settings

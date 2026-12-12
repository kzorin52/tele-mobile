#include "tele/tele_settings_io_box.h"

#include "core/application.h"
#include "core/file_utilities.h"
#include "lang/lang_keys.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_settings_io.h"
#include "tele/tele_translations.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/layers/show.h"
#include "ui/vertical_list.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "styles/style_widgets.h"

#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

namespace Tele {
namespace {

constexpr auto kMaxFileSize = 64 * 1024 * 1024;
constexpr auto kMaxSkippedShown = 20;

struct GroupInfo {
	SettingsGroup group;
	QString title;
	QString exportAbout;
	QString importAbout;
	bool exportChecked = false;
};

[[nodiscard]] const std::vector<GroupInfo> &Groups() {
	static const auto result = std::vector<GroupInfo>{
		{
			.group = SettingsGroup::Settings,
			.title = u"Settings"_q,
			.exportAbout = u"Everything not in the groups below."_q,
			.importAbout = u"They replace yours, links set to a chosen "
				"program stay."_q,
			.exportChecked = true,
		},
		{
			.group = SettingsGroup::People,
			.title = u"People"_q,
			.exportAbout = u"Aliases, custom names, ignored users, ghost chats "
				"and backgrounds, tied to specific chats."_q,
			.importAbout = u"Added to yours, the file wins where both have "
				"a chat."_q,
		},
		{
			.group = SettingsGroup::Device,
			.title = u"This device"_q,
			.exportAbout = u"Custom icons and programs picked to open "
				"links."_q,
			.importAbout = u"A program missing on this computer won't open "
				"anything."_q,
		},
		{
			.group = SettingsGroup::Telegram,
			.title = u"Telegram settings"_q,
			.exportAbout = u"Without this computer's audio devices, camera, "
				"download folder, proxy and window positions."_q,
			.importAbout = u"Your audio devices, camera, download folder, "
				"proxy and window positions stay."_q,
			.exportChecked = true,
		},
	};
	return result;
}

[[nodiscard]] QString SettingsFilter() {
	return u"tele settings (*.tele-settings.json);;"_q
		+ FileDialog::AllFilesFilter();
}

[[nodiscard]] QString SuggestedName() {
	return u"tele-%1.tele-settings.json"_q.arg(
		QDate::currentDate().toString(u"yyyy-MM-dd"_q));
}

[[nodiscard]] not_null<Ui::Checkbox*> AddGroup(
		not_null<Ui::GenericBox*> box,
		const QString &title,
		const QString &about,
		bool checked) {
	const auto checkbox = box->addRow(object_ptr<Ui::Checkbox>(
		box,
		title,
		checked,
		st::defaultBoxCheckbox));
	const auto rect = checkbox->checkRect();
	const auto left = rect.x()
		+ rect.width()
		+ st::defaultBoxCheckbox.textPosition.x();
	box->addRow(
		object_ptr<Ui::FlatLabel>(box, about, st::boxDividerLabel),
		st::boxRowPadding + style::margins(left, 0, 0, 0));
	Ui::AddSkip(box->verticalLayout());
	return checkbox;
}

[[nodiscard]] rpl::producer<QString> ChangesText(
		std::shared_ptr<SettingsImport> data,
		rpl::producer<SettingsGroups> groups) {
	return std::move(groups) | rpl::map([=](SettingsGroups groups) {
		const auto changes = CountSettingsChanges(*data, groups);
		auto parts = QStringList();
		if (changes.count) {
			parts.push_back(Lower(Plural(
				u"Will change %1 setting."_q,
				u"Will change %1 settings."_q,
				changes.count)).arg(changes.count));
		}
		if (changes.telegram) {
			parts.push_back(Lower(
				u"Telegram settings will change after a restart."_q));
		} else if (changes.restart) {
			parts.push_back(Lower(u"Some of them need a restart."_q));
		}
		return parts.isEmpty()
			? Lower(u"Nothing will change."_q)
			: parts.join(' ');
	});
}

[[nodiscard]] QString SkippedText(const SettingsImport &data) {
	auto lines = QStringList();
	const auto shown = std::min(int(data.skipped.size()), kMaxSkippedShown);
	for (auto i = 0; i != shown; ++i) {
		const auto &issue = data.skipped[i];
		lines.push_back(u"- %1: %2"_q.arg(
			SettingName(issue.key),
			issue.shown.isEmpty() ? Lower(issue.reason) : issue.shown));
	}
	if (const auto more = int(data.skipped.size()) - shown; more > 0) {
		lines.push_back(Lower(u"And %1 more."_q).arg(more));
	}
	if (data.unknown > 0) {
		lines.push_back(Lower(Plural(
			u"%1 setting this tele doesn't know, skipped."_q,
			u"%1 settings this tele doesn't know, skipped."_q,
			data.unknown)).arg(data.unknown));
	}
	return lines.join('\n');
}

void ImportPreviewBox(
		not_null<Ui::GenericBox*> box,
		std::shared_ptr<SettingsImport> data) {
	const auto show = box->uiShow();
	box->setWidth(st::boxWideWidth);
	box->setTitle(rpl::single(Lower(u"Import settings"_q)));

	const auto exported = (data->exported > 0)
		? QDateTime::fromSecsSinceEpoch(
			data->exported).toString(u"yyyy-MM-dd HH:mm"_q)
		: QString();
	auto about = data->tele.isEmpty()
		? (exported.isEmpty()
			? Lower(u"Exported from tele."_q)
			: Lower(u"Exported from tele, %1."_q).arg(exported))
		: exported.isEmpty()
		? Lower(u"Exported from %1."_q).arg(data->tele)
		: Lower(u"Exported from %1, %2."_q).arg(data->tele, exported);
	if (data->newer) {
		about += ' ' + Lower(u"The file is from a newer tele, what this "
			"version doesn't know is skipped."_q);
	}
	if (data->telegramState == TelegramSettingsState::Newer) {
		about += ' ' + Lower(u"Telegram settings are skipped, they're from "
			"a newer Telegram."_q);
	} else if (data->telegramState == TelegramSettingsState::Unreadable) {
		about += ' ' + Lower(u"Telegram settings are skipped, they can't be "
			"read."_q);
	}
	box->addRow(object_ptr<Ui::FlatLabel>(box, about, st::boxDividerLabel));
	Ui::AddSkip(box->verticalLayout());

	const auto selected = box->lifetime().make_state<
		rpl::variable<SettingsGroups>>();
	for (const auto &info : Groups()) {
		const auto count = CountImportEntries(*data, info.group);
		if (!count) {
			continue;
		}
		const auto group = info.group;
		*selected = (selected->current() | group);
		const auto checkbox = AddGroup(
			box,
			(group == SettingsGroup::Telegram
				? Lower(info.title)
				: Lower(u"%1, %2 in the file"_q).arg(
					Lower(info.title)).arg(count)),
			Lower(info.importAbout),
			true);
		checkbox->checkedChanges(
		) | rpl::on_next([=](bool checked) {
			const auto now = selected->current();
			*selected = checked ? (now | group) : (now & ~group);
		}, checkbox->lifetime());
	}

	box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		ChangesText(data, selected->value()),
		st::boxLabel));

	if (const auto skipped = SkippedText(*data); !skipped.isEmpty()) {
		Ui::AddSkip(box->verticalLayout());
		Ui::AddDivider(box->verticalLayout());
		Ui::AddSkip(box->verticalLayout());
		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			Lower(u"Skipped:"_q) + '\n' + skipped,
			st::boxDividerLabel));
	}

	box->addButton(rpl::single(Lower(u"Import"_q)), [=] {
		const auto groups = selected->current();
		const auto changes = groups
			? CountSettingsChanges(*data, groups)
			: SettingsChanges();
		if (!changes.count && !changes.telegram) {
			ShowTeleToast(show, Lower(u"Nothing to import."_q));
			return;
		}
		const auto result = ApplySettings(*data, groups);
		box->closeBox();
		auto parts = QStringList();
		if (result.count) {
			parts.push_back(Lower(Plural(
				u"Imported, %1 setting changed."_q,
				u"Imported, %1 settings changed."_q,
				result.count)).arg(result.count));
		}
		if (result.telegram) {
			parts.push_back(Lower(
				u"Telegram settings will change after a restart."_q));
		} else if (result.restart) {
			parts.push_back(Lower(u"Some of them need a restart."_q));
		}
		const auto text = parts.join(' ');
		if (result.restart || result.telegram) {
			show->showBox(Ui::MakeConfirmBox({
				.text = text,
				.confirmed = [] { Core::Restart(); },
				.confirmText = tr::lng_settings_restart_now(),
				.cancelText = tr::lng_settings_restart_later(),
			}));
		} else {
			ShowTeleToast(show, text);
		}
	});
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

void OpenPreview(
		not_null<Ui::GenericBox*> box,
		const QByteArray &bytes,
		Fn<void(QString)> fail) {
	auto data = std::make_shared<SettingsImport>(ParseSettings(bytes));
	if (!data->error.isEmpty()) {
		fail(data->error);
		return;
	}
	box->uiShow()->showBox(Box(ImportPreviewBox, std::move(data)));
	box->closeBox();
}

} // namespace

void ExportSettingsBox(not_null<Ui::GenericBox*> box) {
	const auto show = box->uiShow();
	box->setWidth(st::boxWideWidth);
	box->setTitle(rpl::single(Lower(u"Export settings"_q)));
	box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		Lower(u"Any tele on any account can import them."_q),
		st::boxDividerLabel));
	Ui::AddSkip(box->verticalLayout());

	const auto checkboxes = box->lifetime().make_state<
		std::vector<std::pair<SettingsGroup, not_null<Ui::Checkbox*>>>>();
	for (const auto &info : Groups()) {
		checkboxes->emplace_back(info.group, AddGroup(
			box,
			Lower(info.title),
			Lower(info.exportAbout),
			info.exportChecked));
	}
	box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		Lower(u"Accounts, sessions, drafts and cached tele server data are "
			"never exported."_q),
		st::boxDividerLabel));

	const auto content = [=]() -> std::optional<QByteArray> {
		auto groups = SettingsGroups();
		for (const auto &[group, checkbox] : *checkboxes) {
			if (checkbox->checked()) {
				groups |= group;
			}
		}
		if (!groups) {
			ShowTeleToast(show, Lower(u"Choose what to export."_q));
			return std::nullopt;
		}
		return ExportSettings(groups);
	};
	box->addButton(rpl::single(Lower(u"Save..."_q)), [=] {
		const auto data = content();
		if (!data) {
			return;
		}
		FileDialog::GetWritePath(
			box.get(),
			Lower(u"Export settings"_q),
			SettingsFilter(),
			SuggestedName(),
			crl::guard(box, [=](QString &&path) {
				auto file = QFile(path);
				if (!file.open(QIODevice::WriteOnly)
					|| file.write(*data) != data->size()) {
					ShowTeleToast(show, Lower(u"Couldn't write the file."_q));
					return;
				}
				file.close();
				ShowTeleToast(show, Lower(u"Saved to %1."_q).arg(
					QFileInfo(path).fileName()));
				box->closeBox();
			}));
	});
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
	box->addLeftButton(rpl::single(Lower(u"Copy"_q)), [=] {
		const auto data = content();
		if (!data) {
			return;
		}
		QGuiApplication::clipboard()->setText(QString::fromUtf8(*data));
		ShowTeleToast(show, Lower(u"Copied. Paste it into Import settings in "
			"any tele."_q));
		box->closeBox();
	});
}

void ImportSettingsBox(not_null<Ui::GenericBox*> box) {
	const auto show = box->uiShow();
	box->setWidth(st::boxWideWidth);
	box->setTitle(rpl::single(Lower(u"Import settings"_q)));
	box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		Lower(u"Choose a .tele-settings.json file or paste the text someone "
			"shared. You'll see what changes before anything is applied, "
			"and your accounts are never touched."_q),
		st::boxDividerLabel));
	Ui::AddSkip(box->verticalLayout());
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::newGroupDescription,
		Ui::InputField::Mode::MultiLine,
		rpl::single(Lower(u"Paste settings here"_q))));
	Ui::AddSkip(box->verticalLayout());

	const auto fail = [=](QString error) {
		ShowTeleToast(show, error);
	};
	const auto submit = [=] {
		const auto text = field->getLastText().trimmed();
		if (text.isEmpty()) {
			field->showError();
			return;
		}
		OpenPreview(box, text.toUtf8(), fail);
	};
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	box->addButton(rpl::single(Lower(u"Continue"_q)), submit);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
	box->addLeftButton(rpl::single(Lower(u"Choose a file..."_q)), [=] {
		FileDialog::GetOpenPath(
			box.get(),
			Lower(u"Import settings"_q),
			u"tele settings (*.tele-settings.json *.json);;"_q
				+ FileDialog::AllFilesFilter(),
			crl::guard(box, [=](FileDialog::OpenResult &&result) {
				auto bytes = result.remoteContent;
				if (!result.paths.isEmpty()) {
					auto file = QFile(result.paths.front());
					if (file.size() > kMaxFileSize) {
						fail(Lower(u"The file is too big."_q));
						return;
					} else if (!file.open(QIODevice::ReadOnly)) {
						fail(Lower(u"Couldn't read the file."_q));
						return;
					}
					bytes = file.readAll();
				}
				if (!bytes.isEmpty()) {
					OpenPreview(box, bytes, fail);
				}
			}));
	});
}

} // namespace Tele

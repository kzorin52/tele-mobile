#pragma once

namespace Ui {
class Show;
class VerticalLayout;
} // namespace Ui

namespace Tele::Scripting {

struct ScriptDialog {
	QString script;
	QString title;
	QString message;
	QString positive;
	QString negative;
	QString neutral;
	bool danger = false;
};

struct ScriptPrompt {
	QString script;
	QString title;
	QString message;
	QString placeholder;
	QString value;
	int maxLength = 0;
	bool multiline = false;
};

struct ScriptChooser {
	QString script;
	QString title;
	std::vector<QString> items;
	std::vector<int> selected;
	bool multiple = false;
};

struct PageRow {
	QString type;
	QString text;
	QString subtitle;
	QString value;
	std::vector<QString> options;
	int selected = -1;
	double min = 0.;
	double max = 100.;
	double step = 1.;
	double number = 0.;
	QString placeholder;
	int maxLength = 0;
	bool multiline = false;
	bool checked = false;
	QString icon;
	QByteArray bytes;
	int height = 0;
	double progress = -1.;
	uint64 peer = 0;

	friend inline bool operator==(const PageRow &, const PageRow &) = default;
};

struct ScriptPageView {
	QString script;
	QString title;
	Fn<std::optional<std::vector<PageRow>>()> render;
	Fn<void(int, QVariant)> event;
	Fn<QString(int, double)> label;
	rpl::producer<> invalidated;
	rpl::producer<> closed;
};

void FillScriptPage(
	not_null<Ui::VerticalLayout*> container,
	std::shared_ptr<Ui::Show> show,
	ScriptPageView view,
	Fn<void()> close);
void ShowScriptPage(
	std::shared_ptr<Ui::Show> show,
	ScriptPageView view);

void ShowScriptDialog(
	std::shared_ptr<Ui::Show> show,
	ScriptDialog descriptor,
	Fn<void(QString)> done);
void ShowScriptPrompt(
	std::shared_ptr<Ui::Show> show,
	ScriptPrompt descriptor,
	Fn<void(std::optional<QString>)> done);
void ShowScriptChooser(
	std::shared_ptr<Ui::Show> show,
	ScriptChooser descriptor,
	Fn<void(std::optional<std::vector<int>>)> done);

} // namespace Tele::Scripting

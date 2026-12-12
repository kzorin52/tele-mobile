#pragma once

#include "tele/tele_title_template.h"

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Window {
class Controller;
} // namespace Window

namespace Tele {

struct TemplateVariable {
	QString name;
	std::vector<QString> variants;
};

struct TemplateGroup {
	QString title;
	std::vector<TemplateVariable> variables;
};

struct TemplateBoxArgs {
	QString title;
	QString initial;
	QString defaultValue;
	Titles::Mode mode = Titles::Mode::Files;
	std::vector<TemplateGroup> groups;
	std::vector<QString> presets;
	QString hint;
	Fn<QString(const QString &source)> preview;
	Fn<QString(const QString &token)> value;
	Fn<void(QString)> save;
};

void TemplateBox(
	not_null<Ui::GenericBox*> box,
	TemplateBoxArgs args);

void TitleTemplateBox(
	not_null<Ui::GenericBox*> box,
	not_null<Window::Controller*> window,
	bool windowTitle);

void FileNameTemplateBox(
	not_null<Ui::GenericBox*> box,
	not_null<Window::Controller*> window);

} // namespace Tele

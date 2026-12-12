#pragma once

namespace Ui {
class VerticalLayout;
} // namespace Ui

namespace Tele {
class MenuIcon;
} // namespace Tele

namespace Tele::Scripting {

struct WidgetInfo {
	QString type;
	QString role;
	QString name;
	QString value;
	QString description;
	QRect rect;
	bool visible = false;
};

struct WidgetQuery {
	QString type;
	QString name;
	QString role;
	bool typeCaseInsensitive = false;
	bool nameCaseInsensitive = false;
	bool includeHidden = false;
};

void FenceFromScripts(not_null<QWidget*> widget);

[[nodiscard]] std::optional<WidgetInfo> DescribeWidget(int id);
[[nodiscard]] std::vector<int> WidgetRoots();
[[nodiscard]] std::vector<int> WidgetChildren(int id);
[[nodiscard]] int WidgetParent(int id);
[[nodiscard]] std::vector<int> FindWidgets(
	int root,
	const WidgetQuery &query,
	int limit);
[[nodiscard]] rpl::lifetime ObserveWidgets(
	WidgetQuery query,
	Fn<void(int)> shown);

void SetWidgetVisible(const void *owner, int id, bool visible);
[[nodiscard]] bool SetWidgetText(
	const void *owner,
	int id,
	const QString &text);
[[nodiscard]] bool ClickWidget(int id);
[[nodiscard]] Ui::VerticalLayout *InsertWidgetBlock(
	const void *owner,
	int key,
	int id,
	bool before,
	Fn<void()> gone);
[[nodiscard]] bool InsertTableRow(
	const void *owner,
	int key,
	int id,
	int index,
	const QString &label,
	const QString &value,
	Fn<void()> click,
	Fn<void()> gone);
[[nodiscard]] bool AddMenuAction(
	const void *owner,
	int key,
	int id,
	const QString &text,
	std::shared_ptr<const MenuIcon> icon,
	Fn<void()> click,
	Fn<void()> gone);
void RemoveWidgetChange(const void *owner, int key);
void RemoveWidgetChanges(const void *owner);

} // namespace Tele::Scripting

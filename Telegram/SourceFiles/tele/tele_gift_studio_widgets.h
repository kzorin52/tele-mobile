#pragma once

#include "tele/tele_gift_studio_data.h"
#include "ui/abstract_button.h"
#include "ui/rp_widget.h"

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Tele::GiftStudio {

struct Combo;

struct PickerRow {
	QString name;
	QString rarity;
	QColor rarityColor;
	int index = 0;
	bool header = false;
};

[[nodiscard]] int RowHeight();
[[nodiscard]] QString RarityText(int permille);
[[nodiscard]] QColor RarityColor(int rarity);
[[nodiscard]] int RarityPillWidth(const QString &text);
[[nodiscard]] int RarityPillHeight();
void PaintRarityPill(
	QPainter &p,
	QPoint position,
	const QString &text,
	QColor color);
[[nodiscard]] QString NumberText(QString text);
[[nodiscard]] std::vector<PickerRow> CollectionRows(
	const std::vector<QString> &collections,
	const QString &query);

void PaintBackdropPreview(QPainter &p, QRect rect, const Colors &colors);
void PaintImagePreview(
	QPainter &p,
	QRect rect,
	PreviewKind kind,
	const QString &gift,
	const QString &name,
	not_null<Ui::RpWidget*> list,
	std::optional<QColor> tint);

class PickerList final : public Ui::RpWidget {
public:
	explicit PickerList(QWidget *parent);

	void setRows(std::vector<PickerRow> rows, int selected);
	void setPreview(Fn<void(QPainter&, QRect, int)> preview);
	[[nodiscard]] int selectedTop() const;
	[[nodiscard]] int firstIndex() const;
	[[nodiscard]] rpl::producer<int> chosen() const;
	[[nodiscard]] rpl::producer<int> contextRequests() const;

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;

private:
	[[nodiscard]] int rowAt(QPoint position) const;
	void setOver(int row);

	std::vector<PickerRow> _rows;
	Fn<void(QPainter&, QRect, int)> _preview;
	rpl::event_stream<int> _chosen;
	rpl::event_stream<int> _context;
	int _selected = -1;
	int _over = -1;
	int _pressed = -1;

};

struct RarityPill {
	QString text;
	QColor color;
};

class RarityLabel final : public Ui::RpWidget {
public:
	explicit RarityLabel(QWidget *parent);

	void setRarity(QString text, std::vector<RarityPill> pills);

protected:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;

private:
	QString _text;
	std::vector<RarityPill> _pills;

};

class ColorSwatch final : public Ui::AbstractButton {
public:
	ColorSwatch(QWidget *parent, QString label);

	void setColor(QColor color);
	[[nodiscard]] QColor color() const;

protected:
	void paintEvent(QPaintEvent *e) override;
	void onStateChanged(State was, StateChangeSource source) override;

private:
	QString _label;
	QColor _color;

};

void ColorPickerBox(
	not_null<Ui::GenericBox*> box,
	QString title,
	QColor current,
	Fn<void(QColor)> done);
void ChooseNameBox(
	not_null<Ui::GenericBox*> box,
	QString title,
	QString initial,
	Fn<void(QString)> done);
void FavoritesBox(
	not_null<Ui::GenericBox*> box,
	Fn<void(Combo)> apply);

} // namespace Tele::GiftStudio

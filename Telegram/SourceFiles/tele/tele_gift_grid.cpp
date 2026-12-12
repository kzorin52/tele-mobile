#include "tele/tele_gift_grid.h"

#include "chat_helpers/compose/compose_show.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "data/data_star_gift.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "settings/settings_common.h"
#include "tele/tele_gift_grid_cell.h"
#include "tele/tele_gift_grid_editor.h"
#include "tele/tele_gift_grid_export.h"
#include "tele/tele_gift_studio_export.h"
#include "tele/tele_gift_studio_video.h"
#include "tele/tele_gift_studio_widgets.h"
#include "tele/tele_launch_flags.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_translations.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/discrete_sliders.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_credits.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QBuffer>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <QtWidgets/QApplication>

#include <atomic>

namespace Tele {
namespace {

using namespace GiftGrid;
using GiftStudio::SavedGrid;

constexpr auto kMaxRows = 2000;
constexpr auto kMaxExportRows = 50;
constexpr auto kSelectionRows = 4;
constexpr auto kInitialRows = 12;
constexpr auto kDefaultScale = 2;
constexpr auto kScales = std::array{ 1, 2, 3, 4 };
constexpr auto kDimOpacity = 0.65;
constexpr auto kUnselectedBarOpacity = 0.35;
constexpr auto kGutterSkip = 20;

enum class Background {
	Transparent,
	Profile,
};

struct Packing {
	std::vector<int> slots;
	int count = 0;
	int gifts = 0;
	int total = 0;
};

struct GridData {
	std::vector<Cell> cells;
	std::vector<char> selected;
};

[[nodiscard]] QString GiftsText(int count) {
	return Lower(Plural(u"%1 gift"_q, u"%1 gifts"_q, count)).arg(count);
}

[[nodiscard]] QJsonArray SerializeGrid(
		const std::vector<Cell> &cells,
		const std::vector<char> &selected) {
	auto result = QJsonArray();
	for (auto i = 0; i != int(cells.size()); ++i) {
		auto object = SerializeCell(cells[i]);
		const auto row = i / kColumns;
		if (!(i % kColumns)
			&& row < int(selected.size())
			&& !selected[row]) {
			object.insert(u"unselected"_q, true);
		}
		result.append(object);
	}
	return result;
}

[[nodiscard]] GridData ParseGrid(const QJsonArray &array) {
	auto result = GridData();
	for (const auto &value : array) {
		const auto object = value.toObject();
		if (!(result.cells.size() % kColumns)) {
			result.selected.push_back(
				object.value(u"unselected"_q).toBool() ? 0 : 1);
		}
		result.cells.push_back(ParseCell(object));
	}
	const auto rows = std::clamp(
		(int(result.cells.size()) + kColumns - 1) / kColumns,
		1,
		kMaxRows);
	result.cells.resize(rows * kColumns);
	result.selected.resize(rows, 1);
	return result;
}

void PaintPlaceholder(
		QPainter &p,
		QRect rect,
		bool over,
		const QString &text) {
	auto hq = PainterHighQualityEnabler(p);
	const auto color = over
		? st::windowActiveTextFg->c
		: st::windowSubTextFg->c;
	const auto radius = st::giftBoxGiftRadius;
	auto pen = QPen(color);
	pen.setWidthF(style::ConvertScaleExact(1.5));
	pen.setDashPattern({ 4., 3. });
	p.setPen(pen);
	p.setBrush(over ? st::windowBgOver->c : QColor(0, 0, 0, 0));
	const auto half = pen.widthF() / 2.;
	p.drawRoundedRect(
		QRectF(rect).marginsRemoved({ half, half, half, half }),
		radius,
		radius);
	if (!text.isEmpty()) {
		p.setFont(st::normalFont);
		p.setPen(st::windowSubTextFg);
		p.drawText(rect, text, style::al_center);
		return;
	}
	const auto size = style::ConvertScaleExact(18.);
	const auto center = QRectF(rect).center();
	auto plus = QPen(color);
	plus.setWidthF(style::ConvertScaleExact(2.));
	plus.setCapStyle(Qt::RoundCap);
	p.setPen(plus);
	p.drawLine(
		center - QPointF(size / 2., 0.),
		center + QPointF(size / 2., 0.));
	p.drawLine(
		center - QPointF(0., size / 2.),
		center + QPointF(0., size / 2.));
}

class GridWidget final : public Ui::RpWidget {
public:
	GridWidget(QWidget *parent, std::shared_ptr<Library> library);

	void setCells(std::vector<Cell> cells, std::vector<char> selected = {});
	[[nodiscard]] std::vector<Cell> cells() const;
	[[nodiscard]] const std::vector<char> &selected() const;
	[[nodiscard]] const Cell &cell(int index) const;
	[[nodiscard]] int count() const;
	[[nodiscard]] int rows() const;
	[[nodiscard]] int usedRows() const;
	[[nodiscard]] int selectedRows() const;
	[[nodiscard]] bool rowEmpty(int row) const;
	[[nodiscard]] bool rowSelected(int row) const;
	void setCell(int index, Cell cell);
	void addRow();
	void removeRow(int row);
	void appendCells(std::vector<Cell> cells);
	void setRowSelected(int row, bool selected);
	void selectFirst(int count);
	[[nodiscard]] Packing packing() const;
	void collect(Fn<void(std::vector<ExportItem>)> done);

	[[nodiscard]] rpl::producer<int> clicks() const;
	[[nodiscard]] rpl::producer<std::pair<int, QPoint>> menus() const;
	[[nodiscard]] rpl::producer<int> dragScrolls() const;

protected:
	int resizeGetHeight(int newWidth) override;
	void visibleTopBottomUpdated(int visibleTop, int visibleBottom) override;
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void leaveToChildEvent(QEvent *e, QWidget *child) override;

private:
	struct View {
		Cell cell;
		Cell source;
		Resolved resolved;
		bool ready = false;
		uint64 token = 0;
		std::unique_ptr<CellDelegate> delegate;
		std::unique_ptr<Info::PeerGifts::GiftButton> button;
	};

	[[nodiscard]] int rowStep() const;
	[[nodiscard]] int rowAt(int y) const;
	[[nodiscard]] std::pair<int, int> rowsIn(int top, int bottom) const;
	[[nodiscard]] std::pair<int, int> rowRange(int screens) const;
	[[nodiscard]] QRect cellRect(int position) const;
	[[nodiscard]] QRect rowRect(int row) const;
	[[nodiscard]] QRect removeRect(int row) const;
	[[nodiscard]] QRect gutterRect(int row, bool right) const;
	[[nodiscard]] int positionAt(QPoint point, bool clamp) const;
	[[nodiscard]] int removeAt(QPoint point) const;
	[[nodiscard]] int gutterAt(QPoint point) const;
	[[nodiscard]] int displayPosition(int index) const;
	[[nodiscard]] int indexAt(int position) const;
	[[nodiscard]] int indexOf(not_null<QWidget*> button) const;
	[[nodiscard]] bool allSelected() const;
	[[nodiscard]] bool selectionShown() const;
	void refresh(int index);
	void apply(int index);
	void unload(View &view);
	void updateLoaded();
	void createButton(View &view);
	void layout();
	void rowsChanged();
	void toggleGutter(int row, bool range);
	void press(int index, QPoint global);
	void drag(QPoint global);
	void release(QPoint global);
	void setOver(int over, int overRemove, int overGutter);
	void paintOverlay(QPainter &p, QRect clip);

	const std::shared_ptr<Library> _library;
	const not_null<Ui::RpWidget*> _overlay;
	std::vector<View> _views;
	std::vector<char> _selected;
	rpl::event_stream<int> _clicks;
	rpl::event_stream<std::pair<int, QPoint>> _menus;
	rpl::event_stream<int> _dragScrolls;
	QSize _single;
	int _visibleTop = 0;
	int _visibleBottom = -1;
	int _over = -1;
	int _overRemove = -1;
	int _overGutter = -1;
	int _pressed = -1;
	int _pressedRemove = -1;
	int _pressedGutter = -1;
	int _lastGutter = -1;
	QPoint _pressGlobal;
	QPoint _dragShift;
	int _dragTarget = -1;
	bool _dragging = false;
	uint64 _tokens = 0;

};

GridWidget::GridWidget(QWidget *parent, std::shared_ptr<Library> library)
: RpWidget(parent)
, _library(std::move(library))
, _overlay(Ui::CreateChild<Ui::RpWidget>(this))
, _single(_library->single()) {
	setMouseTracking(true);
	_overlay->setAttribute(Qt::WA_TransparentForMouseEvents);
	_overlay->paintRequest() | rpl::on_next([=](QRect clip) {
		auto p = QPainter(_overlay);
		paintOverlay(p, clip);
	}, _overlay->lifetime());
	sizeValue() | rpl::on_next([=](QSize size) {
		_overlay->setGeometry(QRect(QPoint(), size));
	}, _overlay->lifetime());
}

void GridWidget::setCells(
		std::vector<Cell> cells,
		std::vector<char> selected) {
	const auto rows = std::clamp(
		(int(cells.size()) + kColumns - 1) / kColumns,
		1,
		kMaxRows);
	cells.resize(rows * kColumns);
	_pressed = _pressedRemove = _pressedGutter = _dragTarget = -1;
	_lastGutter = -1;
	_dragging = false;
	_views.clear();
	_views.reserve(cells.size());
	for (auto &cell : cells) {
		_views.push_back({ .cell = std::move(cell) });
	}
	_selected = std::move(selected);
	_selected.resize(rows, 1);
	setOver(-1, -1, -1);
	rowsChanged();
}

std::vector<Cell> GridWidget::cells() const {
	return _views | ranges::views::transform(
		&View::cell
	) | ranges::to_vector;
}

const std::vector<char> &GridWidget::selected() const {
	return _selected;
}

const Cell &GridWidget::cell(int index) const {
	Expects(index >= 0 && index < int(_views.size()));

	return _views[index].cell;
}

int GridWidget::count() const {
	return int(_views.size());
}

int GridWidget::rows() const {
	return count() / kColumns;
}

int GridWidget::usedRows() const {
	for (auto row = rows(); row != 0; --row) {
		if (!rowEmpty(row - 1)) {
			return row;
		}
	}
	return 0;
}

int GridWidget::selectedRows() const {
	return int(ranges::count_if(_selected, [](char value) {
		return value != 0;
	}));
}

bool GridWidget::rowEmpty(int row) const {
	for (auto i = row * kColumns; i != (row + 1) * kColumns; ++i) {
		if (i < count() && _views[i].cell.kind != CellKind::Empty) {
			return false;
		}
	}
	return true;
}

bool GridWidget::rowSelected(int row) const {
	return (row >= 0) && (row < int(_selected.size())) && _selected[row];
}

void GridWidget::setCell(int index, Cell cell) {
	if (index < 0 || index >= count()) {
		return;
	}
	_views[index].cell = std::move(cell);
	refresh(index);
}

void GridWidget::addRow() {
	for (auto i = 0; i != kColumns; ++i) {
		_views.push_back(View());
	}
	_selected.push_back(1);
	rowsChanged();
}

void GridWidget::removeRow(int row) {
	if (row < 0 || row >= rows()) {
		return;
	} else if (rows() == 1) {
		for (auto i = 0; i != kColumns; ++i) {
			setCell(i, Cell());
		}
		return;
	}
	const auto from = begin(_views) + row * kColumns;
	_views.erase(from, from + kColumns);
	_selected.erase(begin(_selected) + row);
	_lastGutter = -1;
	setOver(-1, -1, -1);
	rowsChanged();
}

void GridWidget::appendCells(std::vector<Cell> cells) {
	const auto used = usedRows();
	const auto room = (kMaxRows - used) * kColumns;
	if (int(cells.size()) > room) {
		cells.resize(std::max(room, 0));
	}
	if (cells.empty()) {
		return;
	}
	_pressed = _pressedRemove = _pressedGutter = _dragTarget = -1;
	_dragging = false;
	_views.erase(begin(_views) + used * kColumns, end(_views));
	_selected.resize(used);
	for (auto &cell : cells) {
		_views.push_back({ .cell = std::move(cell) });
	}
	while (_views.size() % kColumns) {
		_views.push_back(View());
	}
	_selected.resize(rows(), 1);
	setOver(-1, -1, -1);
	rowsChanged();
}

void GridWidget::setRowSelected(int row, bool selected) {
	if (row < 0 || row >= int(_selected.size())) {
		return;
	}
	_selected[row] = selected ? 1 : 0;
	update();
}

void GridWidget::selectFirst(int count) {
	for (auto row = 0; row != int(_selected.size()); ++row) {
		_selected[row] = (row < count) ? 1 : 0;
	}
	_lastGutter = -1;
	update();
}

Packing GridWidget::packing() const {
	auto result = Packing{ .slots = std::vector<int>(count(), -1) };
	for (auto i = 0; i != count(); ++i) {
		const auto &cell = _views[i].cell;
		const auto gift = (cell.kind != CellKind::Empty);
		if (gift) {
			++result.total;
		}
		if (!rowSelected(i / kColumns) || (gift && cell.excluded)) {
			continue;
		}
		result.slots[i] = result.count++;
		if (gift) {
			++result.gifts;
		}
	}
	return result;
}

void GridWidget::collect(Fn<void(std::vector<ExportItem>)> done) {
	struct Pending {
		std::vector<ExportItem> items;
		int left = 1;
	};
	const auto pending = std::make_shared<Pending>();
	const auto finish = [=] {
		if (--pending->left) {
			return;
		}
		auto items = std::move(pending->items);
		ranges::sort(items, ranges::less(), &ExportItem::index);
		done(std::move(items));
	};
	const auto packed = packing();
	const auto library = _library;
	for (auto i = 0; i != count(); ++i) {
		const auto &view = _views[i];
		const auto cell = view.cell;
		const auto index = packed.slots[i];
		if (cell.kind == CellKind::Empty || index < 0) {
			continue;
		}
		++pending->left;
		const auto withResolved = [=](Resolved resolved) {
			if (resolved.failed || !resolved.gift) {
				finish();
				return;
			} else if (cell.kind == CellKind::Unique) {
				pending->items.push_back({
					.index = index,
					.cell = cell,
					.resolved = resolved,
					.sticker = resolved.modelJson,
				});
				finish();
				return;
			}
			library->stickerBytes(resolved.gift->document, [=](
					QByteArray bytes) {
				pending->items.push_back({
					.index = index,
					.cell = cell,
					.resolved = resolved,
					.sticker = std::move(bytes),
				});
				finish();
			});
		};
		if (view.ready && SameSource(view.source, cell)) {
			withResolved(view.resolved);
		} else {
			library->resolve(cell, withResolved);
		}
	}
	finish();
}

rpl::producer<int> GridWidget::clicks() const {
	return _clicks.events();
}

rpl::producer<std::pair<int, QPoint>> GridWidget::menus() const {
	return _menus.events();
}

rpl::producer<int> GridWidget::dragScrolls() const {
	return _dragScrolls.events();
}

int GridWidget::rowStep() const {
	return _single.height() + st::giftBoxGiftSkip.y();
}

int GridWidget::rowAt(int y) const {
	const auto shifted = y
		- st::giftBoxPadding.bottom()
		+ st::giftBoxGiftSkip.y() / 2;
	return (shifted >= 0) ? (shifted / rowStep()) : -1;
}

std::pair<int, int> GridWidget::rowsIn(int top, int bottom) const {
	const auto from = std::clamp(rowAt(top) - 1, 0, rows());
	const auto till = std::clamp(rowAt(bottom) + 2, from, rows());
	return { from, till };
}

std::pair<int, int> GridWidget::rowRange(int screens) const {
	if (_visibleBottom < 0) {
		return { 0, std::min(rows(), kInitialRows) };
	}
	const auto height = std::max(_visibleBottom - _visibleTop, rowStep());
	return rowsIn(
		_visibleTop - screens * height,
		_visibleBottom + screens * height);
}

QRect GridWidget::cellRect(int position) const {
	const auto padding = st::giftBoxPadding;
	const auto skip = st::giftBoxGiftSkip;
	const auto available = width() - padding.left() - padding.right();
	const auto full = kColumns * _single.width() + (kColumns - 1) * skip.x();
	const auto left = padding.left() + (available - full) / 2;
	return QRect(
		left + (position % kColumns) * (_single.width() + skip.x()),
		padding.bottom() + (position / kColumns) * rowStep(),
		_single.width(),
		_single.height());
}

QRect GridWidget::rowRect(int row) const {
	const auto first = cellRect(row * kColumns);
	const auto last = cellRect(row * kColumns + kColumns - 1);
	return first.united(last).marginsAdded(_library->extend());
}

QRect GridWidget::removeRect(int row) const {
	const auto cell = cellRect(row * kColumns + kColumns - 1);
	const auto size = style::ConvertScale(22);
	const auto skip = style::ConvertScale(6);
	return QRect(
		cell.x() + cell.width() - size - skip,
		cell.y() + skip,
		size,
		size);
}

QRect GridWidget::gutterRect(int row, bool right) const {
	const auto extend = _library->extend();
	const auto cell = cellRect(row * kColumns + (right ? (kColumns - 1) : 0));
	const auto top = cell.y() - st::giftBoxGiftSkip.y() / 2;
	if (!right) {
		return QRect(0, top, cell.x() - extend.left(), rowStep());
	}
	const auto left = cell.x() + cell.width() + extend.right();
	return QRect(left, top, width() - left, rowStep());
}

int GridWidget::positionAt(QPoint point, bool clamp) const {
	if (!count()) {
		return -1;
	}
	const auto first = cellRect(0);
	const auto skip = st::giftBoxGiftSkip;
	const auto stepx = _single.width() + skip.x();
	const auto x = point.x() - first.x() + skip.x() / 2;
	auto column = (x >= 0) ? (x / stepx) : -1;
	auto row = rowAt(point.y());
	if (clamp) {
		column = std::clamp(column, 0, kColumns - 1);
		row = std::clamp(row, 0, rows() - 1);
	} else if (column < 0
		|| column >= kColumns
		|| row < 0
		|| row >= rows()) {
		return -1;
	}
	const auto result = row * kColumns + column;
	return (clamp || cellRect(result).contains(point)) ? result : -1;
}

int GridWidget::removeAt(QPoint point) const {
	if (rows() < 2 || _dragging) {
		return -1;
	}
	const auto row = rowAt(point.y());
	return (row >= 0
		&& row < rows()
		&& rowEmpty(row)
		&& removeRect(row).contains(point))
		? row
		: -1;
}

int GridWidget::gutterAt(QPoint point) const {
	if (_dragging || !selectionShown()) {
		return -1;
	}
	const auto row = rowAt(point.y());
	if (row < 0 || row >= rows()) {
		return -1;
	}
	return (gutterRect(row, false).contains(point)
		|| gutterRect(row, true).contains(point))
		? row
		: -1;
}

int GridWidget::displayPosition(int index) const {
	if (!_dragging || _pressed < 0 || _dragTarget < 0) {
		return index;
	} else if (index == _pressed) {
		return _dragTarget;
	}
	const auto skipped = (index < _pressed) ? index : (index - 1);
	return (skipped < _dragTarget) ? skipped : (skipped + 1);
}

int GridWidget::indexAt(int position) const {
	if (!_dragging || _pressed < 0 || _dragTarget < 0) {
		return position;
	} else if (position == _dragTarget) {
		return _pressed;
	}
	const auto skipped = (position < _dragTarget) ? position : (position - 1);
	return (skipped < _pressed) ? skipped : (skipped + 1);
}

int GridWidget::indexOf(not_null<QWidget*> button) const {
	for (auto i = 0; i != count(); ++i) {
		if (_views[i].button.get() == button.get()) {
			return i;
		}
	}
	return -1;
}

bool GridWidget::allSelected() const {
	return ranges::all_of(_selected, [](char value) {
		return value != 0;
	});
}

bool GridWidget::selectionShown() const {
	return (rows() > kSelectionRows) || !allSelected();
}

void GridWidget::refresh(int index) {
	auto &view = _views[index];
	if (view.cell.kind == CellKind::Empty) {
		view.ready = false;
		view.token = 0;
		if (view.button) {
			view.button->hide();
		}
		update();
		return;
	}
	const auto [from, till] = rowRange(1);
	const auto row = index / kColumns;
	if ((row < from || row >= till) && index != _pressed) {
		unload(view);
		update();
		return;
	} else if (view.ready && SameSource(view.cell, view.source)) {
		apply(index);
		return;
	}
	const auto token = ++_tokens;
	view.token = token;
	view.ready = false;
	if (view.button) {
		view.button->hide();
	}
	update();
	const auto cell = view.cell;
	_library->resolve(cell, crl::guard(this, [=](Resolved resolved) {
		const auto i = ranges::find(_views, token, &View::token);
		if (i == end(_views)) {
			return;
		}
		i->source = cell;
		i->resolved = std::move(resolved);
		i->ready = true;
		apply(int(i - begin(_views)));
	}));
}

void GridWidget::apply(int index) {
	auto &view = _views[index];
	if (!view.ready || view.resolved.failed || !view.resolved.gift) {
		if (view.button) {
			view.button->hide();
		}
		update();
		return;
	}
	if (!view.button) {
		createButton(view);
	}
	view.delegate->setCell(view.cell, view.resolved);
	view.button->setDescriptor(
		Descriptor(view.cell, view.resolved),
		Info::PeerGifts::GiftButtonMode::Minimal);
	view.button->setGeometry(
		cellRect(displayPosition(index)),
		_library->extend());
	view.button->show();
	view.button->update();
	update();
}

void GridWidget::unload(View &view) {
	if (!view.button && !view.ready && !view.token) {
		return;
	}
	view.button = nullptr;
	view.delegate = nullptr;
	view.resolved = Resolved();
	view.source = Cell();
	view.ready = false;
	view.token = 0;
}

void GridWidget::updateLoaded() {
	const auto [loadFrom, loadTill] = rowRange(1);
	const auto [keepFrom, keepTill] = rowRange(3);
	for (auto i = 0; i != count(); ++i) {
		const auto row = i / kColumns;
		auto &view = _views[i];
		if (row >= loadFrom && row < loadTill) {
			if (view.cell.kind != CellKind::Empty
				&& !view.ready
				&& !view.token) {
				refresh(i);
			}
		} else if ((row < keepFrom || row >= keepTill) && i != _pressed) {
			unload(view);
		}
	}
}

void GridWidget::createButton(View &view) {
	view.delegate = std::make_unique<CellDelegate>(_library.get());
	view.button = std::make_unique<Info::PeerGifts::GiftButton>(
		this,
		view.delegate.get());
	const auto raw = view.button.get();
	raw->mouseEvents() | rpl::on_next([=](QMouseEvent *e) {
		const auto index = indexOf(raw);
		if (index < 0) {
			return;
		}
		switch (e->type()) {
		case QEvent::MouseButtonPress:
			press(index, e->globalPos());
			grabMouse();
			break;
		case QEvent::MouseButtonRelease:
			release(e->globalPos());
			break;
		default:
			break;
		}
	}, raw->lifetime());
	raw->contextMenuRequests() | rpl::on_next([=](QPoint global) {
		if (const auto index = indexOf(raw); index >= 0 && !_dragging) {
			_menus.fire({ index, global });
		}
	}, raw->lifetime());
	_overlay->raise();
}

void GridWidget::layout() {
	const auto extend = _library->extend();
	for (auto i = 0; i != count(); ++i) {
		const auto &view = _views[i];
		if (view.button && !(_dragging && i == _pressed)) {
			view.button->setGeometry(
				cellRect(displayPosition(i)),
				extend);
		}
	}
}

void GridWidget::rowsChanged() {
	resizeToWidth(width());
	layout();
	updateLoaded();
	update();
}

int GridWidget::resizeGetHeight(int newWidth) {
	const auto padding = st::giftBoxPadding;
	const auto skip = st::giftBoxGiftSkip.y();
	const auto rows = std::max(this->rows(), 1);
	crl::on_main(this, [=] {
		layout();
	});
	return 2 * padding.bottom() + rows * rowStep() - skip;
}

void GridWidget::visibleTopBottomUpdated(int visibleTop, int visibleBottom) {
	_visibleTop = visibleTop;
	_visibleBottom = visibleBottom;
	updateLoaded();
	if (_dragging) {
		drag(QCursor::pos());
	}
}

void GridWidget::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto clip = e->rect();
	p.fillRect(clip, st::boxDividerBg);
	const auto [from, till] = rowsIn(clip.y(), clip.y() + clip.height());
	const auto last = till * kColumns;
	for (auto position = from * kColumns; position != last; ++position) {
		const auto i = indexAt(position);
		if (i < 0 || i >= count() || (_dragging && i == _pressed)) {
			continue;
		}
		const auto &view = _views[i];
		const auto rect = cellRect(position);
		if (view.cell.kind == CellKind::Empty) {
			PaintPlaceholder(p, rect, (i == _over), QString());
		} else if (!view.ready) {
			PaintPlaceholder(p, rect, false, Lower(u"Loading\u2026"_q));
		} else if (view.resolved.failed || !view.resolved.gift) {
			PaintPlaceholder(p, rect, (i == _over), Lower(u"Unavailable"_q));
		}
	}
	auto hq = PainterHighQualityEnabler(p);
	if (selectionShown() && !_dragging) {
		p.setPen(Qt::NoPen);
		const auto inset = style::ConvertScale(14);
		const auto radius = st::giftBoxGiftRadius;
		for (auto row = from; row != till; ++row) {
			const auto selected = rowSelected(row);
			const auto over = (row == _overGutter);
			const auto gutter = gutterRect(row, false);
			if (over) {
				p.setBrush(st::windowBgOver);
				p.drawRoundedRect(gutterRect(row, true), radius, radius);
				p.drawRoundedRect(gutter, radius, radius);
			}
			const auto cell = cellRect(row * kColumns);
			const auto width = style::ConvertScale(over ? 6 : 4);
			const auto bar = QRect(
				gutter.x() + (gutter.width() - width) / 2,
				cell.y() + inset,
				width,
				cell.height() - 2 * inset);
			p.setOpacity(selected ? 1. : kUnselectedBarOpacity);
			p.setBrush(selected
				? st::windowActiveTextFg
				: st::windowSubTextFg);
			p.drawRoundedRect(bar, width / 2., width / 2.);
		}
		p.setOpacity(1.);
	}
	if (rows() < 2 || _dragging) {
		return;
	}
	for (auto row = from; row != till; ++row) {
		if (!rowEmpty(row)) {
			continue;
		}
		const auto rect = removeRect(row);
		const auto over = (row == _overRemove);
		p.setPen(Qt::NoPen);
		p.setBrush(over ? st::attentionButtonFg : st::windowSubTextFg);
		p.drawEllipse(rect);
		auto pen = QPen(st::windowBg->c);
		pen.setWidthF(style::ConvertScaleExact(1.5));
		pen.setCapStyle(Qt::RoundCap);
		p.setPen(pen);
		const auto inset = rect.width() / 3.;
		const auto inner = QRectF(rect).marginsRemoved(
			{ inset, inset, inset, inset });
		p.drawLine(inner.topLeft(), inner.bottomRight());
		p.drawLine(inner.topRight(), inner.bottomLeft());
	}
}

void GridWidget::paintOverlay(QPainter &p, QRect clip) {
	const auto [from, till] = rowsIn(clip.y(), clip.y() + clip.height());
	const auto extend = _library->extend();
	p.setOpacity(kDimOpacity);
	for (auto row = from; row != till; ++row) {
		if (!rowSelected(row)) {
			p.fillRect(rowRect(row).intersected(clip), st::boxDividerBg);
			continue;
		}
		const auto last = (row + 1) * kColumns;
		for (auto position = row * kColumns; position != last; ++position) {
			const auto i = indexAt(position);
			if (i < 0
				|| i >= count()
				|| (_dragging && i == _pressed)
				|| _views[i].cell.kind == CellKind::Empty
				|| !_views[i].cell.excluded) {
				continue;
			}
			const auto rect = cellRect(position).marginsAdded(extend);
			p.fillRect(rect.intersected(clip), st::boxDividerBg);
		}
	}
}

void GridWidget::setOver(int over, int overRemove, int overGutter) {
	if (_over == over
		&& _overRemove == overRemove
		&& _overGutter == overGutter) {
		return;
	}
	_over = over;
	_overRemove = overRemove;
	_overGutter = overGutter;
	setCursor((over >= 0 || overRemove >= 0 || overGutter >= 0)
		? style::cur_pointer
		: style::cur_default);
	update();
}

void GridWidget::toggleGutter(int row, bool range) {
	const auto value = !rowSelected(row);
	if (range && _lastGutter >= 0 && _lastGutter < rows()) {
		const auto from = std::min(row, _lastGutter);
		const auto till = std::max(row, _lastGutter);
		for (auto i = from; i <= till; ++i) {
			_selected[i] = value ? 1 : 0;
		}
	} else {
		_selected[row] = value ? 1 : 0;
	}
	_lastGutter = row;
	update();
}

void GridWidget::mousePressEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	if (const auto row = gutterAt(e->pos()); row >= 0) {
		_pressedGutter = row;
		return;
	} else if (const auto remove = removeAt(e->pos()); remove >= 0) {
		_pressedRemove = remove;
		return;
	}
	if (const auto position = positionAt(e->pos(), false); position >= 0) {
		press(position, e->globalPos());
	}
}

void GridWidget::mouseMoveEvent(QMouseEvent *e) {
	if (_pressed >= 0) {
		drag(e->globalPos());
		return;
	}
	const auto gutter = gutterAt(e->pos());
	const auto remove = (gutter >= 0) ? -1 : removeAt(e->pos());
	const auto position = (gutter >= 0 || remove >= 0)
		? -1
		: positionAt(e->pos(), false);
	const auto empty = (position >= 0)
		&& (_views[position].cell.kind == CellKind::Empty
			|| !_views[position].button
			|| _views[position].button->isHidden());
	setOver(empty ? position : -1, remove, gutter);
}

void GridWidget::mouseReleaseEvent(QMouseEvent *e) {
	if (_pressedGutter >= 0) {
		const auto row = std::exchange(_pressedGutter, -1);
		if (gutterAt(e->pos()) == row) {
			toggleGutter(row, e->modifiers() & Qt::ShiftModifier);
		}
		return;
	} else if (_pressedRemove >= 0) {
		const auto row = std::exchange(_pressedRemove, -1);
		if (removeAt(e->pos()) == row) {
			removeRow(row);
		}
		return;
	}
	release(e->globalPos());
}

void GridWidget::contextMenuEvent(QContextMenuEvent *e) {
	if (_dragging) {
		return;
	}
	if (const auto position = positionAt(e->pos(), false); position >= 0) {
		_menus.fire({ position, e->globalPos() });
	}
}

void GridWidget::leaveEventHook(QEvent *e) {
	if (_pressed < 0) {
		setOver(-1, -1, -1);
	}
}

void GridWidget::leaveToChildEvent(QEvent *e, QWidget *child) {
	if (_pressed < 0) {
		setOver(-1, -1, -1);
	}
}

void GridWidget::press(int index, QPoint global) {
	_pressed = index;
	_pressGlobal = global;
	_dragging = false;
	_dragTarget = -1;
}

void GridWidget::drag(QPoint global) {
	if (_pressed < 0 || _pressed >= count()) {
		return;
	}
	auto &view = _views[_pressed];
	if (!_dragging) {
		if ((global - _pressGlobal).manhattanLength()
				< QApplication::startDragDistance()
			|| !view.button
			|| view.button->isHidden()) {
			return;
		}
		_dragging = true;
		_dragTarget = _pressed;
		_dragShift = mapFromGlobal(_pressGlobal) - cellRect(_pressed).topLeft();
		view.button->raise();
		setOver(-1, -1, -1);
	}
	const auto local = mapFromGlobal(global);
	const auto topLeft = local - _dragShift;
	const auto center = topLeft + QPoint(
		_single.width() / 2,
		_single.height() / 2);
	const auto target = positionAt(center, true);
	if (target != _dragTarget) {
		_dragTarget = target;
		layout();
		update();
	}
	view.button->setGeometry(
		QRect(topLeft, _single),
		_library->extend());
	if (_visibleBottom >= 0) {
		_dragScrolls.fire((local.y() < _visibleTop)
			? (local.y() - _visibleTop)
			: (local.y() >= _visibleBottom)
			? (local.y() - _visibleBottom + 1)
			: 0);
	}
}

void GridWidget::release(QPoint global) {
	releaseMouse();
	const auto pressed = std::exchange(_pressed, -1);
	if (pressed < 0 || pressed >= count()) {
		_dragging = false;
		return;
	}
	if (_dragging) {
		_dragging = false;
		_dragScrolls.fire(0);
		const auto target = std::exchange(_dragTarget, -1);
		if (target >= 0 && target < count() && target != pressed) {
			auto view = std::move(_views[pressed]);
			_views.erase(begin(_views) + pressed);
			_views.insert(begin(_views) + target, std::move(view));
		}
		_overlay->raise();
		layout();
		updateLoaded();
		update();
		return;
	}
	if (positionAt(mapFromGlobal(global), false) == pressed) {
		_clicks.fire_copy(pressed);
	}
}

void SavedGridsBox(
		not_null<Ui::GenericBox*> box,
		Fn<void(SavedGrid)> load) {
	box->setTitle(rpl::single(Lower(u"Saved grids"_q)));
	box->setWidth(st::boxWideWidth);
	const auto content = box->verticalLayout();
	const auto list = content->add(object_ptr<Ui::VerticalLayout>(content));
	const auto fill = [=] {
		list->clear();
		const auto &grids = GiftStudio::Grids();
		if (grids.empty()) {
			list->add(
				object_ptr<Ui::FlatLabel>(
					list,
					Lower(u"Nothing saved yet."_q),
					st::boxDividerLabel),
				st::boxRowPadding);
		}
		for (auto i = 0; i != int(grids.size()); ++i) {
			const auto grid = grids[i];
			const auto button = list->add(object_ptr<Ui::SettingsButton>(
				list,
				rpl::single(grid.name),
				st::settingsButtonNoIcon));
			button->setClickedCallback([=] {
				load(grid);
				box->closeBox();
			});
			const auto cross = Ui::CreateChild<Ui::IconButton>(
				button,
				st::boxTitleClose);
			button->widthValue() | rpl::on_next([=](int width) {
				cross->moveToRight(
					0,
					(button->height() - cross->height()) / 2,
					width);
			}, cross->lifetime());
			cross->setClickedCallback([=] {
				GiftStudio::RemoveGrid(i);
			});
			const auto parsed = ParseGrid(grid.cells);
			const auto gifts = ranges::count_if(
				parsed.cells,
				[](const Cell &cell) {
					return (cell.kind != CellKind::Empty);
				});
			const auto rows = int(parsed.cells.size() / kColumns);
			list->add(
				object_ptr<Ui::FlatLabel>(
					list,
					Lower(u"%1 in %2"_q).arg(
						GiftsText(int(gifts)),
						Lower(Plural(u"%1 row"_q, u"%1 rows"_q, rows))
							.arg(rows)),
					st::boxDividerLabel),
				st::boxRowPadding);
		}
		list->resizeToWidth(content->width());
	};
	fill();
	GiftStudio::StoreChanges() | rpl::on_next([=] {
		crl::on_main(list, fill);
	}, list->lifetime());
	box->addButton(tr::lng_close(), [=] {
		box->closeBox();
	});
}

void ExportBox(
		not_null<Ui::GenericBox*> box,
		std::shared_ptr<ChatHelpers::Show> show,
		std::shared_ptr<Library> library,
		int count,
		int gifts,
		int total,
		Fn<void(Fn<void(std::vector<ExportItem>)>)> collect) {
	struct State {
		int scale = kDefaultScale;
		Background background = Background::Profile;
		bool frame = false;
		bool busy = false;
		std::shared_ptr<std::atomic<bool>> alive
			= std::make_shared<std::atomic<bool>>(true);
		rpl::variable<QString> status;
		Fn<void()> refresh;
	};
	const auto state = box->lifetime().make_state<State>();
	box->lifetime().add([alive = state->alive] {
		*alive = false;
	});

	box->setTitle(rpl::single(Lower(u"Export grid"_q)));
	box->setWidth(st::boxWideWidth);
	const auto content = box->verticalLayout();

	Ui::AddSubsectionTitle(content, rpl::single(Lower(u"Scale"_q)));
	const auto scales = content->add(
		object_ptr<Ui::SettingsSlider>(content, st::defaultTabsSlider),
		st::boxRowPadding);
	auto labels = std::vector<QString>();
	for (const auto scale : kScales) {
		labels.push_back(QString::number(scale) + u"\u00D7"_q);
	}
	scales->setSections(labels);
	scales->setActiveSectionFast(int(ranges::find(kScales, state->scale)
		- begin(kScales)));
	scales->sectionActivated() | rpl::on_next([=](int section) {
		state->scale = kScales[std::clamp(section, 0, int(kScales.size()) - 1)];
		state->refresh();
	}, scales->lifetime());
	Ui::AddSkip(content);

	const auto frame = content->add(
		object_ptr<Ui::Checkbox>(
			content,
			Lower(u"Profile frame"_q),
			state->frame,
			st::defaultBoxCheckbox),
		st::boxRowPadding);
	content->add(
		object_ptr<Ui::FlatLabel>(
			content,
			Lower(u"Adds the Gifts tab header, like a profile screenshot."_q),
			st::boxDividerLabel),
		st::boxRowPadding);
	const auto backgroundWrap = content->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			content,
			object_ptr<Ui::VerticalLayout>(content)));
	const auto backgrounds = backgroundWrap->entity();
	Ui::AddSkip(backgrounds);
	Ui::AddSubsectionTitle(backgrounds, rpl::single(Lower(u"Background"_q)));
	const auto group = std::make_shared<Ui::RadioenumGroup<Background>>(
		state->background);
	const auto radio = [&](Background value, const QString &text) {
		backgrounds->add(
			object_ptr<Ui::Radioenum<Background>>(
				backgrounds,
				group,
				value,
				Lower(text),
				st::defaultBoxCheckbox),
			st::boxRowPadding
				+ QMargins(0, st::defaultVerticalListSkip, 0, 0));
	};
	radio(Background::Profile, u"Profile background"_q);
	radio(Background::Transparent, u"Transparent"_q);
	group->setChangedCallback([=](Background value) {
		state->background = value;
		state->refresh();
	});
	frame->checkedChanges() | rpl::on_next([=](bool checked) {
		state->frame = checked;
		backgroundWrap->toggle(!checked, anim::type::normal);
		state->refresh();
	}, frame->lifetime());

	Ui::AddSkip(content);
	const auto size = content->add(
		object_ptr<Ui::FlatLabel>(content, QString(), st::boxDividerLabel),
		st::boxRowPadding);
	content->add(
		object_ptr<Ui::FlatLabel>(
			content,
			state->status.value(),
			st::boxDividerLabel),
		st::boxRowPadding);
	Ui::AddSkip(content);

	const auto options = [=] {
		return ExportOptions{
			.scale = state->scale,
			.transparent = !state->frame
				&& (state->background == Background::Transparent),
			.frame = state->frame,
		};
	};
	state->refresh = [=] {
		const auto now = options();
		const auto still = ExportSize(library.get(), count, now);
		const auto mp4 = GiftStudio::Mp4Size(still);
		auto text = Lower(u"PNG and GIF: %1 \u00D7 %2 px, MP4: %3 \u00D7 %4 px."_q)
			.arg(still.width())
			.arg(still.height())
			.arg(mp4.width())
			.arg(mp4.height());
		if (gifts < total) {
			text = Lower(Plural(
				u"%1 gift of %2 is exported."_q,
				u"%1 gifts of %2 are exported."_q,
				gifts)).arg(gifts).arg(total) + ' ' + text;
		}
		if (now.transparent) {
			text += ' ' + Lower(u"MP4 can't be transparent, "
				"so it gets the profile background."_q);
		}
		size->setText(text);
	};
	state->refresh();

	const auto writeFile = [](const QString &path, const QByteArray &bytes) {
		auto file = QFile(path);
		return file.open(QIODevice::WriteOnly)
			&& (file.write(bytes) == bytes.size());
	};
	const auto saveBytes = [=](
			QByteArray bytes,
			QString format,
			QSize dimensions,
			QString filter,
			QString extension) {
		FileDialog::GetWritePath(
			Core::App().getFileDialogParent(),
			Lower(u"Save %1 (%2 \u00D7 %3)"_q)
				.arg(format)
				.arg(dimensions.width())
				.arg(dimensions.height()),
			filter + u";;"_q + FileDialog::AllFilesFilter(),
			filedialogDefaultName(u"gift grid"_q, extension),
			crl::guard(box, [=](const QString &path) {
				if (path.isEmpty()) {
					return;
				}
				ShowTeleToast(show, writeFile(path, bytes)
					? Lower(u"Saved."_q)
					: Lower(u"Couldn't save the file."_q));
			}));
	};
	const auto prepare = [=](
			bool opaque,
			Fn<void(std::shared_ptr<const Scene>)> next) {
		if (state->busy) {
			ShowTeleToast(show, Lower(u"Still rendering the previous file."_q));
			return;
		}
		state->busy = true;
		state->status = Lower(u"Preparing the gifts\u2026"_q);
		auto now = options();
		if (opaque) {
			now.transparent = false;
		}
		collect(crl::guard(box, [=](std::vector<ExportItem> items) {
			if (items.empty()) {
				state->busy = false;
				state->status = QString();
				ShowTeleToast(show, Lower(u"The grid has no gifts yet."_q));
				return;
			}
			next(PrepareScene(library.get(), items, count, now));
		}));
	};
	const auto still = [=](Fn<void(QImage)> done) {
		const auto transparent = options().transparent;
		prepare(false, [=](std::shared_ptr<const Scene> scene) {
			auto image = RenderStill(scene);
			state->busy = false;
			state->status = QString();
			if (!transparent) {
				image = std::move(image).convertToFormat(
					QImage::Format_RGB32);
			}
			done(std::move(image));
		});
	};
	const auto animate = [=](bool gif) {
		const auto format = gif ? u"GIF"_q : u"MP4"_q;
		if (!gif
			&& !GiftStudio::VideoFormatAvailable(
				GiftStudio::VideoFormat::Mp4)) {
			ShowTeleToast(show, Lower(u"This build has no H.264 encoder."_q));
			return;
		}
		prepare(!gif, [=](std::shared_ptr<const Scene> scene) {
			const auto alive = state->alive;
			const auto dimensions = gif
				? SceneSize(scene)
				: SceneMp4Size(scene);
			state->status = Lower(u"Rendering the %1\u2026"_q).arg(format);
			const auto progress = [=](int done, int total) {
				crl::on_main([=] {
					if (alive->load() && state->busy) {
						state->status = Lower(u"Rendering the %1: %2%"_q)
							.arg(format)
							.arg(done * 100 / std::max(total, 1));
					}
				});
			};
			const auto check = [=] {
				return alive->load();
			};
			crl::async([=] {
				auto bytes = gif
					? EncodeSceneGif(scene, progress, check)
					: EncodeSceneMp4(scene, progress, check);
				crl::on_main([=, bytes = std::move(bytes)] {
					if (!alive->load()) {
						return;
					}
					state->busy = false;
					state->status = QString();
					if (bytes.isEmpty()) {
						ShowTeleToast(
							show,
							Lower(u"Couldn't render the %1."_q).arg(format));
						return;
					}
					saveBytes(
						bytes,
						format,
						dimensions,
						gif ? u"GIF Image (*.gif)"_q : u"MP4 Video (*.mp4)"_q,
						gif ? u".gif"_q : u".mp4"_q);
				});
			});
		});
	};

	const auto action = [&](
			const QString &text,
			const style::icon &icon,
			Fn<void()> callback) {
		Settings::AddButtonWithIcon(
			content,
			rpl::single(Lower(text)),
			st::settingsButton,
			{ &icon }
		)->setClickedCallback(std::move(callback));
	};
	action(u"Save PNG"_q, st::menuIconSaveImage, [=] {
		still([=](QImage image) {
			auto bytes = QByteArray();
			auto buffer = QBuffer(&bytes);
			buffer.open(QIODevice::WriteOnly);
			image.save(&buffer, "PNG");
			buffer.close();
			if (bytes.isEmpty()) {
				ShowTeleToast(show, Lower(u"Couldn't render the PNG."_q));
				return;
			}
			saveBytes(
				bytes,
				u"PNG"_q,
				image.size(),
				u"PNG Image (*.png)"_q,
				u".png"_q);
		});
	});
	action(u"Copy PNG"_q, st::menuIconCopy, [=] {
		still([=](QImage image) {
			QGuiApplication::clipboard()->setImage(image);
			ShowTeleToast(show, Lower(u"Copied to the clipboard."_q));
		});
	});
	action(u"Save GIF"_q, st::menuIconGif, [=] {
		animate(true);
	});
	action(u"Save MP4"_q, st::menuIconExport, [=] {
		animate(false);
	});

	box->addButton(tr::lng_close(), [=] {
		box->closeBox();
	});
}

void FirstRowsBox(
		not_null<Ui::GenericBox*> box,
		int initial,
		int max,
		Fn<void(int)> done) {
	box->setTitle(rpl::single(Lower(u"Only first rows"_q)));
	const auto field = box->addRow(object_ptr<Ui::InputField>(
		box,
		st::defaultInputField,
		rpl::single(Lower(u"Rows to export, up to %1"_q).arg(max)),
		QString::number(initial)));
	const auto save = [=] {
		const auto value = ParseNumber(field->getLastText());
		if (value <= 0) {
			field->showError();
			return;
		}
		done(std::min(value, max));
		box->closeBox();
	};
	field->submits() | rpl::on_next([=](Qt::KeyboardModifiers) {
		save();
	}, field->lifetime());
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

void GiftGridBox(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		StudioCombo studio,
		std::optional<Source> initial) {
	struct State {
		std::shared_ptr<Library> library;
		QString name;
		base::unique_qptr<Ui::PopupMenu> menu;
	};
	const auto state = box->lifetime().make_state<State>();
	const auto show = controller->uiShow();
	state->library = std::make_shared<Library>(&controller->session());
	const auto library = state->library;

	box->setTitle(rpl::single(Lower(u"Gift grid"_q)));
	box->setWidth(st::boxWideWidth + 2 * style::ConvertScale(kGutterSkip));
	const auto grid = box->addRow(
		object_ptr<GridWidget>(box, library),
		style::margins());
	grid->setCells(std::vector<Cell>(kColumns));
	grid->dragScrolls() | rpl::on_next([=](int delta) {
		box->scrollByDraggingDelta(delta);
	}, grid->lifetime());
	Ui::AddSkip(box->verticalLayout());
	box->addRow(
		object_ptr<Ui::FlatLabel>(
			box,
			Lower(u"Click a cell to set any gift, drag gifts to reorder "
				"them, right-click for more."_q),
			st::boxDividerLabel),
		st::boxRowPadding);
	Ui::AddSkip(box->verticalLayout());

	const auto edit = [=](int index) {
		if (index < 0 || index >= grid->count()) {
			return;
		}
		show->showBox(Box(EditCellBox, EditorArgs{
			.show = show,
			.library = library,
			.cell = grid->cell(index),
			.studio = studio,
			.done = crl::guard(grid, [=](Cell cell) {
				grid->setCell(index, std::move(cell));
			}),
		}));
	};
	const auto update = [=](int index, Fn<void(Cell&)> change) {
		if (index < 0 || index >= grid->count()) {
			return;
		}
		auto cell = grid->cell(index);
		change(cell);
		grid->setCell(index, std::move(cell));
	};
	const auto duplicate = [=](int index) {
		const auto cell = grid->cell(index);
		auto target = -1;
		for (auto i = index + 1; i < grid->count(); ++i) {
			if (grid->cell(i).kind == CellKind::Empty) {
				target = i;
				break;
			}
		}
		if (target < 0) {
			if (grid->rows() >= kMaxRows) {
				ShowTeleToast(show, Lower(u"The grid is full."_q));
				return;
			}
			target = grid->count();
			grid->addRow();
		}
		grid->setCell(target, cell);
	};
	const auto import = [=](Source source) {
		const auto limit = (kMaxRows - grid->usedRows()) * kColumns;
		if (limit <= 0) {
			ShowTeleToast(show, Lower(u"The grid is full."_q));
			return;
		}
		ImportGifts(show, source, limit, crl::guard(grid, [=](
				ImportResult result) {
			const auto count = int(result.cells.size());
			if (count) {
				grid->appendCells(std::move(result.cells));
			}
			ShowTeleToast(show, result.failed
				? (count
					? Lower(u"Couldn't load the rest, imported %1."_q)
						.arg(GiftsText(count))
					: Lower(u"Couldn't load the gifts."_q))
				: result.capped
				? Lower(Plural(
					u"Imported %1, the grid holds up to %2 row."_q,
					u"Imported %1, the grid holds up to %2 rows."_q,
					kMaxRows)).arg(GiftsText(count)).arg(kMaxRows)
				: result.stopped
				? Lower(u"Stopped, imported %1."_q).arg(GiftsText(count))
				: count
				? Lower(u"Imported %1."_q).arg(GiftsText(count))
				: Lower(u"No gifts to import."_q));
		}));
	};
	grid->clicks() | rpl::on_next(edit, grid->lifetime());
	grid->menus() | rpl::on_next([=](std::pair<int, QPoint> request) {
		const auto index = request.first;
		if (index < 0 || index >= grid->count()) {
			return;
		}
		const auto cell = grid->cell(index);
		const auto row = index / kColumns;
		state->menu = base::make_unique_q<Ui::PopupMenu>(
			grid,
			st::popupMenuWithIcons);
		const auto menu = state->menu.get();
		if (cell.kind == CellKind::Empty) {
			menu->addAction(Lower(u"Set a gift"_q), [=] {
				edit(index);
			}, &st::menuIconAdd);
		} else {
			menu->addAction(Lower(u"Edit"_q), [=] {
				edit(index);
			}, &st::menuIconEdit);
			menu->addAction(Lower(u"Duplicate"_q), [=] {
				duplicate(index);
			}, &st::menuIconCopy);
			if (CanPin(cell)) {
				menu->addAction(
					cell.pinned ? Lower(u"Unpin"_q) : Lower(u"Pin"_q),
					[=] { update(index, [](Cell &c) { c.pinned = !c.pinned; }); },
					cell.pinned ? &st::menuIconUnpin : &st::menuIconPin);
			}
			menu->addAction(
				cell.hidden
					? Lower(u"Remove the hidden mark"_q)
					: Lower(u"Mark as hidden"_q),
				[=] { update(index, [](Cell &c) { c.hidden = !c.hidden; }); },
				&st::menuIconStealth);
			menu->addAction(
				cell.excluded ? Lower(u"Show"_q) : Lower(u"Hide"_q),
				[=] {
					update(index, [](Cell &c) { c.excluded = !c.excluded; });
				},
				cell.excluded ? &st::menuIconUserShow : &st::menuIconUserHide);
			menu->addAction(Lower(u"Ribbon text\u2026"_q), [=] {
				const auto now = grid->cell(index);
				show->showBox(Box(
					RibbonTextBox,
					(now.ribbon == Ribbon::Custom) ? now.ribbonText : QString(),
					crl::guard(grid, [=](QString text) {
						update(index, [&](Cell &c) {
							c.ribbonText = text;
							c.ribbon = text.isEmpty()
								? Ribbon::Auto
								: Ribbon::Custom;
						});
					})));
			}, &st::menuIconChangeColors);
			menu->addAction(Lower(u"Remove"_q), [=] {
				grid->setCell(index, Cell());
			}, &st::menuIconDelete);
		}
		if (grid->rows() > 1) {
			menu->addSeparator();
			const auto selected = grid->rowSelected(row);
			menu->addAction(
				selected
					? Lower(u"Skip row in export"_q)
					: Lower(u"Include row in export"_q),
				[=] { grid->setRowSelected(row, !selected); },
				selected ? &st::menuIconCancel : &st::menuIconSelect);
			menu->addAction(Lower(u"Remove row"_q), [=] {
				grid->removeRow(row);
			}, &st::menuIconRemove);
		}
		menu->popup(request.second);
	}, grid->lifetime());

	box->addTopButton(st::boxTitleMenu, [=] {
		state->menu = base::make_unique_q<Ui::PopupMenu>(
			box,
			st::popupMenuWithIcons);
		const auto menu = state->menu.get();
		menu->addAction(Lower(u"Save grid\u2026"_q), [=] {
			show->showBox(Box(
				GiftStudio::ChooseNameBox,
				Lower(u"Save grid"_q),
				state->name.isEmpty() ? Lower(u"My grid"_q) : state->name,
				crl::guard(box, [=](QString name) {
					state->name = name;
					GiftStudio::SaveGrid({
						.name = name,
						.cells = SerializeGrid(grid->cells(), grid->selected()),
					});
					ShowTeleToast(show, Lower(u"Grid saved."_q));
				})));
		}, &st::menuIconFave);
		menu->addAction(Lower(u"Saved grids"_q), [=] {
			show->showBox(Box(SavedGridsBox, crl::guard(box, [=](
					SavedGrid saved) {
				state->name = saved.name;
				auto parsed = ParseGrid(saved.cells);
				grid->setCells(
					std::move(parsed.cells),
					std::move(parsed.selected));
			})));
		}, &st::menuIconArchive);
		menu->addAction(Lower(u"Import from\u2026"_q), [=] {
			ChooseImportSource(controller, crl::guard(box, import));
		}, &st::menuIconDownload);
		if (grid->rows() > 1) {
			menu->addSeparator();
			menu->addAction(Lower(u"Select all rows"_q), [=] {
				grid->selectFirst(grid->rows());
			}, &st::menuIconSelect);
			menu->addAction(Lower(u"Only first rows\u2026"_q), [=] {
				const auto rows = grid->rows();
				const auto selected = grid->selectedRows();
				show->showBox(Box(
					FirstRowsBox,
					(selected > 0 && selected < rows)
						? selected
						: std::min(rows, kMaxExportRows),
					rows,
					crl::guard(grid, [=](int count) {
						grid->selectFirst(count);
					})));
			}, &st::menuIconEdit);
			menu->addAction(Lower(u"Clear selection"_q), [=] {
				grid->selectFirst(0);
			}, &st::menuIconCancel);
		}
		menu->addSeparator();
		menu->addAction(Lower(u"Clear grid"_q), [=] {
			grid->setCells(std::vector<Cell>(kColumns));
		}, &st::menuIconClear);
		menu->popup(QCursor::pos());
	});

	box->addButton(rpl::single(Lower(u"Export"_q)), [=] {
		const auto packed = grid->packing();
		const auto rows = (packed.count + kColumns - 1) / kColumns;
		if (!grid->selectedRows()) {
			ShowTeleToast(show, Lower(u"Select at least one row to export."_q));
			return;
		} else if (!rows) {
			ShowTeleToast(show, Lower(u"Every selected gift is hidden."_q));
			return;
		} else if (rows > kMaxExportRows) {
			ShowTeleToast(
				show,
				Lower(Plural(
					u"Export takes up to %1 row, the selection fills %2."_q,
					u"Export takes up to %1 rows, the selection fills %2."_q,
					kMaxExportRows)).arg(kMaxExportRows).arg(rows));
			return;
		}
		const auto count = rows * kColumns;
		const auto weak = base::make_weak(grid);
		show->showBox(Box(
			ExportBox,
			show,
			library,
			count,
			packed.gifts,
			packed.total,
			[=](Fn<void(std::vector<ExportItem>)> done) {
				if (const auto strong = weak.get()) {
					strong->collect(std::move(done));
				}
			}));
	});
	box->addButton(tr::lng_close(), [=] {
		box->closeBox();
	});
	box->addLeftButton(rpl::single(Lower(u"Add row"_q)), [=] {
		if (grid->rows() >= kMaxRows) {
			ShowTeleToast(show, Lower(u"The grid is full."_q));
			return;
		}
		grid->addRow();
	});
	if (initial) {
		const auto source = *initial;
		crl::on_main(box, [=] {
			import(source);
		});
	}
}

} // namespace

void ShowGiftGrid(
		not_null<Window::SessionController*> controller,
		Fn<std::optional<GiftStudio::Combo>()> studio) {
	if (OfflineForLaunch()) {
		return;
	}
	controller->show(Box(
		GiftGridBox,
		controller,
		std::move(studio),
		std::optional<Source>()));
}

void ShowGiftGridFrom(
		not_null<Window::SessionController*> controller,
		GiftGrid::Source source) {
	if (OfflineForLaunch()) {
		return;
	}
	controller->show(Box(
		GiftGridBox,
		controller,
		StudioCombo(),
		std::optional<Source>(source)));
}

} // namespace Tele

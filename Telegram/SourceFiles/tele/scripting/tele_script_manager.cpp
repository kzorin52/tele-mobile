#include "tele/scripting/tele_script_manager.h"

#include "tele/scripting/tele_script_fs.h"

#include "base/platform/base_platform_info.h"
#include "base/timer.h"
#include "core/file_utilities.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "settings/settings_common.h"
#include "tele/mobile/mobile_mode.h"
#include "tele/scripting/tele_script_box.h"
#include "tele/scripting/tele_script_editor.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/scripting/tele_script_package.h"
#include "tele/scripting/tele_script_permissions.h"
#include "tele/scripting/tele_script_scope.h"
#include "tele/scripting/tele_script_ui.h"
#include "tele/scripting/tele_script_widgets.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_mascot.h"
#include "tele/tele_mtp_console.h"
#include "tele/tele_translations.h"
#include "ui/boxes/confirm_box.h"
#include "ui/controls/sub_tabs.h"
#include "ui/effects/ripple_animation.h"
#include "ui/emoji_config.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/text/text_utilities.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/multi_select.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/scroll_area.h"
#include "ui/widgets/separate_panel.h"
#include "ui/wrap/padding_wrap.h"
#include "ui/wrap/slide_wrap.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_info.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <QtGui/QClipboard>
#include <QtGui/QDesktopServices>
#include <QtGui/QGuiApplication>

namespace Tele::Scripting {
namespace {

constexpr auto kPreviewLines = 5;
constexpr auto kMaxLogLines = 2000;
constexpr auto kTrimLogLines = 200;
constexpr auto kShownPathLength = 44;
constexpr auto kMaxDownload = qint64(5 * 1024 * 1024);
constexpr auto kMaxUpdate = qint64(1024 * 1024);
constexpr auto kTimingRefresh = crl::time(1000);

enum class LevelFilter : uchar {
	All,
	Info,
	Warnings,
	Errors,
};

enum class Filter : uchar {
	All,
	On,
	Off,
	Problems,
};

[[nodiscard]] QString FilterId(Filter filter) {
	switch (filter) {
	case Filter::All: return u"all"_q;
	case Filter::On: return u"on"_q;
	case Filter::Off: return u"off"_q;
	case Filter::Problems: return u"problems"_q;
	}
	Unexpected("Filter in Tele::Scripting::FilterId.");
}

[[nodiscard]] Filter FilterFromId(const QString &id) {
	for (const auto filter : {
			Filter::All,
			Filter::On,
			Filter::Off,
			Filter::Problems }) {
		if (FilterId(filter) == id) {
			return filter;
		}
	}
	return Filter::All;
}

[[nodiscard]] bool Matches(Filter filter, const ScriptState &state) {
	switch (filter) {
	case Filter::All: return true;
	case Filter::On: return state.enabled;
	case Filter::Off: return !state.enabled;
	case Filter::Problems: return state.approval || !state.error.isEmpty();
	}
	return true;
}

[[nodiscard]] bool MatchesQuery(
		const QString &query,
		const ScriptState &state) {
	for (const auto &word : query.split(' ', Qt::SkipEmptyParts)) {
		const auto found = state.name.contains(word, Qt::CaseInsensitive)
			|| state.id.contains(word, Qt::CaseInsensitive)
			|| state.description.contains(word, Qt::CaseInsensitive)
			|| state.author.contains(word, Qt::CaseInsensitive);
		if (!found) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] QString StatusText(const ScriptState &state) {
	if (state.approval) {
		return Lower(u"Waiting for your approval"_q);
	} else if (!state.error.isEmpty()) {
		return state.error;
	} else if (!state.update.isEmpty()) {
		return Lower(u"Update available: %1"_q).arg(state.update);
	} else if (!state.description.isEmpty()) {
		return state.description;
	} else if (state.running) {
		return Lower(u"Running"_q);
	}
	return state.enabled ? Lower(u"Starting"_q) : Lower(u"Off"_q);
}

[[nodiscard]] const style::color &StatusColor(const ScriptState &state) {
	return state.approval
		? st::windowActiveTextFg
		: !state.error.isEmpty()
		? st::boxTextFgError
		: !state.update.isEmpty()
		? st::windowActiveTextFg
		: st::windowSubTextFg;
}

[[nodiscard]] QString ShownPath(const QString &path) {
	auto native = QDir::toNativeSeparators(QDir::cleanPath(path));
	if (native.size() <= kShownPathLength) {
		return native;
	}
	const auto tail = kShownPathLength * 2 / 3;
	const auto head = kShownPathLength - tail - 1;
	return native.left(head) + QChar(0x2026) + native.right(tail);
}

[[nodiscard]] QString SizeText(qint64 bytes) {
	return (bytes < 1024)
		? Lower(u"%1 B"_q).arg(bytes)
		: (bytes < 1024 * 1024)
		? Lower(u"%1 KB"_q).arg(bytes / 1024., 0, 'f', 1)
		: Lower(u"%1 MB"_q).arg(bytes / (1024. * 1024.), 0, 'f', 1);
}

[[nodiscard]] QString DurationText(crl::profile_time value) {
	const auto ms = value / 1000.;
	return (ms < 10.)
		? Lower(u"%1 ms"_q).arg(ms, 0, 'f', 1)
		: (ms < 1000.)
		? Lower(u"%1 ms"_q).arg(ms, 0, 'f', 0)
		: (ms < 60'000.)
		? Lower(u"%1 s"_q).arg(ms / 1000., 0, 'f', 1)
		: Lower(u"%1 min"_q).arg(ms / 60'000., 0, 'f', 1);
}

[[nodiscard]] QString TimingText(const HookTimings &timings) {
	const auto slowest = ranges::max_element(
		timings.hooks,
		ranges::less(),
		[](const auto &pair) { return pair.second.max; });
	if (slowest == end(timings.hooks)) {
		return QString();
	}
	const auto &[name, timing] = *slowest;
	return Lower(Plural(
		u"Slowest: %1 %2 (max), %3 total in %4 call"_q,
		u"Slowest: %1 %2 (max), %3 total in %4 calls"_q,
		timing.calls)).arg(
			name,
			DurationText(timing.max),
			DurationText(timing.total),
			QString::number(timing.calls));
}

[[nodiscard]] const style::color &IconBg(const QString &id) {
	const auto colors = std::array{
		&st::settingsIconBg1,
		&st::settingsIconBg2,
		&st::settingsIconBg3,
		&st::settingsIconBg4,
		&st::settingsIconBg5,
		&st::settingsIconBg6,
		&st::settingsIconBg8,
	};
	return *colors[qHash(id) % colors.size()];
}

class ScriptIcon final {
public:
	void paint(QPainter &p, const ScriptState &state, QRect rect);

private:
	QString _source;
	QImage _image;

};

void ScriptIcon::paint(QPainter &p, const ScriptState &state, QRect rect) {
	auto hq = PainterHighQualityEnabler(p);
	const auto file = !state.icon.isEmpty()
		&& QFileInfo(state.icon).isAbsolute();
	if (file && _source != state.icon) {
		_source = state.icon;
		_image = QImage(state.icon);
	} else if (!file) {
		_source = QString();
		_image = QImage();
	}
	if (!_image.isNull()) {
		auto path = QPainterPath();
		path.addEllipse(rect);
		p.save();
		p.setClipPath(path);
		p.drawImage(rect, _image);
		p.restore();
		return;
	}
	p.setPen(Qt::NoPen);
	p.setBrush(IconBg(state.id));
	p.drawEllipse(rect);
	const auto text = (!state.icon.isEmpty() && !file)
		? state.icon
		: state.name.left(1).toUpper();
	auto length = 0;
	const auto emoji = Ui::Emoji::Find(text, &length);
	if (emoji && length == text.size()) {
		const auto &pixmap = Ui::Emoji::SinglePixmap(
			emoji,
			(rect.height() / 2) * style::DevicePixelRatio());
		const auto size = pixmap.size() / pixmap.devicePixelRatio();
		p.drawPixmap(
			rect.x() + (rect.width() - size.width()) / 2,
			rect.y() + (rect.height() - size.height()) / 2,
			pixmap);
		return;
	}
	auto font = st::semiboldFont->f;
	font.setPixelSize(std::max(rect.height() * 2 / 5, 1));
	p.setFont(font);
	p.setPen(st::activeButtonFg);
	p.drawText(rect, Qt::AlignCenter, text);
}

class ScriptRow final : public Ui::RippleButton {
public:
	ScriptRow(
		QWidget *parent,
		ScriptState state,
		Fn<void(bool)> toggled,
		Fn<void()> opened);

	void setState(ScriptState state);

private:
	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	QImage prepareRippleMask() const override;

	[[nodiscard]] QRect toggleRect() const;

	ScriptState _state;
	ScriptIcon _icon;
	Ui::ToggleView _toggle;
	QPoint _pressed;

};

ScriptRow::ScriptRow(
	QWidget *parent,
	ScriptState state,
	Fn<void(bool)> toggled,
	Fn<void()> opened)
: RippleButton(parent, st::defaultRippleAnimation)
, _state(std::move(state))
, _toggle(st::settingsButtonNoIcon.toggle, _state.enabled, [=] { update(); }) {
	setClickedCallback([=] {
		const auto area = toggleRect().marginsAdded(QMargins(
			st::boxRowPadding.right(),
			height(),
			st::boxRowPadding.right(),
			height()));
		if (area.contains(_pressed)) {
			toggled(!_state.enabled);
		} else {
			opened();
		}
	});
	setAccessibleName(_state.name);
}

void ScriptRow::setState(ScriptState state) {
	_state = std::move(state);
	_toggle.setChecked(_state.enabled, anim::type::normal);
	setAccessibleName(_state.name);
	update();
}

int ScriptRow::resizeGetHeight(int newWidth) {
	return style::ConvertScale(60);
}

QRect ScriptRow::toggleRect() const {
	const auto size = _toggle.getSize();
	return QRect(
		width() - st::boxRowPadding.right() - size.width(),
		(height() - size.height()) / 2,
		size.width(),
		size.height());
}

void ScriptRow::mousePressEvent(QMouseEvent *e) {
	_pressed = e->pos();
	RippleButton::mousePressEvent(e);
}

QImage ScriptRow::prepareRippleMask() const {
	return Ui::RippleAnimation::RectMask(size());
}

void ScriptRow::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	p.fillRect(e->rect(), isOver() ? st::windowBgOver : st::windowBg);
	paintRipple(p, 0, 0);
	const auto padding = st::boxRowPadding.left();
	const auto size = style::ConvertScale(40);
	const auto iconRect = QRect(padding, (height() - size) / 2, size, size);
	_icon.paint(p, _state, iconRect);
	const auto toggle = toggleRect();
	_toggle.paint(p, toggle.x(), toggle.y(), width());
	const auto left = iconRect.x() + size + padding;
	const auto available = std::max(toggle.x() - left - padding, 0);
	const auto lines = st::semiboldFont->height + st::normalFont->height;
	const auto top = (height() - lines) / 2;
	p.setFont(st::semiboldFont);
	p.setPen(st::windowFg);
	Ui::DrawTextLeft(
		p,
		left,
		top,
		width(),
		st::semiboldFont->elided(_state.name, available));
	p.setFont(st::normalFont);
	p.setPen(StatusColor(_state));
	Ui::DrawTextLeft(
		p,
		left,
		top + st::semiboldFont->height,
		width(),
		st::normalFont->elided(StatusText(_state), available));
}

[[nodiscard]] QString LevelFilterId(LevelFilter filter) {
	switch (filter) {
	case LevelFilter::All: return u"all"_q;
	case LevelFilter::Info: return u"info"_q;
	case LevelFilter::Warnings: return u"warnings"_q;
	case LevelFilter::Errors: return u"errors"_q;
	}
	Unexpected("Filter in Tele::Scripting::LevelFilterId.");
}

[[nodiscard]] LevelFilter LevelFilterFromId(const QString &id) {
	for (const auto filter : {
			LevelFilter::All,
			LevelFilter::Info,
			LevelFilter::Warnings,
			LevelFilter::Errors }) {
		if (LevelFilterId(filter) == id) {
			return filter;
		}
	}
	return LevelFilter::All;
}

[[nodiscard]] bool IsError(const ScriptLogLine &line) {
	return (line.level == u"error"_q) || (line.level == u"fault"_q);
}

[[nodiscard]] bool IsWarning(const ScriptLogLine &line) {
	return (line.level == u"warning"_q);
}

[[nodiscard]] QString LineTime(const ScriptLogLine &line) {
	return QDateTime::fromMSecsSinceEpoch(line.time).toString(u"HH:mm:ss"_q);
}

[[nodiscard]] QString CopyText(const ScriptLogLine &line) {
	return QDateTime::fromMSecsSinceEpoch(line.time).toString(
		u"HH:mm:ss.zzz"_q)
		+ u" ["_q
		+ line.level
		+ u"] "_q
		+ line.text;
}

class LogView final : public Ui::RpWidget {
public:
	LogView(QWidget *parent, std::shared_ptr<Ui::Show> show, int limit);

	void setLines(const std::vector<ScriptLogLine> &lines);
	void append(const ScriptLogLine &line);
	void setFilter(LevelFilter filter, const QString &query);
	[[nodiscard]] QString shownText() const;

private:
	struct Row {
		int index = 0;
		int top = 0;
		int height = 0;
	};

	int resizeGetHeight(int newWidth) override;
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;

	[[nodiscard]] bool shown(const ScriptLogLine &line) const;
	[[nodiscard]] int textLeft() const;
	[[nodiscard]] int rowHeight(const ScriptLogLine &line, int width) const;
	[[nodiscard]] int rowAt(int y) const;
	[[nodiscard]] int emptyHeight() const;
	void relayout();
	void setSelected(int selected);
	void copy(const QString &text);

	const std::shared_ptr<Ui::Show> _show;
	const int _limit = 0;
	const style::font _font;
	std::deque<ScriptLogLine> _lines;
	std::vector<Row> _rows;
	LevelFilter _filter = LevelFilter::All;
	QString _query;
	int _selected = -1;
	base::unique_qptr<Ui::PopupMenu> _menu;

};

LogView::LogView(
	QWidget *parent,
	std::shared_ptr<Ui::Show> show,
	int limit)
: RpWidget(parent)
, _show(std::move(show))
, _limit(limit)
, _font(st::normalFont->monospace()) {
	setMouseTracking(true);
}

void LogView::setLines(const std::vector<ScriptLogLine> &lines) {
	_lines = { begin(lines), end(lines) };
	relayout();
}

void LogView::append(const ScriptLogLine &line) {
	_lines.push_back(line);
	if (int(_lines.size()) > kMaxLogLines) {
		_lines.erase(begin(_lines), begin(_lines) + kTrimLogLines);
		relayout();
		return;
	} else if (!shown(line)) {
		return;
	} else if (_limit > 0 || !width()) {
		relayout();
		return;
	}
	const auto top = _rows.empty()
		? 0
		: (_rows.back().top + _rows.back().height);
	const auto height = rowHeight(line, width());
	_rows.push_back({
		.index = int(_lines.size()) - 1,
		.top = top,
		.height = height,
	});
	resize(width(), top + height);
	update(0, top, width(), height);
}

void LogView::setFilter(LevelFilter filter, const QString &query) {
	_filter = filter;
	_query = query.trimmed();
	relayout();
}

QString LogView::shownText() const {
	auto result = QStringList();
	for (const auto &row : _rows) {
		result.push_back(CopyText(_lines[row.index]));
	}
	return result.join('\n');
}

bool LogView::shown(const ScriptLogLine &line) const {
	const auto level = (_filter == LevelFilter::All)
		|| ((_filter == LevelFilter::Errors) && IsError(line))
		|| ((_filter == LevelFilter::Warnings) && IsWarning(line))
		|| ((_filter == LevelFilter::Info)
			&& !IsError(line)
			&& !IsWarning(line));
	return level
		&& (_query.isEmpty()
			|| line.text.contains(_query, Qt::CaseInsensitive));
}

int LogView::textLeft() const {
	return st::boxRowPadding.left()
		+ _font->width(u"00:00:00"_q)
		+ _font->spacew * 2;
}

int LogView::rowHeight(const ScriptLogLine &line, int width) const {
	const auto available = std::max(
		width - textLeft() - st::boxRowPadding.right(),
		_font->spacew);
	const auto text = QFontMetrics(_font->f).boundingRect(
		QRect(0, 0, available, 1 << 20),
		Qt::TextWrapAnywhere,
		line.text).height();
	return std::max(text, _font->height) + style::ConvertScale(6);
}

int LogView::emptyHeight() const {
	return _font->height * 3;
}

void LogView::relayout() {
	_rows.clear();
	const auto from = (_limit > 0)
		? [&] {
			auto count = 0;
			auto i = int(_lines.size());
			while (i > 0 && count < _limit) {
				if (shown(_lines[--i])) {
					++count;
				}
			}
			return i;
		}()
		: 0;
	auto top = 0;
	const auto w = width();
	for (auto i = from; i != int(_lines.size()); ++i) {
		if (shown(_lines[i])) {
			const auto height = w ? rowHeight(_lines[i], w) : 0;
			_rows.push_back({ .index = i, .top = top, .height = height });
			top += height;
		}
	}
	_selected = -1;
	if (w) {
		resize(w, _rows.empty() ? emptyHeight() : top);
	}
	update();
}

int LogView::resizeGetHeight(int newWidth) {
	auto top = 0;
	for (auto &row : _rows) {
		row.top = top;
		row.height = rowHeight(_lines[row.index], newWidth);
		top += row.height;
	}
	return _rows.empty() ? emptyHeight() : top;
}

int LogView::rowAt(int y) const {
	const auto i = ranges::upper_bound(_rows, y, ranges::less(), &Row::top);
	if (i == begin(_rows)) {
		return -1;
	}
	const auto index = int(i - begin(_rows)) - 1;
	const auto &row = _rows[index];
	return (y < row.top + row.height) ? index : -1;
}

void LogView::setSelected(int selected) {
	if (_selected == selected) {
		return;
	}
	const auto repaint = [&](int index) {
		if (index >= 0 && index < int(_rows.size())) {
			update(0, _rows[index].top, width(), _rows[index].height);
		}
	};
	repaint(_selected);
	_selected = selected;
	repaint(_selected);
}

void LogView::mouseMoveEvent(QMouseEvent *e) {
	setSelected(rowAt(e->pos().y()));
}

void LogView::leaveEventHook(QEvent *e) {
	setSelected(-1);
}

void LogView::copy(const QString &text) {
	QGuiApplication::clipboard()->setText(text);
	_show->showToast(Lower(u"Copied."_q));
}

void LogView::contextMenuEvent(QContextMenuEvent *e) {
	const auto index = rowAt(e->pos().y());
	_menu = base::make_unique_q<Ui::PopupMenu>(this, st::popupMenuWithIcons);
	if (index >= 0) {
		const auto text = CopyText(_lines[_rows[index].index]);
		_menu->addAction(Lower(u"Copy the line"_q), [=] {
			copy(text);
		}, &st::menuIconCopy);
	}
	if (!_rows.empty()) {
		_menu->addAction(Lower(u"Copy everything shown"_q), [=] {
			copy(shownText());
		}, &st::menuIconCopy);
	}
	if (_menu->empty()) {
		_menu = nullptr;
		return;
	}
	_menu->popup(e->globalPos());
}

void LogView::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto clip = e->rect();
	p.setFont(_font);
	if (_rows.empty()) {
		p.setPen(st::windowSubTextFg);
		p.drawText(
			rect(),
			Qt::AlignCenter,
			(_lines.empty()
				? Lower(u"Nothing logged yet."_q)
				: Lower(u"Nothing found."_q)));
		return;
	}
	const auto left = st::boxRowPadding.left();
	const auto textX = textLeft();
	const auto textWidth = std::max(
		width() - textX - st::boxRowPadding.right(),
		_font->spacew);
	const auto bar = style::ConvertScale(3);
	const auto pad = style::ConvertScale(3);
	const auto first = ranges::upper_bound(
		_rows,
		clip.y(),
		ranges::less(),
		[](const Row &row) { return row.top + row.height; });
	for (auto i = first; i != end(_rows) && i->top < clip.y() + clip.height(); ++i) {
		const auto &line = _lines[i->index];
		const auto error = IsError(line);
		const auto warning = IsWarning(line);
		const auto rect = QRect(0, i->top, width(), i->height);
		if (error || warning) {
			auto color = (error ? st::boxTextFgError : st::settingsIconBg3)->c;
			p.fillRect(QRect(0, i->top, bar, i->height), color);
			color.setAlphaF(0.12);
			p.fillRect(rect, color);
		}
		if (int(i - begin(_rows)) == _selected) {
			p.fillRect(rect, st::windowBgOver);
		}
		p.setPen(st::windowSubTextFg);
		p.drawText(
			left,
			i->top + pad + _font->ascent,
			LineTime(line));
		p.setPen(error ? st::boxTextFgError : st::windowFg);
		p.drawText(
			QRect(textX, i->top + pad, textWidth, i->height - pad),
			Qt::TextWrapAnywhere,
			line.text);
	}
}

struct Manager {
	not_null<Main::Session*> session;
	not_null<Ui::SeparatePanel*> panel;
	std::shared_ptr<Main::SessionShow> show;
	QString query;
	Filter filter = Filter::All;
	Fn<void(Fn<void()>)> leave;
};

struct Opened {
	std::unique_ptr<Ui::SeparatePanel> panel;
	std::shared_ptr<Manager> manager;
};

[[nodiscard]] QSize &LastSize() {
	static auto result = QSize();
	return result;
}

[[nodiscard]] base::flat_map<not_null<Main::Session*>, Opened> &Panels() {
	static auto result = base::flat_map<not_null<Main::Session*>, Opened>();
	return result;
}

[[nodiscard]] std::optional<ScriptState> FindScript(
		not_null<Main::Session*> session,
		const QString &id) {
	auto scripts = Scripts(session);
	const auto i = ranges::find(scripts, id, &ScriptState::id);
	return (i != end(scripts)) ? std::make_optional(*i) : std::nullopt;
}

[[nodiscard]] base::unique_qptr<Ui::RpWidget> MakePage(
		not_null<QWidget*> parent,
		Fn<void(not_null<Ui::VerticalLayout*>)> fillTop,
		Fn<void(
			not_null<Ui::VerticalLayout*>,
			not_null<Ui::ScrollArea*>)> fill) {
	auto result = base::make_unique_q<Ui::RpWidget>(parent);
	const auto raw = result.get();
	const auto top = Ui::CreateChild<Ui::VerticalLayout>(raw);
	const auto scroll = Ui::CreateChild<Ui::ScrollArea>(raw, st::boxScroll);
	const auto content = scroll->setOwnedWidget(
		object_ptr<Ui::VerticalLayout>(scroll));
	top->paintRequest(
	) | rpl::on_next([=](QRect clip) {
		auto p = QPainter(top);
		p.fillRect(clip, st::windowBg);
		if (top->height() > 0) {
			p.fillRect(
				0,
				top->height() - st::lineWidth,
				top->width(),
				st::lineWidth,
				st::shadowFg);
		}
	}, top->lifetime());
	rpl::combine(
		raw->sizeValue(),
		top->heightValue()
	) | rpl::on_next([=](QSize size, int height) {
		top->resizeToWidth(size.width());
		top->moveToLeft(0, 0);
		scroll->setGeometry(
			0,
			height,
			size.width(),
			std::max(size.height() - height, 0));
		content->resizeToWidth(size.width());
	}, raw->lifetime());
	if (fillTop) {
		fillTop(top);
	}
	fill(content, scroll);
	return result;
}

void Toast(const std::shared_ptr<Manager> &manager, const QString &text) {
	manager->show->showToast(text);
}

void ShowList(std::shared_ptr<Manager> manager);
void ShowScript(std::shared_ptr<Manager> manager, const QString &id);

void Leave(const std::shared_ptr<Manager> &manager, Fn<void()> done) {
	if (const auto leave = manager->leave) {
		leave(std::move(done));
	} else {
		done();
	}
}

void ShowEditor(std::shared_ptr<Manager> manager, const QString &path) {
	const auto name = QFileInfo(path).fileName();
	auto editor = MakeScriptEditor(manager->panel, {
		.path = path,
		.toast = [=](const QString &text) { Toast(manager, text); },
		.saved = [=] {
			ScriptFilesChanged();
			Toast(manager, Lower(u"Saved %1."_q).arg(name));
		},
	});
	if (!editor.widget) {
		return;
	}
	const auto weak = QPointer<QWidget>(editor.widget.get());
	const auto save = editor.save;
	manager->leave = [=, changed = editor.changed](Fn<void()> done) {
		const auto finish = [=] {
			manager->leave = nullptr;
			done();
		};
		if (!weak || !changed()) {
			finish();
			return;
		}
		manager->show->show(Ui::MakeConfirmBox({
			.text = Lower(u"Save your changes to %1?"_q).arg(name),
			.confirmed = [=](Fn<void()> close) {
				close();
				if (!weak || save()) {
					finish();
				}
			},
			.cancelled = [=](Fn<void()> close) {
				close();
				finish();
			},
			.confirmText = Lower(u"Save"_q),
			.cancelText = Lower(u"Discard"_q),
			.strictCancel = true,
		}));
	};
	manager->show->hideLayer(anim::type::instant);
	manager->panel->setTitle(rpl::single(name));
	manager->panel->setBackAllowed(true);
	manager->panel->showInner(std::move(editor.widget));
}

void EditScript(std::shared_ptr<Manager> manager, const ScriptState &state) {
	const auto files = state.folder
		? ScriptEditorFiles(state.root, state.path)
		: QStringList{ state.path };
	if (files.size() == 1) {
		ShowEditor(manager, files.front());
		return;
	}
	const auto root = state.root;
	manager->show->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(Lower(u"Edit a file"_q)));
		for (const auto &path : files) {
			Settings::AddButtonWithIcon(
				box->verticalLayout(),
				rpl::single(QDir(root).relativeFilePath(path)),
				st::settingsButtonNoIcon
			)->setClickedCallback([=] {
				ShowEditor(manager, path);
			});
		}
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void EnableScript(
		const std::shared_ptr<Manager> &manager,
		const QString &id,
		bool enabled) {
	SetScriptEnabled(manager->session, id, enabled);
	if (enabled) {
		ShowScriptApproval(manager->show, manager->session, id);
	}
}

[[nodiscard]] std::optional<QUrl> ParseLink(const QString &text) {
	const auto url = QUrl(text.trimmed());
	return AllowedScriptLink(url) ? std::make_optional(url) : std::nullopt;
}

[[nodiscard]] QStringList GrantsBeyond(
		const QStringList &from,
		const QStringList &to) {
	auto error = QString();
	const auto was = Permissions::Parse(from, error);
	auto result = QStringList();
	for (const auto &grant : Permissions::Parse(to, error).strings()) {
		if (!was.covers(Permissions::Parse(QStringList{ grant }, error))) {
			result.push_back(u"\u2022 "_q + DescribeGrant(grant));
		}
	}
	return result;
}

[[nodiscard]] QStringList GrantChanges(
		const QStringList &was,
		const QStringList &now,
		bool enabled) {
	const auto added = GrantsBeyond(was, now);
	const auto removed = GrantsBeyond(now, was);
	auto result = QStringList();
	if (!added.isEmpty()) {
		result.push_back(Lower(u"New grants:"_q)
			+ u"\n"_q
			+ added.join('\n')
			+ (enabled
				? (u"\n"_q + Lower(u"It waits for your approval of "
					"them before it runs again."_q))
				: QString()));
	}
	if (!removed.isEmpty()) {
		result.push_back(Lower(u"No longer asks for:"_q)
			+ u"\n"_q
			+ removed.join('\n'));
	}
	if (added.isEmpty() && removed.isEmpty()) {
		result.push_back(Lower(u"It asks for the same grants."_q));
	}
	return result;
}

void ConfirmReplace(
		const std::shared_ptr<Manager> &manager,
		const QString &id,
		const QString &question,
		const QStringList &grants,
		Fn<void()> write) {
	const auto state = FindScript(manager->session, id);
	auto paragraphs = QStringList{ question };
	paragraphs.append(GrantChanges(
		state ? state->declared : QStringList(),
		grants,
		state && state->enabled));
	manager->show->show(Ui::MakeConfirmBox({
		.text = paragraphs.join(u"\n\n"_q),
		.confirmed = [=](Fn<void()> close) {
			write();
			close();
		},
		.confirmText = Lower(u"Replace"_q),
	}));
}

void InstallPackage(
		std::shared_ptr<Manager> manager,
		const QString &name,
		const QByteArray &bytes,
		const QString &source,
		const QString &etag) {
	const auto package = ReadScriptPackage(bytes);
	if (!package.error.isEmpty()) {
		Toast(manager, package.error);
		return;
	}
	const auto id = ScriptPackageId(package, name);
	if (id.isEmpty()) {
		Toast(manager, Lower(u"Can't use %1 as a script folder name."_q).arg(
			QFileInfo(name).fileName()));
		return;
	}
	const auto peek = PeekScriptContent(ScriptPackageEntry(package));
	if (const auto unmet = TeleRequirementError(peek.tele); !unmet.isEmpty()) {
		Toast(manager, unmet);
		return;
	}
	const auto write = [=] {
		const auto error = InstallScriptPackage(id, package);
		if (error.isEmpty()) {
			ScriptFilesChanged();
			SetScriptSource(id, source, etag, peek.version);
		}
		Toast(manager, error.isEmpty()
			? Lower(u"Installed %1. It stays off until you turn it on."_q)
				.arg(id)
			: error);
	};
	if (QFileInfo::exists(QDir(ScriptsFolder()).absoluteFilePath(id))) {
		ConfirmReplace(
			manager,
			id,
			Lower(u"The .zip installs into the folder %1, which is already "
				"in the scripts folder. Replace it?"_q).arg(id),
			peek.grants,
			write);
	} else {
		write();
	}
}

void Install(
		std::shared_ptr<Manager> manager,
		const QString &name,
		const QByteArray &bytes,
		const QString &source,
		const QString &etag) {
	if (IsScriptPackage(bytes)) {
		InstallPackage(manager, name, bytes, source, etag);
		return;
	}
	const auto target = ScriptInstallTarget(name);
	const auto unmet = TeleRequirementError(PeekScriptContent(bytes).tele);
	if (target.isEmpty()) {
		Toast(
			manager,
			Lower(u"A script is a .ts or .js file or a .zip package."_q));
		return;
	} else if (!unmet.isEmpty()) {
		Toast(manager, unmet);
		return;
	}
	const auto shown = QFileInfo(target).fileName();
	const auto write = [=] {
		const auto error = InstallScript(name, bytes);
		if (error.isEmpty()) {
			ScriptFilesChanged();
			SetScriptSource(
				shown,
				source,
				etag,
				PeekScriptContent(bytes).version);
		}
		Toast(manager, error.isEmpty()
			? Lower(u"Installed %1. It stays off until you turn it on."_q)
				.arg(shown)
			: error);
	};
	if (!QFile::exists(target)) {
		write();
		return;
	}
	ConfirmReplace(
		manager,
		shown,
		Lower(u"%1 is already in the scripts folder. Replace it?"_q).arg(shown),
		PeekScriptContent(bytes).grants,
		write);
}

void InstallFromFile(std::shared_ptr<Manager> manager) {
	FileDialog::GetOpenPath(
		manager->panel.get(),
		Lower(u"Install a script"_q),
		u"Scripts (*.ts *.js *.zip)"_q,
		[=](FileDialog::OpenResult &&result) {
			if (result.paths.isEmpty()) {
				return;
			}
			const auto path = result.paths.front();
			auto file = QFile(path);
			if (!file.open(QIODevice::ReadOnly)) {
				Toast(manager, Lower(u"Can't read %1."_q).arg(
					QDir::toNativeSeparators(path)));
				return;
			}
			Install(
				manager,
				QFileInfo(path).fileName(),
				file.readAll(),
				QString(),
				QString());
		});
}

void Download(std::shared_ptr<Manager> manager, const QUrl &url) {
	Toast(manager, Lower(u"Downloading %1\u2026"_q).arg(url.fileName()));
	DownloadScript(url, QString(), kMaxDownload, [=](ScriptDownload result) {
		if (!result.error.isEmpty()) {
			Toast(manager, Lower(u"Can't download it: %1"_q).arg(
				result.error));
			return;
		}
		Install(
			manager,
			result.name.isEmpty() ? url.fileName() : result.name,
			result.content,
			url.toString(),
			result.etag);
	});
}

void InstallFromLink(std::shared_ptr<Manager> manager, const QString &link) {
	manager->show->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(Lower(u"Install from a link"_q)));
		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			Lower(u"A direct link to a .ts or .js file or a .zip package. "
				"It goes into the scripts folder and stays off until you "
				"turn it on. tele checks the link for new versions."_q),
			st::boxDividerLabel));
		Ui::AddSkip(box->verticalLayout());
		const auto field = box->addRow(object_ptr<Ui::InputField>(
			box,
			st::defaultInputField,
			rpl::single(u"https://example.com/script.ts"_q)));
		if (!link.isEmpty()) {
			field->setText(link);
			field->setCursorPosition(int(link.size()));
		}
		box->setFocusCallback([=] {
			field->setFocusFast();
		});
		const auto submit = [=] {
			const auto url = ParseLink(field->getLastText());
			if (!url) {
				field->showError();
				return;
			}
			box->closeBox();
			Download(manager, *url);
		};
		field->submits() | rpl::on_next(submit, field->lifetime());
		box->addButton(rpl::single(Lower(u"Install"_q)), submit);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void FillMenu(
		std::shared_ptr<Manager> manager,
		const Ui::Menu::MenuCallback &add) {
	add(Lower(u"Install from a file"_q), [=] {
		InstallFromFile(manager);
	}, &st::menuIconDownload);
	add(Lower(u"Install from a link"_q), [=] {
		InstallFromLink(manager, QString());
	}, &st::menuIconLink);
	if (Mobile::Enabled()) {
		add(Lower(u"New script"_q), [=] {
			manager->show->show(Box(NewScriptBox, [=](const QString &path) {
				ScriptFilesChanged();
				Leave(manager, [=] { ShowEditor(manager, path); });
			}));
		}, &st::menuIconEdit);
	}
	if constexpr (!::Platform::IsMobile()) {
		add(Lower(u"Open the scripts folder"_q), [=] {
			PrepareScriptsFolder();
			QDesktopServices::openUrl(QUrl::fromLocalFile(ScriptsFolder()));
		}, &st::menuIconShowInFolder);
		add(Lower(u"Rescan the scripts folder"_q), [=] {
			RescanScripts(manager->session);
			Toast(manager, Lower(u"Rescanned the scripts folder."_q));
		}, &st::menuIconRestore);
		add(Lower(u"Change the folder"_q), [=] {
			FileDialog::GetFolder(
				manager->panel.get(),
				Lower(u"Scripts folder"_q),
				QDir::toNativeSeparators(QDir::cleanPath(ScriptsFolder())),
				[=](QString &&result) {
					if (!result.isEmpty()) {
						SetScriptsFolder(result);
					}
				});
		}, &st::menuIconEdit);
		if (ScriptsFolder() != DefaultScriptsFolder()) {
			add(Lower(u"Use the default folder"_q), [=] {
				SetScriptsFolder(QString());
			}, &st::menuIconRestore);
		}
	}
	add(Lower(u"MTProto console"_q), [=] {
		if constexpr (::Platform::IsMobile()) {
			const auto session = manager->session;
			Leave(manager, [=] {
				manager->panel->hideGetDuration();
				if (const auto window = session->tryResolveWindow()) {
					ShowMtpConsole(window->uiShow());
				}
			});
		} else {
			ShowMtpConsole(manager->show);
		}
	}, &st::menuIconExperimental);
}

void FillList(
		std::shared_ptr<Manager> manager,
		not_null<Ui::VerticalLayout*> top,
		not_null<Ui::VerticalLayout*> content) {
	const auto session = manager->session;
	const auto search = top->add(object_ptr<Ui::MultiSelect>(
		top,
		st::defaultMultiSelect,
		rpl::single(Lower(u"Search scripts"_q)),
		manager->query));
	auto tabs = std::vector<Ui::SubTabs::Tab>();
	for (const auto &[filter, name] : {
			std::pair{ Filter::All, u"All"_q },
			std::pair{ Filter::On, u"On"_q },
			std::pair{ Filter::Off, u"Off"_q },
			std::pair{ Filter::Problems, u"Need attention"_q } }) {
		tabs.push_back({
			.id = FilterId(filter),
			.text = { Lower(name) },
		});
	}
	const auto subtabs = top->add(
		object_ptr<Ui::SubTabs>(
			top,
			st::defaultSubTabs,
			Ui::SubTabs::Options{
				.selected = FilterId(manager->filter),
				.centered = true,
			},
			std::move(tabs)),
		QMargins(
			0,
			st::boxRowPadding.left() / 2,
			0,
			st::boxRowPadding.left() / 2));
	const auto list = content->add(object_ptr<Ui::VerticalLayout>(content));
	Ui::AddSkip(content);
	Ui::AddDividerText(
		content,
		rpl::single(::Platform::IsMobile()
			? Lower(u"Scripts run separately for each account. A new one "
				"stays off until you turn it on here; saving a script "
				"restarts it. They pause while tele is in the "
				"background."_q)
			: Lower(u"Scripts live in %1 and run separately for each "
				"account. A new one stays off until you turn it on here; "
				"saving a script restarts it. Files and folders starting "
				"with _ are skipped, keep shared helpers there."_q).arg(
					ShownPath(ScriptsFolder()))));

	const auto ids = content->lifetime().make_state<std::vector<QString>>();
	const auto rows = content->lifetime().make_state<
		std::vector<not_null<ScriptRow*>>>();
	const auto refresh = [=] {
		const auto all = Scripts(session);
		auto scripts = std::vector<ScriptState>();
		for (const auto &script : all) {
			if (Matches(manager->filter, script)
				&& MatchesQuery(manager->query, script)) {
				scripts.push_back(script);
			}
		}
		auto now = std::vector<QString>();
		for (const auto &script : scripts) {
			now.push_back(script.id);
		}
		if (now == *ids && !now.empty()) {
			for (auto i = 0; i != int(scripts.size()); ++i) {
				(*rows)[i]->setState(scripts[i]);
			}
			return;
		}
		*ids = std::move(now);
		rows->clear();
		list->clear();
		if (scripts.empty()) {
			list->add(
				MakeMascotEmptyState(
					list,
					MascotFace::Look,
					rpl::single((all.empty() && ::Platform::IsMobile())
						? Lower(u"No scripts yet. Install one or write your "
							"own from the \u22ee menu."_q)
						: all.empty()
						? Lower(u"No scripts yet. Put a .ts or .js file, or "
							"a folder with an index.ts, into the scripts "
							"folder, or install one from the \u22ee menu."_q)
						: Lower(u"Nothing here."_q)),
					st::boxDividerLabel),
				st::boxRowPadding);
		}
		for (const auto &script : scripts) {
			const auto id = script.id;
			rows->push_back(list->add(object_ptr<ScriptRow>(
				list,
				script,
				[=](bool enabled) { EnableScript(manager, id, enabled); },
				[=] { ShowScript(manager, id); })));
		}
		list->resizeToWidth(content->width());
	};
	subtabs->activated(
	) | rpl::on_next([=](const QString &id) {
		subtabs->setActiveTab(id);
		manager->filter = FilterFromId(id);
		refresh();
	}, subtabs->lifetime());
	search->setQueryChangedCallback([=](const QString &query) {
		manager->query = query;
		refresh();
	});
	search->setSubmittedCallback([=](Qt::KeyboardModifiers) {
		if (ids->size() == 1) {
			ShowScript(manager, ids->front());
		}
	});
	crl::on_main(search, [=] {
		search->setInnerFocus();
	});
	refresh();
	ScriptsChanged(session) | rpl::on_next(refresh, content->lifetime());
}

void ShowList(std::shared_ptr<Manager> manager) {
	const auto panel = manager->panel;
	panel->setTitle(rpl::single(Lower(u"Scripts"_q)));
	panel->setBackAllowed(false);
	const auto top = std::make_shared<Ui::VerticalLayout*>(nullptr);
	panel->showInner(MakePage(panel, [=](not_null<Ui::VerticalLayout*> t) {
		*top = t;
	}, [=](
			not_null<Ui::VerticalLayout*> content,
			not_null<Ui::ScrollArea*>) {
		FillList(manager, *top, content);
	}));
}

void AddHeader(
		not_null<Ui::VerticalLayout*> body,
		const ScriptState &state) {
	const auto padding = st::boxRowPadding.left();
	const auto size = style::ConvertScale(64);
	const auto header = body->add(object_ptr<Ui::RpWidget>(body));
	header->resize(0, size + padding * 2);
	const auto icon = header->lifetime().make_state<ScriptIcon>();
	auto details = QStringList();
	if (!state.version.isEmpty()) {
		details.push_back(Lower(u"version %1"_q).arg(state.version));
	}
	if (!state.author.isEmpty()) {
		details.push_back(Lower(u"by %1"_q).arg(state.author));
	}
	if (state.app) {
		details.push_back(Lower(u"for the whole app"_q));
	}
	details.push_back(QFileInfo(state.folder ? state.root : state.path)
		.fileName());
	const auto line = details.join(u" \u00B7 "_q);
	header->paintRequest(
	) | rpl::on_next([=] {
		auto p = QPainter(header);
		icon->paint(p, state, QRect(padding, padding, size, size));
		const auto left = padding * 2 + size;
		const auto available = std::max(header->width() - left - padding, 0);
		auto font = st::semiboldFont->f;
		font.setPixelSize(style::ConvertScale(18));
		const auto metrics = QFontMetrics(font);
		const auto top = padding
			+ (size - metrics.height() - st::normalFont->height) / 2;
		p.setFont(font);
		p.setPen(st::windowFg);
		p.drawText(
			left,
			top + metrics.ascent(),
			metrics.elidedText(state.name, Qt::ElideRight, available));
		p.setFont(st::normalFont);
		p.setPen(st::windowSubTextFg);
		Ui::DrawTextLeft(
			p,
			left,
			top + metrics.height(),
			header->width(),
			st::normalFont->elided(line, available));
	}, header->lifetime());
	if (!state.description.isEmpty()) {
		body->add(
			object_ptr<Ui::FlatLabel>(body, state.description, st::boxLabel),
			st::boxRowPadding);
	}
	if (!state.homepage.isEmpty()) {
		const auto link = body->add(
			object_ptr<Ui::FlatLabel>(
				body,
				rpl::single(Ui::Text::Link(state.homepage, state.homepage)),
				st::boxDividerLabel),
			st::boxRowPadding);
		link->setLinksTrusted();
	}
}

void ReportCheck(
		const std::shared_ptr<Manager> &manager,
		const QString &id,
		const QString &error) {
	if (!error.isEmpty()) {
		Toast(manager, Lower(u"Can't check for updates: %1"_q).arg(error));
		return;
	}
	const auto state = FindScript(manager->session, id);
	Toast(manager, (state && !state->update.isEmpty())
		? Lower(u"Update available: %1"_q).arg(state->update)
		: Lower(u"It's up to date."_q));
}

void ConfirmUpdate(
		std::shared_ptr<Manager> manager,
		const QString &id,
		const QString &source,
		ScriptDownload download) {
	const auto state = FindScript(manager->session, id);
	if (!state) {
		return;
	} else if (state->folder != IsScriptPackage(download.content)) {
		Toast(manager, Lower(u"The update link points to a different kind "
			"of script."_q));
		return;
	}
	auto package = std::optional<ScriptPackage>();
	if (state->folder) {
		package = ReadScriptPackage(download.content);
		if (!package->error.isEmpty()) {
			Toast(manager, package->error);
			return;
		} else if (SameScriptPackage(state->root, *package)) {
			Toast(manager, Lower(u"It's up to date."_q));
			return;
		}
	} else if (auto current = QFile(state->path)
		; current.open(QIODevice::ReadOnly)
		&& current.readAll() == download.content) {
		Toast(manager, Lower(u"It's up to date."_q));
		return;
	}
	const auto peek = PeekScriptContent(package
		? ScriptPackageEntry(*package)
		: download.content);
	if (const auto unmet = TeleRequirementError(peek.tele); !unmet.isEmpty()) {
		Toast(manager, unmet);
		return;
	}
	auto paragraphs = QStringList();
	const auto versioned = !state->version.isEmpty()
		&& !peek.version.isEmpty();
	paragraphs.push_back(::Platform::IsMobile()
		? (versioned
			? Lower(u"Update %1 from %2 to %3?"_q).arg(
				state->name,
				state->version,
				peek.version)
			: Lower(u"Update %1?"_q).arg(state->name))
		: package
		? (versioned
			? Lower(u"Update %1 from %2 to %3? Its folder is replaced and "
				"the old one goes to the recycle bin."_q).arg(
					state->name,
					state->version,
					peek.version)
			: Lower(u"Update %1? Its folder is replaced and the old one "
				"goes to the recycle bin."_q).arg(state->name))
		: versioned
		? Lower(u"Update %1 from %2 to %3? Its file is replaced and the "
			"old one goes to the recycle bin."_q).arg(
				state->name,
				state->version,
				peek.version)
		: Lower(u"Update %1? Its file is replaced and the old one goes "
			"to the recycle bin."_q).arg(state->name));
	paragraphs.append(GrantChanges(
		state->declared,
		peek.grants,
		state->enabled));
	const auto name = state->name;
	const auto content = download.content;
	const auto etag = download.etag;
	const auto version = peek.version;
	manager->show->show(Ui::MakeConfirmBox({
		.text = paragraphs.join(u"\n\n"_q),
		.confirmed = [=](Fn<void()> close) {
			close();
			const auto error = package
				? InstallScriptPackage(id, *package)
				: UpdateScript(id, content);
			if (!error.isEmpty()) {
				Toast(manager, error);
				return;
			}
			ScriptFilesChanged();
			SetScriptSource(id, source, etag, version);
			Toast(manager, version.isEmpty()
				? Lower(u"Updated %1."_q).arg(name)
				: Lower(u"Updated %1 to %2."_q).arg(name, version));
		},
		.confirmText = Lower(u"Update"_q),
	}));
}

void UpdateFromSource(std::shared_ptr<Manager> manager, const QString &id) {
	const auto state = FindScript(manager->session, id);
	const auto url = state ? ParseLink(state->source) : std::nullopt;
	if (!url) {
		return;
	}
	const auto source = state->source;
	Toast(manager, Lower(u"Downloading %1\u2026"_q).arg(url->fileName()));
	const auto limit = state->folder
		? kScriptPackageDownloadLimit
		: kMaxUpdate;
	DownloadScript(*url, QString(), limit, [=](ScriptDownload result) {
		if (!result.error.isEmpty()) {
			Toast(manager, Lower(u"Can't download it: %1"_q).arg(
				result.error));
			return;
		}
		ConfirmUpdate(manager, id, source, std::move(result));
	});
}

void EditUpdateLink(
		std::shared_ptr<Manager> manager,
		const QString &id,
		const QString &current,
		bool folder) {
	manager->show->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(rpl::single(Lower(u"Update link"_q)));
		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			(folder
				? Lower(u"A direct link to the newest version of this "
					"script's .zip package. tele checks it when you open "
					"the Scripts manager and every 6 hours, and offers an "
					"update when its version is newer. Leave it empty to "
					"stop checking."_q)
				: Lower(u"A direct link to the newest version of this .ts "
					"or .js file. tele checks it when you open the Scripts "
					"manager and every 6 hours, and offers an update when "
					"its version is newer. Leave it empty to stop "
					"checking."_q)),
			st::boxDividerLabel));
		Ui::AddSkip(box->verticalLayout());
		const auto field = box->addRow(object_ptr<Ui::InputField>(
			box,
			st::defaultInputField,
			rpl::single(folder
				? u"https://example.com/script.zip"_q
				: u"https://example.com/script.ts"_q)));
		if (!current.isEmpty()) {
			field->setText(current);
			field->setCursorPosition(int(current.size()));
		}
		box->setFocusCallback([=] {
			field->setFocusFast();
		});
		const auto submit = [=] {
			const auto text = field->getLastText().trimmed();
			if (text.isEmpty()) {
				box->closeBox();
				SetScriptSource(id, QString());
				return;
			}
			const auto url = ParseLink(text);
			if (!url) {
				field->showError();
				return;
			}
			box->closeBox();
			const auto link = url->toString();
			if (link == current) {
				return;
			}
			SetScriptSource(id, link);
			CheckScriptUpdates(id, [=](QString error) {
				ReportCheck(manager, id, error);
			});
		};
		field->submits() | rpl::on_next(submit, field->lifetime());
		box->addButton(rpl::single(Lower(u"Save"_q)), submit);
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void AddUpdates(
		std::shared_ptr<Manager> manager,
		not_null<Ui::VerticalLayout*> body,
		const ScriptState &state) {
	if (!state.folder && ScriptInstallTarget(state.id).isEmpty()) {
		return;
	}
	const auto id = state.id;
	const auto source = state.source;
	const auto folder = state.folder;
	Ui::AddSkip(body);
	Ui::AddDivider(body);
	Ui::AddSkip(body);
	Ui::AddSubsectionTitle(body, rpl::single(Lower(u"Updates"_q)));
	const auto label = body->add(
		object_ptr<Ui::FlatLabel>(
			body,
			(source.isEmpty()
				? Lower(u"No update link: it was installed from a file or "
					"copied into the folder."_q)
				: Lower(u"Update link: %1"_q).arg(source)),
			st::boxDividerLabel),
		st::boxRowPadding);
	label->setSelectable(true);
	if (!source.isEmpty()) {
		Settings::AddButtonWithIcon(
			body,
			rpl::single(Lower(u"Check for updates"_q)),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			Toast(manager, Lower(u"Checking for updates\u2026"_q));
			CheckScriptUpdates(id, [=](QString error) {
				ReportCheck(manager, id, error);
			});
		});
	}
	Settings::AddButtonWithIcon(
		body,
		rpl::single((source.isEmpty()
			? Lower(u"Set update link"_q)
			: Lower(u"Change update link"_q)) + QChar(0x2026)),
		st::settingsButtonNoIcon
	)->setClickedCallback([=] {
		EditUpdateLink(manager, id, source, folder);
	});
}

void AddStatus(
		std::shared_ptr<Manager> manager,
		not_null<Ui::VerticalLayout*> body,
		const ScriptState &state) {
	const auto id = state.id;
	if (state.approval) {
		Ui::AddSkip(body);
		body->add(
			object_ptr<Ui::FlatLabel>(
				body,
				Lower(u"It's waiting for your approval: it asks for "
					"permissions you haven't given yet."_q),
				st::boxDividerLabel),
			st::boxRowPadding);
		Settings::AddButtonWithIcon(
			body,
			rpl::single(Lower(u"Review permissions"_q)),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			ShowScriptApproval(manager->show, manager->session, id);
		});
	} else if (!state.error.isEmpty()) {
		Ui::AddSkip(body);
		const auto label = body->add(
			object_ptr<Ui::FlatLabel>(body, state.error, st::boxDividerLabel),
			st::boxRowPadding);
		label->setTextColorOverride(st::boxTextFgError->c);
		label->setSelectable(true);
	}
	if (!state.update.isEmpty()) {
		Ui::AddSkip(body);
		const auto label = body->add(
			object_ptr<Ui::FlatLabel>(
				body,
				Lower(u"Update available: %1"_q).arg(state.update),
				st::boxDividerLabel),
			st::boxRowPadding);
		label->setTextColorOverride(st::windowActiveTextFg->c);
		Settings::AddButtonWithIcon(
			body,
			rpl::single(
				Lower(u"Update to %1"_q).arg(state.update) + QChar(0x2026)),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			UpdateFromSource(manager, id);
		});
	}
	Ui::AddSkip(body);
	const auto toggle = Settings::AddButtonWithIcon(
		body,
		rpl::single(Lower(u"Turned on"_q)),
		st::settingsButtonNoIcon);
	toggle->toggleOn(rpl::single(state.enabled));
	toggle->toggledChanges(
	) | rpl::filter([=](bool enabled) {
		return enabled != state.enabled;
	}) | rpl::on_next([=](bool enabled) {
		EnableScript(manager, id, enabled);
	}, toggle->lifetime());
}

void AddActions(
		std::shared_ptr<Manager> manager,
		not_null<Ui::VerticalLayout*> body,
		const ScriptState &state,
		Fn<void()> close) {
	const auto session = manager->session;
	const auto id = state.id;
	const auto path = state.path;
	if (state.enabled) {
		Settings::AddButtonWithIcon(
			body,
			rpl::single(Lower(u"Reload"_q)),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			ReloadScript(session, id);
		});
	}
	if (Mobile::Enabled()) {
		Settings::AddButtonWithIcon(
			body,
			rpl::single(Lower(u"Edit the code"_q)),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			EditScript(manager, state);
		});
	} else {
		Settings::AddButtonWithIcon(
			body,
			rpl::single(Lower(u"Open the file"_q)),
			st::settingsButtonNoIcon
		)->setClickedCallback([=] {
			QDesktopServices::openUrl(QUrl::fromLocalFile(path));
		});
	}
	Settings::AddButtonWithIcon(
		body,
		rpl::single(::Platform::IsMobile()
			? Lower(u"Share the file"_q)
			: Lower(u"Show in folder"_q)),
		st::settingsButtonNoIcon
	)->setClickedCallback([=] {
		File::ShowInFolder(path);
	});
	const auto name = state.name;
	Settings::AddButtonWithIcon(
		body,
		rpl::single(Lower(u"Remove"_q) + QChar(0x2026)),
		st::settingsAttentionButton
	)->setClickedCallback([=] {
		manager->show->show(Ui::MakeConfirmBox({
			.text = (::Platform::IsMobile()
				? Lower(u"Remove %1? Its file is deleted, its storage stays "
					"until you clear it."_q)
				: Lower(u"Remove %1? Its file goes to the recycle bin, its "
					"storage stays until you clear it."_q)).arg(name),
			.confirmed = [=](Fn<void()> closeBox) {
				closeBox();
				const auto error = RemoveScript(session, id);
				if (!error.isEmpty()) {
					Toast(manager, error);
					return;
				}
				close();
				const auto area = FsAreaFolder(id);
				if (!QFileInfo(area).isDir()) {
					return;
				}
				manager->show->show(Ui::MakeConfirmBox({
					.text = (::Platform::IsMobile()
						? Lower(u"Also delete the files %1 kept in its file "
							"area?"_q).arg(name)
						: Lower(u"Also delete the files %1 kept in its "
							"file area? They are in %2."_q).arg(
								name,
								QDir::toNativeSeparators(area))),
					.confirmed = [=](Fn<void()> closeArea) {
						crl::async([=] {
							QDir(area).removeRecursively();
						});
						closeArea();
					},
					.confirmText = Lower(u"Delete"_q),
					.confirmStyle = &st::attentionBoxButton,
				}));
			},
			.confirmText = Lower(u"Remove"_q),
			.confirmStyle = &st::attentionBoxButton,
		}));
	});
}

void AddPermissions(
		std::shared_ptr<Manager> manager,
		not_null<Ui::VerticalLayout*> body,
		const ScriptState &state) {
	const auto session = manager->session;
	const auto id = state.id;
	Ui::AddSkip(body);
	Ui::AddDivider(body);
	Ui::AddSkip(body);
	Ui::AddSubsectionTitle(body, rpl::single(Lower(u"Permissions"_q)));
	const auto granted = state.enabled ? state.granted : QStringList();
	const auto asked = state.approval
		? state.requested
		: state.declared;
	if (granted.isEmpty() && asked.isEmpty()) {
		body->add(
			object_ptr<Ui::FlatLabel>(
				body,
				Lower(u"It asks for nothing."_q),
				st::boxDividerLabel),
			st::boxRowPadding);
		return;
	}
	for (const auto &grant : granted) {
		auto text = TextWithEntities{ u"\u2022 "_q + DescribeGrant(grant) };
		text.append(u"  "_q).append(
			Ui::Text::Link(Lower(u"revoke"_q), u"internal:revoke"_q));
		const auto label = body->add(
			object_ptr<Ui::FlatLabel>(body, rpl::single(text), st::boxLabel),
			st::boxRowPadding);
		label->setClickHandlerFilter([=](const auto &...) {
			manager->show->show(Ui::MakeConfirmBox({
				.text = Lower(u"Revoke \u00AB%1\u00BB? The script restarts "
					"and asks for it again if it needs it."_q).arg(grant),
				.confirmed = [=](Fn<void()> close) {
					RevokeScriptGrant(session, id, grant);
					close();
				},
				.confirmText = Lower(u"Revoke"_q),
				.confirmStyle = &st::attentionBoxButton,
			}));
			return false;
		});
	}
	auto missing = QStringList();
	for (const auto &grant : asked) {
		if (!granted.contains(grant)) {
			missing.push_back(u"\u2022 "_q + DescribeGrant(grant));
		}
	}
	if (!missing.isEmpty()) {
		Ui::AddSkip(body);
		body->add(
			object_ptr<Ui::FlatLabel>(
				body,
				Lower(u"Asks for, not given:"_q) + u"\n"_q
					+ missing.join('\n'),
				st::boxDividerLabel),
			st::boxRowPadding);
	}
}

void AddStorage(
		std::shared_ptr<Manager> manager,
		not_null<Ui::VerticalLayout*> body,
		const ScriptState &state) {
	const auto session = manager->session;
	const auto id = state.id;
	const auto usage = ScriptStorageInfo(session, id);
	Ui::AddSkip(body);
	Ui::AddDivider(body);
	Ui::AddSkip(body);
	Ui::AddSubsectionTitle(body, rpl::single(Lower(u"Storage"_q)));
	body->add(
		object_ptr<Ui::FlatLabel>(
			body,
			Lower(Plural(
				u"tg.storage: %1 key, %2"_q,
				u"tg.storage: %1 keys, %2"_q,
				usage.keys)).arg(usage.keys).arg(SizeText(usage.bytes))
				+ u"\n"_q
				+ Lower(u"Saved ghost messages: %1, %2"_q)
					.arg(usage.locals)
					.arg(SizeText(usage.localBytes)),
			st::boxDividerLabel),
		st::boxRowPadding);
	if (!usage.keys && !usage.locals) {
		return;
	}
	Settings::AddButtonWithIcon(
		body,
		rpl::single(Lower(u"Clear storage"_q) + QChar(0x2026)),
		st::settingsAttentionButton
	)->setClickedCallback([=] {
		manager->show->show(Ui::MakeConfirmBox({
			.text = Lower(u"Clear everything this script saved on this "
				"account, including its saved ghost messages?"_q),
			.confirmed = [=](Fn<void()> close) {
				ClearScriptStorage(session, id);
				close();
			},
			.confirmText = Lower(u"Clear"_q),
			.confirmStyle = &st::attentionBoxButton,
		}));
	});
}

void AddTiming(
		std::shared_ptr<Manager> manager,
		not_null<Ui::VerticalLayout*> body,
		const QString &id) {
	const auto session = manager->session;
	const auto wrap = body->add(
		object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			body,
			object_ptr<Ui::VerticalLayout>(body)));
	const auto inner = wrap->entity();
	Ui::AddSkip(inner);
	Ui::AddDivider(inner);
	Ui::AddSkip(inner);
	Ui::AddSubsectionTitle(inner, rpl::single(Lower(u"Time spent"_q)));
	const auto label = inner->add(
		object_ptr<Ui::FlatLabel>(inner, QString(), st::boxDividerLabel),
		st::boxRowPadding);
	const auto refresh = [=] {
		const auto text = TimingText(ScriptTimingInfo(session, id));
		if (!text.isEmpty()) {
			label->setText(text);
		}
		wrap->toggle(!text.isEmpty(), anim::type::instant);
	};
	refresh();
	wrap->lifetime().make_state<base::Timer>(refresh)->callEach(
		kTimingRefresh);
}

void ShowLog(std::shared_ptr<Manager> manager, const QString &id);

void AddLogPreview(
		std::shared_ptr<Manager> manager,
		not_null<Ui::VerticalLayout*> content,
		const QString &id) {
	const auto session = manager->session;
	Ui::AddSkip(content);
	Ui::AddDivider(content);
	Ui::AddSkip(content);
	Ui::AddSubsectionTitle(content, rpl::single(Lower(u"Log"_q)));
	const auto view = content->add(object_ptr<LogView>(
		content,
		manager->show,
		kPreviewLines));
	view->setLines(ScriptLog(session, id));
	ScriptLogChanges(
		session
	) | rpl::filter([=](const ScriptLogged &logged) {
		return logged.id == id;
	}) | rpl::on_next([=](const ScriptLogged &logged) {
		view->append(logged.line);
	}, view->lifetime());
	Ui::AddSkip(content);
	Settings::AddButtonWithIcon(
		content,
		rpl::single(Lower(u"Open the console"_q)),
		st::settingsButtonNoIcon
	)->setClickedCallback([=] {
		ShowLog(manager, id);
	});
	Ui::AddSkip(content);
}

void FillScript(
		std::shared_ptr<Manager> manager,
		not_null<Ui::GenericBox*> box,
		const QString &id) {
	const auto session = manager->session;
	const auto content = box->verticalLayout();
	const auto body = content->add(object_ptr<Ui::VerticalLayout>(content));
	const auto last = content->lifetime().make_state<
		std::optional<ScriptState>>();
	const auto title = content->lifetime().make_state<
		rpl::variable<QString>>();
	box->setTitle(title->value());
	const auto weak = base::make_weak(box);
	const auto close = [=] {
		if (const auto strong = weak.get()) {
			strong->closeBox();
		}
	};
	const auto rebuild = [=] {
		const auto state = FindScript(session, id);
		if (!state) {
			close();
			return;
		} else if (*last == state) {
			return;
		}
		*last = state;
		*title = state->name;
		body->clear();
		AddHeader(body, *state);
		AddStatus(manager, body, *state);
		AddActions(manager, body, *state, close);
		if (auto view = ScriptSettingsView(session, id)) {
			Ui::AddSkip(body);
			Ui::AddDivider(body);
			Ui::AddSkip(body);
			Ui::AddSubsectionTitle(body, rpl::single(Lower(u"Settings"_q)));
			const auto settings = body->add(
				object_ptr<Ui::VerticalLayout>(body));
			FillScriptPage(settings, manager->show, std::move(*view), [] {});
		}
		AddPermissions(manager, body, *state);
		AddUpdates(manager, body, *state);
		AddStorage(manager, body, *state);
		AddTiming(manager, body, id);
		body->resizeToWidth(content->width());
	};
	rebuild();
	AddLogPreview(manager, content, id);
	ScriptsChanged(session) | rpl::on_next([=] {
		crl::on_main(content, rebuild);
	}, content->lifetime());
}

void ShowScript(std::shared_ptr<Manager> manager, const QString &id) {
	if (!FindScript(manager->session, id)) {
		return;
	}
	manager->show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(st::boxWideWidth);
		box->setNoContentMargin(true);
		FillScript(manager, box, id);
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}), Ui::LayerOption::KeepOther);
}

void ShowLog(std::shared_ptr<Manager> manager, const QString &id) {
	const auto state = FindScript(manager->session, id);
	if (!state) {
		return;
	}
	const auto session = manager->session;
	manager->show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setWidth(st::boxWideWidth);
		box->setNoContentMargin(true);
		box->setTitle(rpl::single(Lower(u"%1: log"_q).arg(state->name)));
		const auto top = box->setPinnedToTopContent(
			object_ptr<Ui::VerticalLayout>(box));
		const auto search = top->add(object_ptr<Ui::MultiSelect>(
			top,
			st::defaultMultiSelect,
			rpl::single(Lower(u"Search the log"_q))));
		auto tabs = std::vector<Ui::SubTabs::Tab>();
		for (const auto &[filter, name] : {
				std::pair{ LevelFilter::All, u"All"_q },
				std::pair{ LevelFilter::Info, u"Info"_q },
				std::pair{ LevelFilter::Warnings, u"Warnings"_q },
				std::pair{ LevelFilter::Errors, u"Errors"_q } }) {
			tabs.push_back({
				.id = LevelFilterId(filter),
				.text = { Lower(name) },
			});
		}
		const auto subtabs = top->add(
			object_ptr<Ui::SubTabs>(
				top,
				st::defaultSubTabs,
				Ui::SubTabs::Options{
					.selected = LevelFilterId(LevelFilter::All),
					.centered = true,
				},
				std::move(tabs)),
			QMargins(
				0,
				st::boxRowPadding.left() / 2,
				0,
				st::boxRowPadding.left() / 2));
		const auto height = std::clamp(
			manager->panel->innerGeometry().height()
				- style::ConvertScale(320),
			style::ConvertScale(160),
			st::boxMaxListHeight);
		const auto area = box->addRow(
			object_ptr<Ui::FixedHeightWidget>(box, height),
			style::margins());
		const auto scroll = Ui::CreateChild<Ui::ScrollArea>(
			area,
			st::boxScroll);
		const auto view = scroll->setOwnedWidget(object_ptr<LogView>(
			scroll,
			manager->show,
			0));
		area->sizeValue(
		) | rpl::on_next([=](QSize size) {
			scroll->setGeometry(QRect(QPoint(), size));
			view->resizeToWidth(size.width());
		}, area->lifetime());
		struct State {
			LevelFilter filter = LevelFilter::All;
			QString query;
		};
		const auto shared = std::make_shared<State>();
		const auto toBottom = [=] {
			scroll->scrollToY(scroll->scrollTopMax());
		};
		const auto apply = [=] {
			view->setFilter(shared->filter, shared->query);
			toBottom();
		};
		search->setQueryChangedCallback([=](const QString &query) {
			shared->query = query;
			apply();
		});
		subtabs->activated(
		) | rpl::on_next([=](const QString &tab) {
			subtabs->setActiveTab(tab);
			shared->filter = LevelFilterFromId(tab);
			apply();
		}, subtabs->lifetime());
		view->setLines(ScriptLog(session, id));
		ScriptLogChanges(
			session
		) | rpl::filter([=](const ScriptLogged &logged) {
			return logged.id == id;
		}) | rpl::on_next([=](const ScriptLogged &logged) {
			const auto bottom = (scroll->scrollTop()
				>= scroll->scrollTopMax() - st::lineWidth * 4);
			view->append(logged.line);
			if (bottom) {
				toBottom();
			}
		}, view->lifetime());
		box->setFocusCallback([=] {
			search->setInnerFocus();
		});
		crl::on_main(view, toBottom);
		box->addButton(rpl::single(Lower(u"Copy"_q)), [=] {
			QGuiApplication::clipboard()->setText(view->shownText());
			Toast(manager, Lower(u"Copied."_q));
		});
		box->addButton(rpl::single(Lower(u"Clear"_q)), [=] {
			ClearScriptLog(session, id);
			view->setLines({});
		});
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}), Ui::LayerOption::KeepOther);
}

} // namespace

void ShowScriptsManager(not_null<Window::SessionController*> controller) {
	const auto session = &controller->session();
	CheckScriptUpdates();
	RescanScripts(session);
	auto &panels = Panels();
	if (const auto i = panels.find(session); i != end(panels)) {
		const auto panel = i->second.panel.get();
		const auto state = panel->windowState();
		if (state & Qt::WindowMinimized) {
			panel->setWindowState(state & ~Qt::WindowMinimized);
		}
		panel->showAndActivate();
		return;
	}
	auto owned = std::make_unique<Ui::SeparatePanel>();
	const auto panel = owned.get();
	FenceFromScripts(panel);
	panel->setWindowFlag(Qt::WindowStaysOnTopHint, false);
	panel->setInnerSize(
		QSize(style::ConvertScale(360), style::ConvertScale(420)),
		true);
	if constexpr (!::Platform::IsMobile()) {
		const auto wanted = LastSize().isEmpty()
			? (panel->size() + QSize(
				style::ConvertScale(80),
				style::ConvertScale(220)))
			: LastSize();
		const auto grow = wanted - panel->size();
		panel->setGeometry(panel->geometry().marginsAdded(QMargins(
			grow.width() / 2,
			grow.height() / 2,
			grow.width() - grow.width() / 2,
			grow.height() - grow.height() / 2)));
	}
	const auto manager = std::make_shared<Manager>(Manager{
		.session = session,
		.panel = panel,
		.show = Main::MakeSessionShow(panel->uiShow(), session),
	});
	panels.emplace(session, Opened{
		.panel = std::move(owned),
		.manager = manager,
	});
	session->lifetime().add([=] {
		Panels().remove(session);
	});
	panel->closeRequests(
	) | rpl::on_next([=] {
		Leave(manager, [=] { panel->hideGetDuration(); });
	}, panel->lifetime());
	panel->backRequests(
	) | rpl::on_next([=] {
		Leave(manager, [=] { ShowList(manager); });
	}, panel->lifetime());
	panel->closeEvents(
	) | rpl::on_next([=] {
		LastSize() = panel->size();
		crl::on_main([=] {
			Panels().remove(session);
		});
	}, panel->lifetime());
	panel->setMenuAllowed([=](const Ui::Menu::MenuCallback &add) {
		FillMenu(manager, add);
	});
	ShowList(manager);
	panel->showAndActivate();
}

void ShowScriptInstallFromLink(
		not_null<Window::SessionController*> controller,
		const QString &url) {
	ShowScriptsManager(controller);
	auto &panels = Panels();
	const auto i = panels.find(&controller->session());
	if (i != end(panels)) {
		InstallFromLink(i->second.manager, url);
	}
}

} // namespace Tele::Scripting

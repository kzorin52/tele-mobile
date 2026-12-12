#include "tele/tele_calcmula_preview.h"

#include "base/event_filter.h"
#include "base/invoke_queued.h"
#include "base/timer.h"
#include "base/unique_qptr.h"
#include "data/data_msg_id.h"
#include "menu/menu_send_details.h"
#include "tele/tele_calcmula.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "ui/text/text.h"
#include "ui/text/text_entity.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/shadow.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_overview.h"

#include <QtGui/QKeyEvent>
#include <QtGui/QPainterPath>
#include <QtWidgets/QTextEdit>

namespace Tele {
namespace {

constexpr auto kDelay = crl::time(350);

[[nodiscard]] QString Separator() {
	return QString::fromUtf8(" \xC2\xB7 ");
}

class Sender final : public QObject {
public:
	Sender(
		not_null<Ui::InputField*> field,
		Fn<bool()> blocked,
		Fn<void()> send)
	: QObject(field)
	, _field(field)
	, _blocked(std::move(blocked))
	, _send(std::move(send)) {
	}

	[[nodiscard]] bool active() const {
		return Calcmula()
			&& !_blocked()
			&& !CalcmulaQuery(_field->getLastText()).isEmpty();
	}
	void send() const {
		CalcmulaSendRaw(_field->getTextWithAppliedMarkdown().text, _send);
	}

private:
	const not_null<Ui::InputField*> _field;
	const Fn<bool()> _blocked;
	const Fn<void()> _send;

};

[[nodiscard]] Sender *FindSender(not_null<Ui::InputField*> field) {
	for (const auto child : field->children()) {
		if (const auto sender = dynamic_cast<Sender*>(child)) {
			return sender;
		}
	}
	return nullptr;
}

[[nodiscard]] bool IsRawShortcut(not_null<QKeyEvent*> event) {
	const auto key = event->key();
	const auto modifiers = event->modifiers()
		& ~(Qt::KeypadModifier | Qt::GroupSwitchModifier);
	return (key == Qt::Key_Enter || key == Qt::Key_Return)
		&& (modifiers == Qt::AltModifier);
}

void SetupSender(
		not_null<Ui::InputField*> field,
		Fn<bool()> blocked,
		Fn<void()> send) {
	const auto sender = new Sender(
		field,
		std::move(blocked),
		std::move(send));
	base::install_event_filter(
		sender,
		field->rawTextEdit(),
		[=](not_null<QEvent*> e) {
			if (e->type() != QEvent::KeyPress
				|| !IsRawShortcut(static_cast<QKeyEvent*>(e.get()))
				|| !sender->active()) {
				return base::EventFilterResult::Continue;
			}
			sender->send();
			return base::EventFilterResult::Cancel;
		});
}

class Preview final : public Ui::RpWidget {
public:
	explicit Preview(CalcmulaPreviewDescriptor &&descriptor);

protected:
	void setVisibleHook(bool visible) override;
	void paintEvent(QPaintEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void leaveEventHook(QEvent *e) override;

private:
	enum class Title {
		Value,
		Pending,
		Error,
	};
	struct Layout {
		int left = 0;
		int available = 0;
		int titleWidth = 0;
		int hintLeft = 0;
		int hintWidth = 0;
	};

	void setupField();
	[[nodiscard]] bool handleKey(int key);
	void refresh();
	void request();
	void applyResult(const CalcmulaResult &result);
	void apply(const QString &text, Title title);
	void select(int row);
	void sendRow(int row);
	void cancel();
	void updatePosition();
	void paintRow(
		QPainter &p,
		int row,
		const Ui::Text::String &title,
		const style::color &titleFg,
		const Ui::Text::String &description,
		const Layout &layout);
	[[nodiscard]] bool allowed() const;
	[[nodiscard]] bool suggestionActive() const;
	[[nodiscard]] int rows() const;
	[[nodiscard]] int rowHeight() const;
	[[nodiscard]] int rowAt(QPoint point) const;
	[[nodiscard]] QRect rowRect(int row) const;
	[[nodiscard]] QRect inner() const;
	[[nodiscard]] Layout layout() const;

	const not_null<Ui::InputField*> _field;
	const not_null<Main::Session*> _session;
	const Fn<bool()> _blocked;
	const Fn<FullReplyTo()> _replyTo;
	const Fn<void()> _send;
	const Ui::BoxShadow _shadow;
	base::Timer _timer;
	Ui::Text::String _title;
	Ui::Text::String _description;
	Ui::Text::String _hint;
	Ui::Text::String _suggestionTitle;
	Ui::Text::String _suggestionDescription;
	Title _titleState = Title::Value;
	QPoint _bottomLeft;
	QString _query;
	CalcmulaBuilt _built;
	QString _suggestion;
	QString _suggestionQuery;
	std::optional<QString> _dismissed;
	uint64 _requestId = 0;
	int _selected = -1;
	int _pressed = -1;
	bool _wanted = false;

};

Preview::Preview(CalcmulaPreviewDescriptor &&descriptor)
: RpWidget(descriptor.parent.get())
, _field(descriptor.field)
, _session(descriptor.session)
, _blocked(std::move(descriptor.blocked))
, _replyTo(std::move(descriptor.replyTo))
, _send(std::move(descriptor.send))
, _shadow(st::emojiPanAnimation.shadow)
, _timer([=] { request(); }) {
	hide();
	setMouseTracking(true);
	std::move(
		descriptor.bottomLeft
	) | rpl::on_next([=](QPoint point) {
		_bottomLeft = point;
		updatePosition();
	}, lifetime());
	setupField();
}

void Preview::setupField() {
	_field->changes(
	) | rpl::on_next([=] {
		refresh();
	}, lifetime());

	const auto raw = _field->rawTextEdit().get();
	QObject::connect(raw, &QTextEdit::cursorPositionChanged, this, [=] {
		InvokeQueued(this, [=] { refresh(); });
	}, Qt::QueuedConnection);

	base::install_event_filter(this, raw, [=](not_null<QEvent*> e) {
		const auto type = e->type();
		if (type == QEvent::Hide) {
			cancel();
		} else if (type == QEvent::Show || type == QEvent::FocusIn) {
			InvokeQueued(this, [=] { refresh(); });
		} else if (type == QEvent::KeyPress && !isHidden()) {
			const auto key = static_cast<QKeyEvent*>(e.get());
			const auto modifiers = key->modifiers()
				& ~(Qt::KeypadModifier | Qt::GroupSwitchModifier);
			if (key->key() == Qt::Key_Escape && !modifiers) {
				_dismissed = _field->getLastText();
				cancel();
				return base::EventFilterResult::Cancel;
			} else if (!modifiers && handleKey(key->key())) {
				return base::EventFilterResult::Cancel;
			}
		}
		return base::EventFilterResult::Continue;
	});
}

bool Preview::handleKey(int key) {
	if (rows() < 2 || !allowed()) {
		return false;
	} else if (key == Qt::Key_Up) {
		if (_selected < 0) {
			auto cursor = _field->textCursor();
			if (cursor.movePosition(QTextCursor::Up)) {
				return false;
			}
			select(rows() - 1);
		} else {
			select(std::max(_selected - 1, 0));
		}
		return true;
	} else if (key == Qt::Key_Down) {
		if (_selected < 0) {
			return false;
		}
		select((_selected + 1 < rows()) ? (_selected + 1) : -1);
		return true;
	} else if ((key == Qt::Key_Enter || key == Qt::Key_Return)
		&& (_selected >= 0)) {
		sendRow(_selected);
		return true;
	}
	return false;
}

bool Preview::allowed() const {
	return Calcmula()
		&& CalcmulaPreview()
		&& _field->isVisibleTo(parentWidget())
		&& !_blocked();
}

bool Preview::suggestionActive() const {
	return !_suggestion.isEmpty()
		&& (_suggestionQuery == _query)
		&& (_titleState == Title::Value);
}

void Preview::refresh() {
	const auto text = _field->getLastText();
	if (_dismissed && *_dismissed != text) {
		_dismissed = std::nullopt;
	}
	const auto typed = allowed() ? CalcmulaQuery(text) : QString();
	if (typed.isEmpty() || _dismissed) {
		cancel();
		return;
	}
	const auto built = CalcmulaBuild(_session, _replyTo(), typed);
	if (built.query == _query && built.invalid == _built.invalid) {
		return;
	}
	const auto query = built.query;
	_query = query;
	_built = built;
	++_requestId;
	select(-1);
	_description.setText(
		st::defaultTextStyle,
		TextUtilities::SingleLine(query));
	const auto cached = built.invalid
		? CalcmulaResult()
		: CalcmulaCached(query);
	if (!cached.value.isEmpty()) {
		_timer.cancel();
		applyResult(cached);
		return;
	}
	_timer.callOnce(kDelay);
	if (!isHidden()) {
		_titleState = Title::Pending;
		update();
	}
}

void Preview::request() {
	if (_query.isEmpty() || !allowed()) {
		cancel();
		return;
	}
	const auto id = ++_requestId;
	CalcmulaComputeBuilt(_session, _built, crl::guard(this, [=](
			QString,
			CalcmulaResult result) {
		if (id == _requestId) {
			applyResult(result);
		}
	}));
}

void Preview::applyResult(const CalcmulaResult &result) {
	select(-1);
	if (!result.error.isEmpty()) {
		_suggestion = QString();
		_hint.clear();
		apply(Lower(result.error), Title::Error);
		return;
	}
	_suggestion = result.suggestion;
	_suggestionQuery = _query;
	if (!_suggestion.isEmpty()) {
		const auto expression = TextUtilities::SingleLine(_suggestion);
		const auto value = TextUtilities::SingleLine(
			result.suggestionValue);
		_suggestionTitle.setText(
			st::semiboldTextStyle,
			value.isEmpty() ? expression : value);
		_suggestionDescription.setText(st::defaultTextStyle, expression);
		_hint.clear();
	} else {
		_hint.setText(
			st::defaultTextStyle,
			LowerOnly(TextUtilities::SingleLine(result.warning)));
	}
	apply(result.value, Title::Value);
}

void Preview::apply(const QString &text, Title title) {
	if (!allowed()) {
		cancel();
		return;
	}
	_title.setText(st::semiboldTextStyle, TextUtilities::SingleLine(text));
	_titleState = title;
	updatePosition();
	if (isHidden()) {
		_wanted = true;
		show();
		raise();
	}
	update();
}

void Preview::select(int row) {
	const auto active = (row == 0) || (row > 0 && suggestionActive());
	setCursor(active ? style::cur_pointer : style::cur_default);
	if (_selected != row) {
		_selected = row;
		update();
	}
}

void Preview::sendRow(int row) {
	if (!allowed()) {
		return;
	} else if (row == 0) {
		_send();
	} else if (row == 1 && suggestionActive()) {
		CalcmulaSendSuggestion(
			_field->getTextWithAppliedMarkdown().text,
			_suggestion,
			_send);
	}
}

void Preview::cancel() {
	_timer.cancel();
	++_requestId;
	_query = QString();
	_built = CalcmulaBuilt();
	_pressed = -1;
	select(-1);
	_wanted = false;
	hide();
}

void Preview::setVisibleHook(bool visible) {
	RpWidget::setVisibleHook(visible && _wanted);
}

int Preview::rows() const {
	return _suggestion.isEmpty() ? 1 : 2;
}

int Preview::rowHeight() const {
	return st::stickerPanPadding * 2 + st::inlineFileSize;
}

void Preview::updatePosition() {
	const auto &margins = st::emojiPanMargins;
	const auto height = margins.top()
		+ rows() * rowHeight()
		+ margins.bottom();
	const auto width = std::min(
		margins.left() + st::emojiPanWidth + margins.right(),
		parentWidget()->width() - _bottomLeft.x());
	setGeometry(
		_bottomLeft.x(),
		_bottomLeft.y() - height,
		std::max(width, 0),
		height);
}

QRect Preview::inner() const {
	return rect().marginsRemoved(st::emojiPanMargins);
}

QRect Preview::rowRect(int row) const {
	const auto inner = this->inner();
	return QRect(
		inner.x(),
		inner.y() + row * rowHeight(),
		inner.width(),
		rowHeight());
}

int Preview::rowAt(QPoint point) const {
	for (auto row = 0; row != rows(); ++row) {
		if (rowRect(row).contains(point)) {
			return row;
		}
	}
	return -1;
}

Preview::Layout Preview::layout() const {
	const auto inner = this->inner();
	const auto skip = st::stickerPanPadding;
	auto result = Layout();
	result.left = inner.x()
		+ skip
		+ st::inlineFileSize
		+ st::inlineThumbSkip;
	result.available = inner.x() + inner.width() - skip - result.left;
	result.titleWidth = std::clamp(_title.maxWidth(), 0, result.available);
	if (_titleState != Title::Value || _hint.isEmpty()) {
		return result;
	}
	const auto separator = st::defaultTextStyle.font->width(Separator());
	const auto width = std::min(
		_hint.maxWidth(),
		result.available - result.titleWidth - separator);
	if (width >= std::min(_hint.maxWidth(), st::inlineFileSize)) {
		result.hintLeft = result.left + result.titleWidth + separator;
		result.hintWidth = width;
	}
	return result;
}

void Preview::paintRow(
		QPainter &p,
		int row,
		const Ui::Text::String &title,
		const style::color &titleFg,
		const Ui::Text::String &description,
		const Layout &layout) {
	const auto rect = rowRect(row);
	const auto skip = st::stickerPanPadding;
	const auto size = st::inlineFileSize;
	const auto thumb = QRect(rect.x() + skip, rect.y() + skip, size, size);
	p.fillRect(thumb, st::msgFile1Bg);
	p.setFont(st::linksLetterFont);
	p.setPen(st::linksLetterFg);
	p.drawText(thumb, u"="_q, style::al_center);

	const auto titleTop = thumb.y() + st::inlineRowFileNameTop;
	const auto titleWidth = row ? layout.available : layout.titleWidth;
	p.setPen(titleFg);
	title.drawLeftElided(p, layout.left, titleTop, titleWidth, width());
	if (!row && layout.hintWidth) {
		const auto &font = st::defaultTextStyle.font;
		p.setFont(font);
		p.setPen(st::inlineDescriptionFg);
		p.drawText(
			layout.left + layout.titleWidth,
			titleTop + font->ascent,
			Separator());
		_hint.drawLeftElided(
			p,
			layout.hintLeft,
			titleTop,
			layout.hintWidth,
			width());
	}
	p.setPen(st::inlineDescriptionFg);
	description.drawLeftElided(
		p,
		layout.left,
		thumb.y() + st::inlineRowFileDescriptionTop,
		layout.available,
		width());
}

void Preview::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	const auto inner = this->inner();
	_shadow.paint(p, inner, st::roundRadiusSmall);
	auto path = QPainterPath();
	path.addRoundedRect(inner, st::roundRadiusSmall, st::roundRadiusSmall);
	{
		auto hq = PainterHighQualityEnabler(p);
		p.setPen(Qt::NoPen);
		p.setBrush(st::emojiPanBg);
		p.drawPath(path);
	}
	if (_selected >= 0 && _selected < rows()) {
		p.setClipPath(path);
		p.fillRect(rowRect(_selected), st::emojiPanHover);
		p.setClipping(false);
	}
	const auto layout = this->layout();
	paintRow(
		p,
		0,
		_title,
		((_titleState == Title::Error)
			? st::attentionButtonFg
			: (_titleState == Title::Pending)
			? st::inlineDescriptionFg
			: st::inlineTitleFg),
		_description,
		layout);
	if (rows() > 1) {
		p.fillRect(
			layout.left,
			rowRect(1).y(),
			layout.available,
			st::inlineRowBorder,
			st::inlineRowBorderFg);
		paintRow(
			p,
			1,
			_suggestionTitle,
			(suggestionActive()
				? st::inlineTitleFg
				: st::inlineDescriptionFg),
			_suggestionDescription,
			layout);
	}
}

void Preview::mouseMoveEvent(QMouseEvent *e) {
	select(rowAt(e->pos()));
}

void Preview::mousePressEvent(QMouseEvent *e) {
	_pressed = (e->button() == Qt::LeftButton) ? rowAt(e->pos()) : -1;
}

void Preview::mouseReleaseEvent(QMouseEvent *e) {
	const auto pressed = std::exchange(_pressed, -1);
	if (pressed >= 0
		&& (e->button() == Qt::LeftButton)
		&& (rowAt(e->pos()) == pressed)) {
		sendRow(pressed);
	}
}

void Preview::leaveEventHook(QEvent *e) {
	select(-1);
}

} // namespace

void SetupCalcmulaPreview(CalcmulaPreviewDescriptor &&descriptor) {
	const auto field = descriptor.field;
	SetupSender(field, descriptor.blocked, descriptor.send);
	field->lifetime().make_state<base::unique_qptr<Preview>>(
		base::make_unique_q<Preview>(std::move(descriptor)));
}

void CalcmulaMenu(
		not_null<Ui::InputField*> field,
		SendMenu::Details &details) {
	const auto sender = FindSender(field);
	if (!sender || !sender->active()) {
		return;
	}
	const auto weak = QPointer<Sender>(sender);
	const auto previous = details.teleMenu;
	details.teleMenu = [=](not_null<Ui::PopupMenu*> menu) {
		if (weak) {
			menu->addAction(
				Lower(u"Send without calculating"_q),
				crl::guard(weak.data(), [=] {
					if (weak->active()) {
						weak->send();
					}
				}),
				&st::menuIconSend);
		}
		if (previous) {
			previous(menu);
		}
	};
}

} // namespace Tele

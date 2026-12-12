#include "tele/tele_drafts_compose.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "base/event_filter.h"
#include "base/invoke_queued.h"
#include "boxes/send_files_box.h"
#include "chat_helpers/compose/compose_show.h"
#include "core/application.h"
#include "data/data_changes.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "history/history.h"
#include "iv/iv_rich_page.h"
#include "window/window_controller.h"
#include "history/view/history_view_schedule_box.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "storage/storage_account.h"
#include "menu/menu_send_details.h"
#include "storage/storage_media_prepare.h"
#include "tele/tele_docked_media.h"
#include "tele/tele_drafts.h"
#include "tele/tele_drafts_box.h"
#include "tele/tele_drafts_section.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "tele/tele_translations.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/effects/ripple_animation.h"
#include "ui/painter.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_dialogs.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

#include <QtCore/QFileInfo>
#include <QtGui/QKeyEvent>
#include <QtWidgets/QTextEdit>

namespace Tele {
namespace {

constexpr auto kMinDiscardLength = 30;
constexpr auto kSnapshotDelay = crl::time(300);
constexpr auto kPendingDelay = crl::time(1500);
constexpr auto kSentWindow = crl::time(2000);

[[nodiscard]] std::vector<ComposeDrafts*> &Instances() {
	static auto result = std::vector<ComposeDrafts*>();
	return result;
}

[[nodiscard]] QString NormalizedDiscardText(const QString &text) {
	return text.simplified();
}

[[nodiscard]] bool DiscardMeaningful(const QString &text) {
	return text.trimmed().size() > kMinDiscardLength;
}

[[nodiscard]] bool DiscardLost(const QString &was, const QString &now) {
	if (!DiscardMeaningful(was)) {
		return false;
	}
	const auto limit = int(std::min(was.size(), now.size()));
	auto prefix = 0;
	while (prefix < limit && was[prefix] == now[prefix]) {
		++prefix;
	}
	auto suffix = 0;
	while (suffix < limit - prefix
		&& was[was.size() - 1 - suffix] == now[now.size() - 1 - suffix]) {
		++suffix;
	}
	return ((prefix + suffix) * 2 < was.size())
		&& !now.contains(was.trimmed());
}

[[nodiscard]] bool LocalDraftContains(
		not_null<Main::Session*> session,
		DraftsThread thread,
		const QString &normalized) {
	const auto resolved = ResolveDraftsThread(session, thread);
	const auto draft = resolved
		? resolved->owningHistory()->localDraft(
			thread.topicRootId,
			thread.monoforumPeerId)
		: nullptr;
	return draft
		&& NormalizedDiscardText(draft->textWithTags.text).contains(
			normalized);
}

[[nodiscard]] bool IsSaveShortcut(not_null<QKeyEvent*> event) {
	const auto modifiers = event->modifiers()
		& ~(Qt::KeypadModifier | Qt::GroupSwitchModifier);
#ifdef Q_OS_WIN
	const auto key = (event->nativeVirtualKey() == 'S')
		|| (event->key() == Qt::Key_S);
#else
	const auto key = (event->key() == Qt::Key_S);
#endif
	return key && (modifiers == Qt::ControlModifier);
}

[[nodiscard]] bool IsCancelShortcut(not_null<QKeyEvent*> event) {
	const auto modifiers = event->modifiers()
		& ~(Qt::KeypadModifier | Qt::GroupSwitchModifier);
	return (event->key() == Qt::Key_Escape) && !modifiers;
}

[[nodiscard]] QString BarSubtitle(const SavedDraft *draft) {
	if (!draft) {
		return QString();
	} else if (!draft->name.isEmpty()) {
		return draft->name;
	}
	const auto text = draft->text.text.trimmed();
	const auto newline = text.indexOf('\n');
	const auto line = (newline >= 0) ? text.left(newline) : text;
	if (!line.trimmed().isEmpty()) {
		return line.simplified();
	}
	const auto count = int(draft->files.size());
	return Lower(Plural(u"%1 file"_q, u"%1 files"_q, count)).arg(count);
}

[[nodiscard]] std::shared_ptr<Data::Draft> CopyLocalDraft(
		not_null<Main::Session*> session,
		DraftsThread thread) {
	const auto resolved = ResolveDraftsThread(session, thread);
	const auto draft = resolved
		? resolved->owningHistory()->localDraft(
			thread.topicRootId,
			thread.monoforumPeerId)
		: nullptr;
	if (Data::DraftIsNull(draft)) {
		return nullptr;
	}
	auto result = std::make_shared<Data::Draft>(*draft);
	result->saveRequestId = 0;
	return result;
}

[[nodiscard]] std::shared_ptr<Data::Draft> CopyRichCloudDraft(
		not_null<Main::Session*> session,
		DraftsThread thread) {
	const auto resolved = ResolveDraftsThread(session, thread);
	const auto draft = resolved
		? resolved->owningHistory()->cloudDraft(
			thread.topicRootId,
			thread.monoforumPeerId)
		: nullptr;
	if (!draft || !draft->hasRichMessage()) {
		return nullptr;
	}
	auto result = std::make_shared<Data::Draft>(*draft);
	result->saveRequestId = 0;
	return result;
}

void RestoreFieldDraft(
		not_null<Main::Session*> session,
		DraftsThread thread,
		std::shared_ptr<Data::Draft> before,
		std::shared_ptr<Data::Draft> beforeRich) {
	const auto resolved = ResolveDraftsThread(session, thread);
	if (!resolved) {
		return;
	}
	const auto history = resolved->owningHistory();
	if (before) {
		auto draft = std::make_unique<Data::Draft>(*before);
		draft->reply.topicRootId = thread.topicRootId;
		draft->reply.monoforumPeerId = thread.monoforumPeerId;
		history->setLocalDraft(std::move(draft));
	} else {
		history->clearLocalDraft(thread.topicRootId, thread.monoforumPeerId);
	}
	const auto cloud = history->cloudDraft(
		thread.topicRootId,
		thread.monoforumPeerId);
	if (beforeRich) {
		auto copy = Data::Draft(*beforeRich);
		copy.saveRequestId = 0;
		if (const auto restored = history->createCloudDraft(
				thread.topicRootId,
				thread.monoforumPeerId,
				&copy)) {
			session->api().saveDraftToCloud(resolved, *restored);
		}
	} else if (cloud && cloud->hasRichMessage()) {
		history->clearCloudDraft(thread.topicRootId, thread.monoforumPeerId);
	}
	const auto shown = ranges::any_of(Instances(), [&](ComposeDrafts *i) {
		return i->shows(session, thread);
	});
	if (shown) {
		session->changes().entryUpdated(
			resolved,
			Data::EntryUpdate::Flag::LocalDraftSet);
	} else {
		session->local().writeDrafts(history);
	}
	session->api().saveDraftToCloudDelayed(resolved);
}

[[nodiscard]] std::shared_ptr<ChatHelpers::Show> ShowForHistory(
		not_null<History*> history) {
	const auto peer = history->peer;
	if (const auto window = Core::App().windowFor(peer)) {
		if (const auto controller = window->sessionController()) {
			if (&controller->session() == &peer->session()) {
				return controller->uiShow();
			}
		}
	}
	return nullptr;
}

void AddSendThroughActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<QWidget*> guard,
		std::shared_ptr<ChatHelpers::Show> show,
		SendMenu::Details details,
		Fn<void(Api::SendOptions)> send) {
	using Type = SendMenu::Type;
	menu->addAction(
		Lower(u"Send and remove draft"_q),
		crl::guard(guard, [=] { send({}); }),
		&st::menuIconSend);
	if (details.type != Type::Disabled && details.type != Type::Reminder) {
		menu->addAction(
			Lower(u"Send without sound and remove draft"_q),
			crl::guard(guard, [=] { send({ .silent = true }); }),
			&st::menuIconMute);
	}
	if (details.type == Type::Scheduled
		|| details.type == Type::ScheduledToUser
		|| details.type == Type::Reminder) {
		menu->addAction(
			Lower(u"Schedule and remove draft"_q),
			crl::guard(guard, [=] {
				show->showBox(HistoryView::PrepareScheduleBox(
					guard.get(),
					show,
					details,
					send));
			}),
			&st::menuIconSchedule);
	}
}

} // namespace

class DraftsBar final : public Ui::RpWidget {
public:
	explicit DraftsBar(QWidget *parent);

	void setSubtitle(const QString &text);
	[[nodiscard]] rpl::producer<> cancelRequests() const;

protected:
	void paintEvent(QPaintEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;

private:
	object_ptr<Ui::IconButton> _cancel;
	QString _subtitle;

};

DraftsBar::DraftsBar(QWidget *parent)
: RpWidget(parent)
, _cancel(this, st::historyReplyCancel) {
	_cancel->setAccessibleName(tr::lng_cancel(tr::now));
	resize(width(), st::historyReplyHeight);
}

void DraftsBar::setSubtitle(const QString &text) {
	if (_subtitle != text) {
		_subtitle = text;
		update();
	}
}

rpl::producer<> DraftsBar::cancelRequests() const {
	return _cancel->clicks() | rpl::to_empty;
}

void DraftsBar::resizeEvent(QResizeEvent *e) {
	_cancel->moveToRight(0, 0);
}

void DraftsBar::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	p.fillRect(e->rect(), st::historyReplyBg);
	st::historyEditIcon.paint(p, st::historyReplyIconPosition, width());
	const auto left = st::historyReplySkip;
	const auto available = std::max(
		width() - left - _cancel->width() - st::msgReplyPadding.right(),
		0);
	const auto top = st::msgReplyPadding.top();
	p.setPen(st::historyReplyNameFg);
	p.setFont(st::msgServiceNameFont);
	Ui::DrawTextLeft(
		p,
		left,
		top,
		width(),
		st::msgServiceNameFont->elided(
			Lower(u"Editing draft"_q),
			available));
	p.setPen(st::historyComposeAreaFg);
	p.setFont(st::msgFont);
	Ui::DrawTextLeft(
		p,
		left,
		top + st::msgServiceNameFont->height,
		width(),
		st::msgFont->elided(_subtitle, available));
}

class DraftsButton final : public Ui::RippleButton {
public:
	DraftsButton(QWidget *parent, const style::IconButton &st);

	void setCount(int count);

protected:
	void paintEvent(QPaintEvent *e) override;
	void onStateChanged(State was, StateChangeSource source) override;
	QImage prepareRippleMask() const override;
	QPoint prepareRippleStartPosition() const override;

private:
	const style::IconButton &_st;
	int _count = 0;

};

DraftsButton::DraftsButton(QWidget *parent, const style::IconButton &st)
: RippleButton(parent, st.ripple)
, _st(st) {
	resize(_st.width, _st.height);
	setCursor(style::cur_pointer);
	setAccessibleName(Lower(u"Saved drafts"_q));
}

void DraftsButton::setCount(int count) {
	if (_count != count) {
		_count = count;
		update();
	}
}

void DraftsButton::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	paintRipple(p, _st.rippleAreaPosition);

	const auto &icon = st::menuIconEdit;
	const auto color = isOver()
		? st::historyComposeIconFgOver->c
		: st::historyComposeIconFg->c;
	const auto iconLeft = (width() - icon.width()) / 2;
	const auto iconTop = (height() - icon.height()) / 2;
	icon.paint(p, iconLeft, iconTop, width(), color);

	if (_count <= 0) {
		return;
	}
	const auto &font = st::dialogsUnreadFont;
	const auto text = (_count > 99) ? u"99+"_q : QString::number(_count);
	const auto textWidth = font->width(text);
	const auto badgeHeight = font->height;
	const auto badgeWidth = std::max(badgeHeight, textWidth + badgeHeight / 2);
	const auto badgeLeft = std::min(
		iconLeft + icon.width() - badgeWidth / 2,
		width() - badgeWidth);
	const auto badgeTop = std::max(iconTop - badgeHeight / 3, 0);
	auto hq = PainterHighQualityEnabler(p);
	p.setPen(Qt::NoPen);
	p.setBrush(st::activeButtonBg);
	p.drawRoundedRect(
		QRect(badgeLeft, badgeTop, badgeWidth, badgeHeight),
		badgeHeight / 2.,
		badgeHeight / 2.);
	p.setFont(font);
	p.setPen(st::activeButtonFg);
	p.drawText(
		QRect(badgeLeft, badgeTop, badgeWidth, badgeHeight),
		text,
		style::al_center);
}

void DraftsButton::onStateChanged(State was, StateChangeSource source) {
	RippleButton::onStateChanged(was, source);
	update();
}

QImage DraftsButton::prepareRippleMask() const {
	return Ui::RippleAnimation::EllipseMask(
		QSize(_st.rippleAreaSize, _st.rippleAreaSize));
}

QPoint DraftsButton::prepareRippleStartPosition() const {
	const auto result = mapFromGlobal(QCursor::pos())
		- _st.rippleAreaPosition;
	const auto rect = QRect(0, 0, _st.rippleAreaSize, _st.rippleAreaSize);
	return rect.contains(result)
		? result
		: DisabledRippleStartPosition();
}

ComposeDrafts::ComposeDrafts(ComposeDraftsDescriptor &&descriptor)
: _session(&descriptor.show->session())
, _field(descriptor.field)
, _show(std::move(descriptor.show))
, _thread(std::move(descriptor.thread))
, _editing(std::move(descriptor.editing))
, _reply(std::move(descriptor.reply))
, _webpage(std::move(descriptor.webpage))
, _relayout(std::move(descriptor.relayout))
, _send(std::move(descriptor.send))
, _sendDetails(std::move(descriptor.sendDetails))
, _barChanged(std::move(descriptor.barChanged))
, _rich(std::move(descriptor.rich))
, _clearRich(std::move(descriptor.clearRich))
, _button(base::make_unique_q<DraftsButton>(
	descriptor.parent,
	*descriptor.st))
, _bar(base::make_unique_q<DraftsBar>(descriptor.parent)) {
	_button->hide();
	_bar->hide();
	_bar->cancelRequests(
	) | rpl::on_next([=] {
		finishEditing();
	}, _bar->lifetime());
	Drafts(_session).editingChanges(
	) | rpl::on_next([=] {
		_previous = std::nullopt;
		barStateChanged();
	}, _bar->lifetime());
	_button->setClickedCallback([=] {
		if (const auto thread = currentThread()) {
			if (const auto window = _show->resolveWindow()) {
				ShowDraftsSection(window, thread);
			}
		}
	});
	Drafts(_session).changes(
	) | rpl::on_next([=] {
		refreshAndRelayout();
		barStateChanged();
	}, _button->lifetime());
	_field->shownValue(
	) | rpl::skip(1) | rpl::on_next([=] {
		refreshAndRelayout();
		barStateChanged();
	}, _button->lifetime());
	_field->changes(
	) | rpl::on_next([=] {
		fieldChanged();
	}, _button->lifetime());
	_snapshotTimer.setCallback([=] { takeSnapshot(); });
	_pendingTimer.setCallback([=] { checkPending(); });
	setupShortcut();
	Instances().push_back(this);
}

ComposeDrafts::~ComposeDrafts() {
	Instances().erase(ranges::remove(Instances(), this), end(Instances()));
}

bool ComposeDrafts::shows(
		not_null<Main::Session*> session,
		DraftsThread thread) const {
	return (_session == session) && (currentThread() == thread);
}

DraftsThread ComposeDrafts::currentThread() const {
	const auto thread = _thread();
	return thread ? DraftsThread::From(thread) : DraftsThread();
}

std::shared_ptr<const Iv::RichPage> ComposeDrafts::richShown() const {
	return _rich ? _rich() : nullptr;
}

uint64 ComposeDrafts::editingId() const {
	const auto thread = currentThread();
	return (thread && !_editing()) ? Drafts(_session).editing(thread) : 0;
}

bool ComposeDrafts::refreshBar() {
	const auto id = editingId();
	const auto shown = (id != 0) && (!_field->isHidden() || richShown());
	if (shown) {
		const auto draft = Drafts(_session).find(id);
		const auto subtitle = BarSubtitle(draft);
		_bar->setSubtitle((draft && !draft->files.empty() && !richShown())
			? Lower(u"%1 \u00B7 saved without media"_q).arg(subtitle)
			: subtitle);
	}
	if (_bar->isHidden() != shown) {
		return false;
	}
	_bar->setVisible(shown);
	return true;
}

void ComposeDrafts::barStateChanged() {
	refreshBar();
	if (_barChanged) {
		_barChanged();
	}
}

int ComposeDrafts::barHeight() {
	if (refreshBar() && !_barRelayoutQueued) {
		_barRelayoutQueued = true;
		InvokeQueued(_bar.get(), [=] {
			_barRelayoutQueued = false;
			if (_barChanged) {
				_barChanged();
			}
		});
	}
	return _bar->isHidden() ? 0 : _bar->height();
}

void ComposeDrafts::moveBar(int width, int bottom) {
	const auto height = barHeight();
	_bar->setGeometry(0, bottom - height, width, st::historyReplyHeight);
}

bool ComposeDrafts::savesDraft() const {
	return !_sendingThrough && (editingId() != 0);
}

bool ComposeDrafts::intercept() {
	if (!savesDraft()) {
		return false;
	} else if (save(false)) {
		finishEditing();
	}
	return true;
}

void ComposeDrafts::finishEditing() {
	if (const auto thread = currentThread()) {
		_previous = std::nullopt;
		FinishDraftEditing(_session, thread);
	}
}

void ComposeDrafts::sendThrough(Api::SendOptions options) {
	const auto thread = currentThread();
	const auto id = editingId();
	if (!thread || !id || !_send) {
		return;
	}
	if (DockedHasFiles(_session, thread)) {
		const auto session = _session;
		DockedAfterSend(session, thread, [=] {
			auto &store = Drafts(session);
			if (store.editing(thread) != id) {
				return;
			}
			const auto before = store.editingBefore(thread);
			const auto beforeRich = store.editingBeforeRich(thread);
			store.stopEditing(thread);
			store.remove(id);
			RestoreFieldDraft(session, thread, before, beforeRich);
		});
		_sendingThrough = true;
		_send(options);
		_sendingThrough = false;
		return;
	}
	_sendingThrough = true;
	_send(options);
	_sendingThrough = false;
	if (!_field->getLastText().isEmpty() || richShown()) {
		return;
	}
	auto &store = Drafts(_session);
	const auto before = store.editingBefore(thread);
	const auto beforeRich = store.editingBeforeRich(thread);
	store.stopEditing(thread);
	store.remove(id);
	if (before || beforeRich) {
		_previous = std::nullopt;
		RestoreFieldDraft(_session, thread, before, beforeRich);
	}
}

void ComposeDrafts::fieldChanged() {
	const auto thread = currentThread();
	const auto &text = _field->getLastText();
	if (!thread || _editing()) {
		_previous = std::nullopt;
		_snapshot = std::nullopt;
		return;
	}
	if (_previous
		&& _previous->thread == thread
		&& DiscardLost(_previous->text.text, text)) {
		auto snapshot = std::move(*_previous);
		if (_snapshot
			&& _snapshot->thread == thread
			&& _snapshot->text.text == snapshot.text.text) {
			snapshot = *_snapshot;
		}
		_pending.push_back({ std::move(snapshot), crl::now() });
		_pendingTimer.callOnce(kPendingDelay);
	}
	if (DiscardMeaningful(text)) {
		_previous = Snapshot{
			.thread = thread,
			.text = { text, {} },
			.reply = (_snapshot && _snapshot->thread == thread)
				? _snapshot->reply
				: FullReplyTo(),
		};
		_snapshotTimer.callOnce(kSnapshotDelay);
	} else {
		_previous = std::nullopt;
	}
}

void ComposeDrafts::takeSnapshot() {
	const auto thread = currentThread();
	if (!thread || _editing() || !DiscardMeaningful(_field->getLastText())) {
		return;
	}
	_snapshot = Snapshot{
		.thread = thread,
		.text = _field->getTextWithTags(),
		.reply = _reply(),
		.webpage = _webpage(),
	};
	if (_previous && _previous->thread == thread) {
		_previous->reply = _snapshot->reply;
		_previous->webpage = _snapshot->webpage;
	}
}

void ComposeDrafts::checkPending() {
	if (_pending.empty()) {
		return;
	}
	const auto window = _show->resolveWindow();
	if (window && window->isLayerShown()) {
		_pendingTimer.callOnce(kPendingDelay);
		return;
	}
	auto &store = Drafts(_session);
	const auto current = currentThread();
	const auto editing = _editing();
	const auto field = NormalizedDiscardText(_field->getLastText());
	for (auto &pending : base::take(_pending)) {
		const auto &snapshot = pending.snapshot;
		const auto text = NormalizedDiscardText(snapshot.text.text);
		if (store.sentSince(snapshot.thread.peer, pending.when - kSentWindow)) {
			continue;
		} else if (current == snapshot.thread && !editing) {
			if (field.contains(text)) {
				continue;
			}
		} else if (LocalDraftContains(_session, snapshot.thread, text)) {
			continue;
		}
		store.addDiscarded(
			snapshot.thread,
			snapshot.text,
			snapshot.reply,
			snapshot.webpage);
	}
}

bool ComposeDrafts::refresh() {
	const auto thread = currentThread();
	if (const auto resolved = thread ? _thread() : nullptr) {
		Drafts(_session).trackScheduled(resolved->owningHistory());
	}
	const auto count = thread ? Drafts(_session).savedCount(thread) : 0;
	_button->setCount(count);
	const auto shown = _allowed
		&& (count > 0)
		&& !_field->isHidden()
		&& !_editing();
	if (_button->isHidden() != shown) {
		return false;
	}
	_button->setVisible(shown);
	return true;
}

void ComposeDrafts::refreshAndRelayout() {
	if (refresh()) {
		_relayout();
	}
}

int ComposeDrafts::shownWidth() {
	refresh();
	return _button->isHidden() ? 0 : _button->width();
}

int ComposeDrafts::moveToRight(int right, int top) {
	refresh();
	_button->moveToRight(right, top);
	return _button->isHidden() ? 0 : _button->width();
}

bool ComposeDrafts::setAllowed(bool allowed) {
	if (_allowed == allowed) {
		return false;
	}
	_allowed = allowed;
	return refresh();
}

void ComposeDrafts::fillMenuDetails(SendMenu::Details &details) {
	if (!currentThread() || _editing() || (!DraftsMenu() && !editingId())) {
		return;
	}
	details.teleMenu = crl::guard(_button.get(), [=](
			not_null<Ui::PopupMenu*> menu) {
		fillMenu(menu);
	});
}

void ComposeDrafts::fillMenu(not_null<Ui::PopupMenu*> menu) {
	const auto thread = currentThread();
	if (!thread) {
		return;
	}
	const auto &store = Drafts(_session);
	const auto guard = _button.get();
	if (!menu->empty()) {
		menu->addSeparator();
	}
	if (editingId()) {
		AddSendThroughActions(
			menu,
			guard,
			_show,
			_sendDetails ? _sendDetails() : SendMenu::Details(),
			crl::guard(guard, [=](Api::SendOptions options) {
				sendThrough(options);
			}));
		menu->addAction(Lower(u"Save as new draft"_q), crl::guard(guard, [=] {
			if (save(true)) {
				finishEditing();
			}
		}), &st::menuIconArchive);
	} else {
		menu->addAction(Lower(u"Save as draft"_q), crl::guard(guard, [=] {
			save(true);
		}), &st::menuIconArchive);
	}
	const auto open = crl::guard(guard, [=] {
		if (const auto window = _show->resolveWindow()) {
			ShowDraftsSection(window, thread);
		}
	});
	if (const auto count = store.savedCount(thread)) {
		menu->addAction(
			Lower(u"Saved drafts (%1)"_q).arg(count),
			open,
			&st::menuIconArchiveOpen);
	}
	if (const auto count = store.discardedCount(thread)) {
		menu->addAction(
			Lower(u"Recently discarded (%1)"_q).arg(count),
			open,
			&st::menuIconRestore);
	}
}

void ComposeDrafts::setupShortcut() {
	base::install_event_filter(
		_button.get(),
		_field->rawTextEdit(),
		[=](not_null<QEvent*> e) {
			if (e->type() != QEvent::KeyPress) {
				return base::EventFilterResult::Continue;
			}
			const auto event = static_cast<QKeyEvent*>(e.get());
			if (IsCancelShortcut(event) && editingId()) {
				finishEditing();
				return base::EventFilterResult::Cancel;
			} else if (!IsSaveShortcut(event)
				|| !currentThread()
				|| _editing()) {
				return base::EventFilterResult::Continue;
			} else if (!intercept()) {
				save(true);
			}
			return base::EventFilterResult::Cancel;
		});
	InvokeQueued(_button.get(), [=] {
		base::install_event_filter(
			_button.get(),
			_button->window(),
			[=](not_null<QEvent*> e) {
				if (e->type() != QEvent::KeyPress
					|| !richShown()
					|| !_button->parentWidget()->isVisible()
					|| !currentThread()
					|| _editing()) {
					return base::EventFilterResult::Continue;
				}
				const auto event = static_cast<QKeyEvent*>(e.get());
				if (IsCancelShortcut(event) && editingId()) {
					finishEditing();
					return base::EventFilterResult::Cancel;
				} else if (!IsSaveShortcut(event)) {
					return base::EventFilterResult::Continue;
				} else if (!intercept()) {
					save(true);
				}
				return base::EventFilterResult::Cancel;
			});
	});
}

bool ComposeDrafts::save(bool asNew) {
	const auto thread = currentThread();
	if (!thread || _editing()) {
		return false;
	} else if (!richShown()) {
		if (auto media = DockedDraftFiles(_session, thread)) {
			return saveMedia(asNew, std::move(*media));
		}
	}
	auto text = _field->getTextWithAppliedMarkdown();
	const auto page = Data::DraftStringIsEmpty(text.text)
		? richShown()
		: nullptr;
	if (!page && Data::DraftStringIsEmpty(text.text)) {
		ShowTeleToast(_show, Lower(u"Type something to save it as a draft."_q));
		return false;
	}
	auto &store = Drafts(_session);
	const auto reply = NormalizeDraftReply(_reply(), thread);
	const auto webpage = page ? Data::WebPageDraft() : _webpage();
	const auto updating = asNew ? uint64() : store.editing(thread);
	const auto existing = updating ? store.find(updating) : nullptr;
	auto draft = existing ? *existing : SavedDraft{ .thread = thread };
	draft.text = std::move(text);
	draft.reply = reply;
	draft.webpage = webpage;
	draft.files.clear();
	draft.filesWay = 0;
	draft.invertCaption = false;
	if (!AssignRichDraft(_session, draft, page)) {
		ShowTeleToast(_show, Lower(
			u"This rich message can't be saved as a draft yet, "
			"wait until its media is uploaded."_q));
		return false;
	}
	if (existing) {
		store.update(std::move(draft));
		ShowDraftSavedToast(_show, thread, true);
		return true;
	}
	store.add(std::move(draft));
	ShowDraftSavedToast(_show, thread, false);
	if (!editingId()) {
		_previous = std::nullopt;
		if (page && _clearRich) {
			_clearRich();
		} else {
			RestoreFieldDraft(_session, thread, nullptr, nullptr);
		}
	}
	return true;
}

bool ComposeDrafts::saveMedia(bool asNew, DockedDraftMedia &&media) {
	const auto thread = currentThread();
	if (media.failed) {
		ShowTeleToast(_show, Lower(u"This file can't be kept in a draft."_q));
		return false;
	}
	const auto session = _session;
	const auto editing = Drafts(session).editing(thread);
	const auto ids = media.ids;
	const auto way = media.way;
	const auto price = media.price;
	const auto invert = media.invert;
	auto done = Fn<void()>();
	if (!editing) {
		done = [=] {
			DockedForgetFiles(session, thread, ids);
			RestoreFieldDraft(session, thread, nullptr, nullptr);
		};
	}
	ImportMediaDraft(_show, std::move(media.sources), {
		.thread = thread,
		.text = _field->getTextWithAppliedMarkdown(),
		.reply = NormalizeDraftReply(_reply(), thread),
		.way = way,
		.price = price,
		.invert = invert,
		.editingId = asNew ? uint64() : editing,
		.finishEditing = (editing != 0),
		.done = std::move(done),
	});
	_previous = std::nullopt;
	return false;
}

std::optional<DraftFileSource> DraftSourceFromFile(
		const Ui::PreparedFile &file,
		const DraftsStore &store) {
	const auto image = file.information
		? std::get_if<Ui::PreparedFileInformation::Image>(
			&file.information->media)
		: nullptr;
	auto source = DraftFileSource{
		.name = (!file.displayName.isEmpty()
			? file.displayName
			: !file.path.isEmpty()
			? QFileInfo(file.path).fileName()
			: QString()),
		.size = file.size,
		.thumbnail = ((image && !image->data.isNull())
			? image->data
			: file.preview),
		.spoiler = file.spoiler,
		.caption = file.caption,
		.ttl = int32(file.ttlSeconds),
		.type = int32(file.type),
		.modifications = DockedVideoState(file),
	};
	if (!file.path.isEmpty()) {
		source.path = file.path;
		source.reuse = store.storedForExported(file.path);
	} else if (!file.content.isEmpty()) {
		source.bytes = file.content;
	} else if (image && !image->data.isNull()) {
		source.image = image->data;
		source.name = u"image.png"_q;
	} else {
		return std::nullopt;
	}
	if (source.name.isEmpty()) {
		source.name = (file.type == Ui::PreparedFile::Type::Photo)
			? u"image.png"_q
			: u"file"_q;
	}
	if (file.videoCover) {
		if (auto cover = DraftSourceFromFile(*file.videoCover, store)) {
			cover->name = u"cover.png"_q;
			source.cover = std::make_shared<DraftFileSource>(
				std::move(*cover));
		}
	}
	return source;
}

void ImportMediaDraft(
		std::shared_ptr<ChatHelpers::Show> show,
		std::vector<DraftFileSource> sources,
		MediaDraft draft) {
	const auto session = &show->session();
	const auto count = int(sources.size());
	auto covers = std::vector<int>();
	for (auto i = 0; i != count; ++i) {
		if (auto cover = base::take(sources[i].cover)) {
			covers.push_back(i);
			sources.push_back(std::move(*cover));
		}
	}
	Drafts(session).importFiles(std::move(sources), [=](
			std::optional<std::vector<SavedDraftFile>> imported) {
		if (!imported || int(imported->size()) != count + int(covers.size())) {
			ShowTeleToast(
				show,
				Lower(u"Couldn't copy the files into the draft."_q));
			return;
		}
		auto files = std::make_optional(std::vector<SavedDraftFile>(
			imported->begin(),
			imported->begin() + count));
		for (auto i = 0; i != int(covers.size()); ++i) {
			(*files)[covers[i]].cover = (*imported)[count + i].stored;
		}
		auto &store = Drafts(session);
		const auto editingId = draft.editingId;
		if (const auto existing = editingId ? store.find(editingId) : nullptr) {
			auto copy = *existing;
			AssignRichDraft(session, copy, nullptr);
			copy.text = draft.text;
			copy.reply = draft.reply;
			copy.webpage = Data::WebPageDraft();
			copy.files = std::move(*files);
			copy.filesWay = draft.way;
			copy.price = draft.price;
			copy.invertCaption = draft.invert;
			store.update(std::move(copy));
			if (draft.toast) {
				ShowDraftSavedToast(show, draft.thread, true);
			}
		} else {
			store.add({
				.thread = draft.thread,
				.text = draft.text,
				.reply = draft.reply,
				.files = std::move(*files),
				.filesWay = draft.way,
				.price = draft.price,
				.invertCaption = draft.invert,
				.discarded = draft.discarded,
			});
			if (draft.toast) {
				ShowDraftSavedToast(show, draft.thread, false);
			}
		}
		if (draft.finishEditing) {
			FinishDraftEditing(session, draft.thread);
		}
		if (draft.done) {
			draft.done();
		}
	});
}

struct SendFilesBoxAccess {
	[[nodiscard]] static DraftsThread Thread(not_null<SendFilesBox*> box);
	[[nodiscard]] static bool SavesOnly(not_null<SendFilesBox*> box);
	[[nodiscard]] static bool Allowed(not_null<SendFilesBox*> box);
	[[nodiscard]] static uint64 Editing(not_null<SendFilesBox*> box);
	static void Save(not_null<SendFilesBox*> box, bool asNew);
	static void SendThrough(
		not_null<SendFilesBox*> box,
		Api::SendOptions options);
	static bool Intercept(not_null<SendFilesBox*> box);
	static void FillMenu(
		not_null<SendFilesBox*> box,
		not_null<Ui::PopupMenu*> menu,
		SendMenu::Details details);
	static void Setup(not_null<SendFilesBox*> box);
	static void AddButton(not_null<SendFilesBox*> box);
};

DraftsThread SendFilesBoxAccess::Thread(not_null<SendFilesBox*> box) {
	const auto topicRootId = box->_replyTo.topicRootId
		? box->_replyTo.topicRootId
		: MsgId(box->property("teleDraftsTopic").toLongLong());
	const auto monoforumPeerId = box->_replyTo.monoforumPeerId
		? box->_replyTo.monoforumPeerId
		: PeerId(box->property("teleDraftsMonoforum").toULongLong());
	return {
		.peer = box->_toPeer->id,
		.topicRootId = topicRootId,
		.monoforumPeerId = monoforumPeerId,
	};
}

bool SendFilesBoxAccess::SavesOnly(not_null<SendFilesBox*> box) {
	return box->property("teleDraftsSave").toBool();
}

bool SendFilesBoxAccess::Allowed(not_null<SendFilesBox*> box) {
	return (box->_sendType == Api::SendType::Normal)
		&& (box->_confirmedCallback != nullptr)
		&& !SavesOnly(box);
}

uint64 SendFilesBoxAccess::Editing(not_null<SendFilesBox*> box) {
	return Allowed(box)
		? Drafts(&box->_show->session()).editing(Thread(box))
		: 0;
}

bool SendFilesBoxAccess::Intercept(not_null<SendFilesBox*> box) {
	if (!Editing(box) || box->property("teleDraftsThrough").toBool()) {
		return false;
	}
	Save(box, false);
	return true;
}

void SendFilesBoxAccess::SendThrough(
		not_null<SendFilesBox*> box,
		Api::SendOptions options) {
	const auto id = Editing(box);
	if (!id) {
		return;
	}
	const auto session = &box->_show->session();
	const auto thread = Thread(box);
	box->setProperty("teleDraftsThrough", true);
	box->send(options, false);
	if (!box->_confirmed) {
		return;
	}
	auto &store = Drafts(session);
	const auto before = store.editingBefore(thread);
	const auto beforeRich = store.editingBeforeRich(thread);
	store.stopEditing(thread);
	store.remove(id);
	RestoreFieldDraft(session, thread, before, beforeRich);
}

void SendFilesBoxAccess::Save(not_null<SendFilesBox*> box, bool asNew) {
	if (!Allowed(box)) {
		return;
	} else if (box->_preparing) {
		ShowTeleToast(box, Lower(u"Wait until the files are ready."_q));
		return;
	}
	const auto thread = Thread(box);
	const auto show = box->_show;
	auto &store = Drafts(&show->session());
	for (auto &item : box->_list.files) {
		item.spoiler = false;
	}
	box->applyBlockChanges();
	Storage::ApplyModifications(box->_list, false);
	auto sources = std::vector<DraftFileSource>();
	for (const auto &file : box->_list.files) {
		auto source = DraftSourceFromFile(file, store);
		if (!source) {
			ShowTeleToast(box, Lower(u"This file can't be kept in a draft."_q));
			return;
		}
		sources.push_back(std::move(*source));
	}
	auto draft = MediaDraft{
		.thread = thread,
		.text = box->fieldText(),
		.reply = NormalizeDraftReply(box->_replyTo, thread),
		.way = box->_sendWay.current().serialize(),
		.price = box->hasPrice() ? box->_price.current() : uint64(),
		.invert = box->_invertCaption,
		.editingId = asNew ? uint64() : store.editing(thread),
		.finishEditing = (store.editing(thread) != 0),
	};
	box->_confirmed = true;
	box->closeBox();
	ImportMediaDraft(show, std::move(sources), std::move(draft));
}

void SendFilesBoxAccess::FillMenu(
		not_null<SendFilesBox*> box,
		not_null<Ui::PopupMenu*> menu,
		SendMenu::Details details) {
	if (!menu->empty()) {
		menu->addSeparator();
	}
	if (Editing(box)) {
		AddSendThroughActions(
			menu,
			box,
			box->_show,
			details,
			crl::guard(box, [=](Api::SendOptions options) {
				SendThrough(box, options);
			}));
		menu->addAction(Lower(u"Save as new draft"_q), crl::guard(box, [=] {
			Save(box, true);
		}), &st::menuIconArchive);
	} else {
		menu->addAction(Lower(u"Save as draft"_q), crl::guard(box, [=] {
			Save(box, true);
		}), &st::menuIconArchive);
	}
}

void SendFilesBoxAccess::Setup(not_null<SendFilesBox*> box) {
	const auto session = &box->_show->session();
	const auto peer = box->_toPeer->id;
	if (SavesOnly(box)) {
		return;
	}
	box->boxClosing() | rpl::on_next([=] {
		if (box->_confirmed) {
			Drafts(session).noteSent(peer);
		}
	}, box->lifetime());
	if (!Allowed(box)) {
		return;
	}
	base::install_event_filter(
		box,
		box->_caption->rawTextEdit(),
		[=](not_null<QEvent*> e) {
			if (e->type() == QEvent::KeyPress
				&& IsSaveShortcut(static_cast<QKeyEvent*>(e.get()))) {
				Save(box, false);
				return base::EventFilterResult::Cancel;
			}
			return base::EventFilterResult::Continue;
		});
}

void SendFilesBoxAccess::AddButton(not_null<SendFilesBox*> box) {
	if (!box->property("teleDrafts").toBool()) {
		box->setProperty("teleDrafts", true);
		Setup(box);
	}
	if ((SavesOnly(box) || Editing(box)) && box->_send) {
		box->_send->setText(rpl::single(Lower(u"Save draft"_q)));
	}
	if (!Allowed(box)) {
		return;
	}
	const auto &menu = box->_st.files.menu;
	const auto &icon = st::menuIconArchive;
	const auto area = menu.rippleAreaSize;
	const auto centered = std::make_shared<style::IconButton>(menu);
	centered->iconPosition = menu.rippleAreaPosition + QPoint(
		(area - icon.width()) / 2,
		(area - icon.height()) / 2);
	const auto button = box->addTopButton(*centered, [=] {
		Save(box, false);
	});
	button->lifetime().add([centered] {});
	button->setIconOverride(&icon, &icon);
	button->setAccessibleName(Lower(u"Save as draft"_q));
}

void SendFilesDraftMenu(
		not_null<SendFilesBox*> box,
		SendMenu::Details &details) {
	if (!SendFilesBoxAccess::Allowed(box)
		|| (!DraftsMenu() && !SendFilesBoxAccess::Editing(box))) {
		return;
	}
	const auto normal = details;
	if (SendFilesBoxAccess::Editing(box)) {
		details.type = SendMenu::Type::Disabled;
		details.effectAllowed = false;
	}
	details.teleMenu = crl::guard(box, [=](not_null<Ui::PopupMenu*> menu) {
		SendFilesBoxAccess::FillMenu(box, menu, normal);
	});
}

bool SendFilesDraftIntercept(not_null<SendFilesBox*> box) {
	return SendFilesBoxAccess::Intercept(box);
}

void AddSendFilesDraftButton(not_null<SendFilesBox*> box) {
	SendFilesBoxAccess::AddButton(box);
}

void SetSendFilesBoxSavesDraft(not_null<SendFilesBox*> box) {
	box->setProperty("teleDraftsSave", true);
}

void NoteSendFilesThread(
		not_null<SendFilesBox*> box,
		const FullReplyTo &replyTo) {
	if (replyTo.topicRootId) {
		box->setProperty("teleDraftsTopic", qint64(replyTo.topicRootId.bare));
	}
	if (replyTo.monoforumPeerId) {
		box->setProperty(
			"teleDraftsMonoforum",
			quint64(replyTo.monoforumPeerId.value));
	}
}

bool SaveBundleAsDraft(
		std::shared_ptr<ChatHelpers::Show> show,
		DraftsThread thread,
		std::shared_ptr<Ui::PreparedBundle> bundle,
		bool invertCaption,
		uint64 price) {
	const auto &store = Drafts(&show->session());
	auto sources = std::vector<DraftFileSource>();
	auto text = TextWithTags();
	auto captioned = -1;
	for (const auto &group : bundle->groups) {
		for (const auto &file : group.list.files) {
			auto source = DraftSourceFromFile(file, store);
			if (!source) {
				ShowTeleToast(
					show,
					Lower(u"This file can't be kept in a draft."_q));
				return false;
			}
			if (!file.caption.text.isEmpty()) {
				text = file.caption;
				captioned = int(sources.size());
			}
			sources.push_back(std::move(*source));
		}
	}
	if (captioned >= 0) {
		sources[captioned].caption = TextWithTags();
	}
	ImportMediaDraft(show, std::move(sources), {
		.thread = thread,
		.text = std::move(text),
		.reply = NormalizeDraftReply(FullReplyTo(), thread),
		.way = bundle->way.serialize(),
		.price = price,
		.invert = invertCaption,
		.toast = false,
	});
	return true;
}

void NoteLocalDraftReplace(
		not_null<History*> history,
		MsgId topicRootId,
		PeerId monoforumPeerId,
		const TextWithTags *replacement) {
	const auto session = &history->session();
	const auto thread = DraftsThread{
		.peer = history->peer->id,
		.topicRootId = topicRootId,
		.monoforumPeerId = monoforumPeerId,
	};
	for (const auto instance : Instances()) {
		if (instance->shows(session, thread)) {
			return;
		}
	}
	const auto existing = history->localDraft(topicRootId, monoforumPeerId);
	if (!existing
		|| !DiscardMeaningful(existing->textWithTags.text)
		|| (replacement
			&& !DiscardLost(existing->textWithTags.text, replacement->text))) {
		return;
	}
	auto &store = Drafts(session);
	if (store.sentSince(thread.peer, crl::now() - kSentWindow)) {
		return;
	}
	store.addDiscarded(
		thread,
		existing->textWithTags,
		existing->reply,
		existing->webpage);
}

void NoteCloudDraftReplace(
		not_null<History*> history,
		MsgId topicRootId,
		PeerId monoforumPeerId) {
	const auto existing = history->localDraft(topicRootId, monoforumPeerId);
	const auto cloud = history->cloudDraft(topicRootId, monoforumPeerId);
	if (Data::DraftIsNull(existing) || existing == cloud) {
		return;
	} else if (!cloud) {
		NoteLocalDraftReplace(history, topicRootId, monoforumPeerId, nullptr);
	} else if (!Data::DraftIsNull(cloud)
		&& cloud->date
		&& !cloud->hasRichMessage()
		&& (!existing->date || cloud->date >= existing->date)) {
		NoteLocalDraftReplace(
			history,
			topicRootId,
			monoforumPeerId,
			&cloud->textWithTags);
	}
}

void StartDraftEditing(
		not_null<Main::Session*> session,
		DraftsThread thread,
		uint64 id) {
	Core::App().materializeLocalDrafts();
	auto &store = Drafts(session);
	const auto already = (store.editing(thread) != 0);
	auto before = already
		? store.editingBefore(thread)
		: CopyLocalDraft(session, thread);
	auto beforeRich = already
		? store.editingBeforeRich(thread)
		: CopyRichCloudDraft(session, thread);
	store.startEditing(thread, id, std::move(before), std::move(beforeRich));
}

void FinishDraftEditing(
		not_null<Main::Session*> session,
		DraftsThread thread) {
	auto &store = Drafts(session);
	if (!store.editing(thread)) {
		store.stopEditing(thread);
		return;
	}
	const auto before = store.editingBefore(thread);
	const auto beforeRich = store.editingBeforeRich(thread);
	store.stopEditing(thread);
	RestoreFieldDraft(session, thread, before, beforeRich);
}

std::optional<bool> SaveEditedRichDraft(
		not_null<History*> history,
		MsgId topicRootId,
		PeerId monoforumPeerId,
		const Iv::RichPage &page) {
	const auto session = &history->session();
	const auto thread = DraftsThread{
		.peer = history->peer->id,
		.topicRootId = topicRootId,
		.monoforumPeerId = monoforumPeerId,
	};
	auto &store = Drafts(session);
	const auto id = store.editing(thread);
	const auto existing = id ? store.find(id) : nullptr;
	if (!existing) {
		return std::nullopt;
	}
	const auto show = ShowForHistory(history);
	auto copy = *existing;
	if (auto simple = Iv::SerializeAsSimple(page, session)) {
		AssignRichDraft(session, copy, nullptr);
		copy.text = TextWithTags{
			simple->text,
			TextUtilities::ConvertEntitiesToTextTags(simple->entities),
		};
		copy.webpage = Data::WebPageDraft{ .removed = true };
		copy.files.clear();
		copy.filesWay = 0;
		copy.invertCaption = false;
	} else if (!AssignRichDraft(
			session,
			copy,
			std::make_shared<const Iv::RichPage>(page))) {
		if (show) {
			ShowTeleToast(show, Lower(
				u"This rich message can't be saved as a draft yet, "
				"wait until its media is uploaded."_q));
		}
		return false;
	}
	store.update(std::move(copy));
	if (show) {
		ShowDraftSavedToast(show, thread, true);
	}
	crl::on_main(session, [=] {
		crl::on_main(session, [=] {
			FinishDraftEditing(session, thread);
		});
	});
	return true;
}

int ComposeDraftsBarHeight(ComposeDrafts *drafts) {
	return drafts ? drafts->barHeight() : 0;
}

void ComposeDraftsMoveBar(ComposeDrafts *drafts, int width, int bottom) {
	if (drafts) {
		drafts->moveBar(width, bottom);
	}
}

bool ComposeDraftsSaves(const ComposeDrafts *drafts) {
	return drafts && drafts->savesDraft();
}

bool ComposeDraftsIntercept(ComposeDrafts *drafts) {
	return drafts && drafts->intercept();
}

int ComposeDraftsWidth(ComposeDrafts *drafts) {
	return drafts ? drafts->shownWidth() : 0;
}

int ComposeDraftsMove(ComposeDrafts *drafts, int right, int top) {
	return drafts ? drafts->moveToRight(right, top) : 0;
}

bool ComposeDraftsAllow(ComposeDrafts *drafts, bool allowed) {
	return drafts && drafts->setAllowed(allowed);
}

void ComposeDraftsMenu(ComposeDrafts *drafts, SendMenu::Details &details) {
	if (drafts) {
		drafts->fillMenuDetails(details);
	}
}

} // namespace Tele

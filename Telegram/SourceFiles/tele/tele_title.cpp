#include "tele/scripting/tele_script_app.h"
#include "tele/tele_title.h"

#include "base/timer.h"
#include "core/application.h"
#include "core/version.h"
#include "data/data_changes.h"
#include "data/data_forum_topic.h"
#include "data/data_thread.h"
#include "data/data_user.h"
#include "dialogs/dialogs_key.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "mtproto/facade.h"
#include "mtproto/mtp_instance.h"
#include "tele/tele_build.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_options.h"
#include "tele/tele_title_template.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

namespace Tele {
namespace {

using namespace Titles;

enum class Target {
	Label,
	Window,
};

struct Context {
	Window::SessionController *controller = nullptr;
	const std::vector<Token> *label = nullptr;
	QDateTime now;
};

[[nodiscard]] Context MakeContext(
		not_null<Window::Controller*> window,
		Target target) {
	const auto locked = (target == Target::Window)
		? WindowTitleLocked()
		: Core::App().passcodeLocked();
	return {
		.controller = locked
			? nullptr
			: window->sessionController(),
		.now = QDateTime::currentDateTime(),
	};
}

[[nodiscard]] QString ThreadName(not_null<Data::Thread*> thread, bool brief) {
	if (const auto topic = thread->asTopic()) {
		return topic->title();
	}
	const auto peer = thread->owningHistory()->peer;
	return peer->isSelf()
		? tr::lng_saved_messages(tr::now)
		: brief
		? peer->shortName()
		: peer->name();
}

[[nodiscard]] bool Connecting(not_null<Main::Session*> session) {
	const auto state = session->account().mtp().dcstate();
	return (state == MTP::ConnectingState)
		|| (state == MTP::DisconnectedState)
		|| (state < 0);
}

[[nodiscard]] std::optional<QString> RenderIn(
	const std::vector<Token> &tokens,
	const Context &context);

[[nodiscard]] QString Counter(int count, bool brief) {
	const auto text = QString::number(count);
	return brief ? Compact(text) : text;
}

[[nodiscard]] std::optional<QString> Value(
		const Token &token,
		const Context &context) {
	const auto &name = token.name;
	const auto &format = token.format;
	const auto brief = token.brief;
	const auto controller = context.controller;
	const auto user = controller
		? controller->session().user().get()
		: nullptr;
	const auto key = controller
		? controller->activeChatCurrent()
		: Dialogs::Key();
	const auto thread = key ? key.thread() : nullptr;
	const auto date = context.now.date();
	if (name == u"build"_q) {
		return (BuildNumber() > 0)
			? QString::number(BuildNumber())
			: Lower(u"DEV"_q);
	} else if (name == u"version"_q) {
		const auto version = QString::fromLatin1(AppVersionStr);
		return brief ? version.section('.', 0, 1) : version;
	} else if (name == u"time"_q) {
		return context.now.toString(format.isEmpty() ? u"HH:mm"_q : format);
	} else if (name == u"date"_q) {
		return format.isEmpty()
			? QLocale().toString(date, QLocale::ShortFormat)
			: context.now.toString(format);
	} else if (name == u"weekday"_q) {
		return QLocale().dayName(
			date.dayOfWeek(),
			brief ? QLocale::ShortFormat : QLocale::LongFormat);
	} else if (name == u"day"_q) {
		return QString::number(date.day());
	} else if (name == u"month"_q) {
		return QLocale().monthName(
			date.month(),
			brief ? QLocale::ShortFormat : QLocale::LongFormat);
	} else if (name == u"name"_q) {
		return !user
			? QString()
			: (brief && !user->firstName.isEmpty())
			? user->firstName
			: user->name();
	} else if (name == u"username"_q) {
		return user ? user->username() : QString();
	} else if (name == u"id"_q) {
		return user
			? QString::number(peerToUser(user->id).bare)
			: QString();
	} else if (name == u"accounts"_q) {
		return controller
			? Counter(Core::App().domain().accountsAuthedCount(), brief)
			: QString();
	} else if (name == u"unread"_q) {
		return controller
			? Counter(Core::App().unreadBadge(), brief)
			: QString();
	} else if (name == u"chat"_q) {
		return thread ? ThreadName(thread, brief) : QString();
	} else if (name == u"chat_unread"_q) {
		return thread
			? Counter(thread->chatListBadgesState().unreadCounter, brief)
			: QString();
	} else if (name == u"status"_q) {
		return (controller && Connecting(&controller->session()))
			? (brief ? QString(QChar(0x2026)) : u"connecting"_q)
			: QString();
	} else if (name == u"label"_q && context.label) {
		auto inner = context;
		inner.label = nullptr;
		return RenderIn(*context.label, inner).value_or(QString());
	}
	return std::nullopt;
}

std::optional<QString> RenderIn(
		const std::vector<Token> &tokens,
		const Context &context) {
	return Render(tokens, [&](const Token &token) {
		return Value(token, context);
	});
}

[[nodiscard]] crl::time TickDelay(Tick tick) {
	const auto period = (tick == Tick::Second) ? 1000 : 60 * 1000;
	const auto now = QTime::currentTime().msecsSinceStartOfDay();
	return period - (now % period) + 10;
}

[[nodiscard]] rpl::producer<QString> LiveText(
		not_null<Window::Controller*> window,
		Target target) {
	return [=](auto consumer) {
		auto lifetime = rpl::lifetime();
		struct State {
			Template parsed;
			Template label;
			Tick tick = Tick::None;
			base::Timer timer;
			rpl::lifetime session;
			std::optional<QString> last;
		};
		const auto state = lifetime.make_state<State>();
		const auto push = [=] {
			auto context = MakeContext(window, target);
			if (target == Target::Window) {
				context.label = &state->label.tokens;
			}
			auto text = RenderIn(
				state->parsed.tokens,
				context).value_or(QString());
			if (state->last != text) {
				state->last = text;
				consumer.put_next_copy(text);
			}
			if (state->tick != Tick::None) {
				state->timer.callOnce(TickDelay(state->tick));
			}
		};
		state->timer.setCallback(push);
		const auto titled = (target == Target::Window);
		rpl::combine(
			titled ? WindowTitleTemplateValue() : TitleTemplateValue(),
			(titled
				? TitleTemplateValue()
				: rpl::producer<QString>(rpl::single(QString())))
		) | rpl::on_next([=](const QString &source, const QString &label) {
			state->parsed = Parse(source, titled);
			state->label = Parse(label);
			state->tick = state->parsed.label
				? std::max(state->parsed.tick, state->label.tick)
				: state->parsed.tick;
			state->timer.cancel();
			push();
		}, lifetime);
		rpl::merge(
			Core::App().unreadBadgeChanges(),
			Core::App().domain().accountsChanges(),
			Core::App().passcodeLockChanges() | rpl::to_empty
		) | rpl::on_next(push, lifetime);
		window->sessionControllerValue(
		) | rpl::on_next([=](Window::SessionController *controller) {
			state->session.destroy();
			if (controller) {
				using Flag = Data::PeerUpdate::Flag;
				rpl::merge(
					controller->activeChatChanges() | rpl::to_empty,
					controller->session().changes().peerFlagsValue(
						controller->session().user(),
						Flag::Name | Flag::Username
					) | rpl::skip(1) | rpl::to_empty
				) | rpl::on_next(push, state->session);
			}
			push();
		}, lifetime);
		return lifetime;
	};
}

} // namespace

QString TitleText(not_null<Window::Controller*> window) {
	return PreviewTitleText(window, TitleTemplate());
}

QString PreviewTitleText(
		not_null<Window::Controller*> window,
		const QString &source) {
	return RenderIn(
		Parse(source).tokens,
		MakeContext(window, Target::Label)).value_or(QString());
}

rpl::producer<QString> TitleTextValue(not_null<Window::Controller*> window) {
	return LiveText(window, Target::Label);
}

QString PreviewWindowTitleText(
		not_null<Window::Controller*> window,
		const QString &source) {
	const auto label = Parse(TitleTemplate());
	auto context = MakeContext(window, Target::Window);
	context.label = &label.tokens;
	return RenderIn(Parse(source, true).tokens, context).value_or(QString());
}

std::optional<QString> WindowTitleText(not_null<Window::Controller*> window) {
	if (const auto script = Scripting::ScriptWindowTitle()
		; script && !WindowTitleLocked()) {
		return script->isEmpty() ? u" "_q : *script;
	}
	const auto source = WindowTitleTemplate();
	if (source.isEmpty()) {
		return std::nullopt;
	}
	const auto text = PreviewWindowTitleText(window, source);
	return text.isEmpty() ? u" "_q : text;
}

bool WindowTitleLocked() {
	return Core::App().passcodeLocked() || StreamerMode();
}

rpl::producer<> WindowTitleChanges(not_null<Window::Controller*> window) {
	return rpl::merge(
		WindowTitleTemplateValue(
		) | rpl::map([](const QString &source) {
			return source.isEmpty();
		}) | rpl::distinct_until_changed(
		) | rpl::map([=](bool empty) -> rpl::producer<> {
			if (empty) {
				return rpl::single(rpl::empty);
			}
			return LiveText(window, Target::Window) | rpl::to_empty;
		}) | rpl::flatten_latest(),
		StreamerModeValue() | rpl::skip(1) | rpl::to_empty,
		Scripting::ScriptWindowTitleChanges());
}

} // namespace Tele

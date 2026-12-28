#include "tele/scripting/tele_script_box.h"

#include "base/platform/base_platform_info.h"
#include "main/main_session.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/scripting/tele_script_permissions.h"
#include "tele/scripting/tele_script_widgets.h"
#include "tele/tele_lowercase.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/show.h"
#include "ui/text/text_utilities.h"
#include "styles/style_layers.h"

namespace Tele::Scripting {
namespace {

[[nodiscard]] QString ScopeTitle(
		Capability capability,
		std::string_view scope) {
	if (capability == Capability::AccountWrite && scope == "stories") {
		return Lower(u"post, edit and delete stories"_q);
	} else if (capability == Capability::AccountWrite && scope == "gifts") {
		return Lower(u"transfer, sell, convert and upgrade your gifts"_q);
	}
	static const auto titles = std::vector<std::pair<std::string_view, QString>>{
		{ "self", u"profile"_q },
		{ "peers", u"chats and contacts"_q },
		{ "messages", u"messages"_q },
		{ "dialogs", u"chat list"_q },
		{ "history", u"chat history"_q },
		{ "draft", u"drafts"_q },
		{ "send", u"send messages"_q },
		{ "edit", u"edit messages"_q },
		{ "delete", u"delete messages"_q },
		{ "forward", u"forward messages"_q },
		{ "react", u"react"_q },
		{ "read", u"mark chats as read"_q },
		{ "typing", u"show typing"_q },
		{ "local", u"messages that were never sent"_q },
		{ "notify", u"change notification settings"_q },
		{ "stories", u"stories"_q },
		{ "gifts", u"gifts"_q },
		{ "polls", u"vote in polls and check off checklists"_q },
	};
	const auto i = ranges::find(titles, scope, [](const auto &pair) {
		return pair.first;
	});
	return (i != end(titles))
		? Lower(i->second)
		: QString::fromUtf8(scope.data(), int(scope.size()));
}

[[nodiscard]] QString ProtectionLine() {
	auto text = Lower(u"turn off the account protection: log in, change the "
		"password and sessions, see login codes"_q);
	if (!text.isEmpty()) {
		text[0] = text[0].toUpper();
	}
	return text + '.';
}

struct Group {
	Capability capability;
	QString everything;
	QString some;
};

[[nodiscard]] std::vector<Group> Groups() {
	return {
		{
			Capability::AccountRead,
			Lower(u"Read your profile, chats, messages, history, drafts, "
				"stories and gifts."_q),
			Lower(u"Read your %1."_q),
		},
		{
			Capability::AccountWrite,
			Lower(u"Act as you: send, edit, delete and forward messages, "
				"react, read chats, type, change drafts and notification "
				"settings, post stories and vote in polls (not your gifts: "
				"they need their own grant)."_q),
			Lower(u"Act as you: %1."_q),
		},
		{
			Capability::OnUpdate,
			Lower(u"See everything this account receives."_q),
			Lower(u"See these updates: %1."_q),
		},
		{
			Capability::Call,
			Lower(u"Send any request as you, except dangerous ones."_q),
			Lower(u"Send these requests as you: %1."_q),
		},
		{
			Capability::InterceptRpc,
			Lower(u"Change, answer or block any request tele sends, "
				"except dangerous ones."_q),
			Lower(u"Change, answer or block these requests from tele: "
				"%1."_q),
		},
		{
			Capability::InterceptUpdate,
			Lower(u"Change or hide any update before tele sees it."_q),
			Lower(u"Change or hide these updates: %1."_q),
		},
		{
			Capability::InterceptSendMessage,
			Lower(u"Change or stop the messages you send."_q),
			QString(),
		},
		{
			Capability::Fetch,
			Lower(u"Connect to any server on the internet."_q),
			Lower(u"Connect to these servers: %1."_q),
		},
		{
			Capability::ClipboardRead,
			Lower(u"Read the clipboard."_q),
			QString(),
		},
		{
			Capability::ClipboardWrite,
			Lower(u"Change the clipboard."_q),
			QString(),
		},
		{
			Capability::OpenUrl,
			Lower(u"Open links."_q),
			QString(),
		},
		{
			Capability::Notify,
			Lower(u"Show notifications."_q),
			QString(),
		},
		{
			Capability::InterceptLink,
			Lower(u"See, change or block every link you open."_q),
			QString(),
		},
		{
			Capability::InterceptNotification,
			Lower(u"See or hide your notifications."_q),
			QString(),
		},
		{
			Capability::Scripts,
			Lower(u"Talk to your other scripts: send them messages and "
				"call what they offer."_q),
			QString(),
		},
		{
			Capability::App,
			Lower(u"Control tele: the theme and colors, the window title "
				"and badge, the music player."_q),
			QString(),
		},
		{
			Capability::InterceptDrop,
			Lower(u"See the files and text you drop or paste into chats and "
				"handle them instead of tele."_q),
			QString(),
		},
		{
			Capability::Calls,
			Lower(u"See your calls, answer, decline or start them, mute "
				"you."_q),
			QString(),
		},
		{
			Capability::Accounts,
			Lower(u"See your other accounts in tele and switch between "
				"them."_q),
			QString(),
		},
		{
			Capability::UiRead,
			Lower(u"See everything tele shows in its windows: texts, "
				"buttons and layout."_q),
			QString(),
		},
		{
			Capability::UiWrite,
			Lower(u"Change, hide or add to anything tele shows."_q),
			QString(),
		},
		{
			Capability::FsRead,
			(::Platform::IsMobile()
				? Lower(u"Read any file. Phones don't allow it."_q)
				: Lower(u"Read any file on your computer."_q)),
			(::Platform::IsMobile()
				? Lower(u"Read files in %1. Phones don't allow it."_q)
				: Lower(u"Read files in %1."_q)),
		},
		{
			Capability::FsWrite,
			(::Platform::IsMobile()
				? Lower(u"Create, change and delete any file. Phones don't "
					"allow it."_q)
				: Lower(u"Create, change and delete any file on your "
					"computer."_q)),
			(::Platform::IsMobile()
				? Lower(u"Create, change and delete files in %1. Phones "
					"don't allow it."_q)
				: Lower(u"Create, change and delete files in %1."_q)),
		},
		{
			Capability::Display,
			Lower(u"Change what you see on this device: rewrite or hide "
				"messages, rename people and chats and change their marks, "
				"and show messages that were never sent."_q),
			Lower(u"Change what you see on this device: %1."_q),
		},
		{
			Capability::Options,
			Lower(u"Change any of tele's settings, including ghost mode, "
				"link rewrites and the checkmark server, and your ignore "
				"list, local names and per-chat ghost mode."_q),
			QString(),
		},
		{
			Capability::Exec,
			(::Platform::IsMobile()
				? Lower(u"Run any program. Phones don't allow it."_q)
				: Lower(u"Run any program on your computer, with your "
					"rights."_q)),
			QString(),
		},
		{
			Capability::Automate,
			Lower(u"Press any button in tele for you."_q),
			QString(),
		},
		{
			Capability::DisableApiFiltering,
			ProtectionLine(),
			QString(),
		},
		{
			Capability::AiProvide,
			Lower(u"Handle Telegram's AI features: see the texts and voice "
				"messages you translate, summarize, rewrite or "
				"transcribe."_q),
			QString(),
		},
		{
			Capability::MoneyRead,
			Lower(u"See your Money balance, wallet address and incoming "
				"transfers."_q),
			QString(),
		},
	};
}

[[nodiscard]] bool ReadsPrivateData(Capability capability) {
	switch (capability) {
	case Capability::Call:
	case Capability::OnUpdate:
	case Capability::InterceptRpc:
	case Capability::InterceptUpdate:
	case Capability::InterceptSendMessage:
	case Capability::AccountRead:
	case Capability::ClipboardRead:
	case Capability::InterceptLink:
	case Capability::InterceptNotification:
	case Capability::InterceptDrop:
	case Capability::Calls:
	case Capability::Accounts:
	case Capability::UiRead:
	case Capability::FsRead:
	case Capability::AiProvide:
	case Capability::MoneyRead:
		return true;
	default:
		return false;
	}
}

[[nodiscard]] bool WorksHere(const Grant &grant) {
	return !::Platform::IsMobile()
		|| ((grant.capability != Capability::Exec)
			&& (grant.capability != Capability::FsRead)
			&& (grant.capability != Capability::FsWrite));
}

[[nodiscard]] bool SendsOut(const Grant &grant) {
	if (!WorksHere(grant)) {
		return false;
	}
	const auto scope = std::string_view(grant.scope);
	const auto glob = IsGlob(scope);
	const auto prefix = glob ? scope.substr(0, scope.size() - 1) : scope;
	switch (grant.capability) {
	case Capability::Fetch:
	case Capability::Exec:
	case Capability::OpenUrl:
		return true;
	case Capability::AccountWrite:
		return scope.empty() || (scope == "send");
	case Capability::Call:
		return scope.empty()
			|| prefix.starts_with("messages.send")
			|| (glob && std::string_view("messages.send").starts_with(prefix));
	default:
		return false;
	}
}

[[nodiscard]] bool CoveredByBare(const Grant &grant) {
	return !DangerousName(grant.capability, grant.scope)
		&& !(grant.capability == Capability::AccountWrite
			&& grant.scope == "gifts");
}

[[nodiscard]] TextWithEntities Describe(
		const QString &name,
		const QStringList &requested,
		bool app) {
	auto error = QString();
	const auto permissions = Permissions::Parse(requested, error);
	const auto &grants = permissions.grants();
	const auto bare = [&](Capability capability) {
		return ranges::any_of(grants, [&](const Grant &grant) {
			return (grant.capability == capability) && grant.scope.empty();
		});
	};
	const auto groups = Groups();
	auto result = TextWithEntities{
		Lower(u"%1 asks to:"_q).arg(name),
	};
	const auto add = [&](Tier tier, const QString &line) {
		result.append(u"\n\u2022 "_q).append((tier == Tier::Dangerous)
			? Ui::Text::Bold(line)
			: TextWithEntities{ line });
	};
	for (const auto tier : { Tier::Dangerous, Tier::Caution, Tier::Neutral }) {
		for (const auto &group : groups) {
			auto everything = false;
			auto some = QStringList();
			for (const auto &grant : grants) {
				if (grant.capability != group.capability
					|| GrantTier(grant) != tier) {
					continue;
				} else if (grant.scope.empty()) {
					everything = true;
				} else if (!bare(grant.capability) || !CoveredByBare(grant)) {
					some.push_back(ScopeTitle(grant.capability, grant.scope));
				}
			}
			if (everything) {
				add(tier, group.everything);
			}
			if (!some.isEmpty()) {
				add(tier, group.some.arg(some.join(u", "_q)));
			}
		}
	}
	const auto reads = ranges::any_of(grants, [](const Grant &grant) {
		return WorksHere(grant) && ReadsPrivateData(grant.capability);
	});
	if (reads && ranges::any_of(grants, SendsOut)) {
		result.append(u"\n\n"_q).append(Ui::Text::Bold(Lower(
			u"This script can read your data and send it to the internet."_q)));
	}
	if (app && permissions.any(Capability::Accounts)) {
		result.append(u"\n\n"_q).append(Ui::Text::Bold(Lower(
			u"It runs for the whole app and can use every account with "
			"these grants."_q)));
	}
	return result;
}

void ShowApproval(
		std::shared_ptr<Ui::Show> show,
		not_null<Main::Session*> session,
		const QString &id) {
	const auto scripts = Scripts(session);
	const auto i = ranges::find(scripts, id, &ScriptState::id);
	if (i == end(scripts) || !i->approval) {
		return;
	}
	auto box = Ui::MakeConfirmBox({
		.text = Describe(i->name, i->requested, i->app),
		.confirmed = [=](Fn<void()> close) {
			ApproveScript(session, id);
			close();
		},
		.cancelled = [=](Fn<void()> close) {
			SetScriptEnabled(session, id, false);
			close();
		},
		.confirmText = Lower(u"Allow"_q),
		.title = Lower(u"Script permissions"_q),
	});
	FenceFromScripts(box.data());
	show->show(std::move(box));
}

} // namespace

void ShowScriptApproval(
		std::shared_ptr<Ui::Show> show,
		not_null<Main::Session*> session,
		const QString &id) {
	WhenScriptStarted(session, id, crl::guard(session, [=] {
		if (show->valid()) {
			ShowApproval(show, session, id);
		}
	}));
}

QString DescribeGrant(const QString &grant) {
	auto error = QString();
	const auto permissions = Permissions::Parse({ grant }, error);
	if (!error.isEmpty() || permissions.grants().empty()) {
		return grant;
	}
	const auto &parsed = permissions.grants().front();
	const auto groups = Groups();
	const auto i = ranges::find(groups, parsed.capability, &Group::capability);
	if (i == end(groups)) {
		return grant;
	} else if (parsed.scope.empty() || i->some.isEmpty()) {
		return i->everything;
	}
	return i->some.arg(ScopeTitle(parsed.capability, parsed.scope));
}

} // namespace Tele::Scripting

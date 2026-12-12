#include "tele/scripting/tele_script_permissions.h"

#include "tele/tele_mtp_console_requests.h"
#include "tele/tele_tl_runtime.h"

#include <QtCore/QDir>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>

namespace Tele::Scripting {
namespace {

enum class ScopeKind : uchar {
	None,
	Method,
	Update,
	UpdateOrEvent,
	List,
	Domain,
	Path,
};

struct Definition {
	Capability capability;
	const char *name;
	ScopeKind kind;
	Tier tier;
	std::vector<std::string_view> list;
};

const auto kDefinitions = std::vector<Definition>{
	{ Capability::Call, "call", ScopeKind::Method, Tier::Dangerous },
	{
		Capability::OnUpdate,
		"onUpdate",
		ScopeKind::UpdateOrEvent,
		Tier::Caution,
	},
	{
		Capability::InterceptRpc,
		"interceptRpc",
		ScopeKind::Method,
		Tier::Dangerous,
	},
	{
		Capability::InterceptUpdate,
		"interceptUpdate",
		ScopeKind::Update,
		Tier::Dangerous,
	},
	{
		Capability::InterceptSendMessage,
		"interceptSendMessage",
		ScopeKind::None,
		Tier::Dangerous,
	},
	{
		Capability::AccountRead,
		"account.read",
		ScopeKind::List,
		Tier::Caution,
		{
			"self",
			"peers",
			"messages",
			"dialogs",
			"history",
			"draft",
			"stories",
			"gifts",
		},
	},
	{
		Capability::AccountWrite,
		"account.write",
		ScopeKind::List,
		Tier::Dangerous,
		{
			"send",
			"edit",
			"delete",
			"forward",
			"react",
			"read",
			"typing",
			"draft",
			"notify",
			"stories",
			"gifts",
			"polls",
		},
	},
	{ Capability::Fetch, "fetch", ScopeKind::Domain, Tier::Caution },
	{
		Capability::ClipboardRead,
		"clipboard.read",
		ScopeKind::None,
		Tier::Caution,
	},
	{
		Capability::ClipboardWrite,
		"clipboard.write",
		ScopeKind::None,
		Tier::Caution,
	},
	{ Capability::OpenUrl, "openUrl", ScopeKind::None, Tier::Caution },
	{ Capability::Notify, "notify", ScopeKind::None, Tier::Neutral },
	{
		Capability::InterceptLink,
		"interceptLink",
		ScopeKind::None,
		Tier::Dangerous,
	},
	{
		Capability::InterceptNotification,
		"interceptNotification",
		ScopeKind::None,
		Tier::Caution,
	},
	{ Capability::Options, "options", ScopeKind::None, Tier::Dangerous },
	{ Capability::Scripts, "scripts", ScopeKind::None, Tier::Neutral },
	{ Capability::App, "app", ScopeKind::None, Tier::Caution },
	{
		Capability::InterceptDrop,
		"interceptDrop",
		ScopeKind::None,
		Tier::Caution,
	},
	{ Capability::Calls, "calls", ScopeKind::None, Tier::Dangerous },
	{ Capability::Accounts, "accounts", ScopeKind::None, Tier::Caution },
	{ Capability::Exec, "unsafe.exec", ScopeKind::None, Tier::Dangerous },
	{ Capability::UiRead, "ui.read", ScopeKind::None, Tier::Caution },
	{ Capability::UiWrite, "ui.write", ScopeKind::None, Tier::Caution },
	{
		Capability::Display,
		"display",
		ScopeKind::List,
		Tier::Caution,
		{ "messages", "peers", "local" },
	},
	{ Capability::FsRead, "fs.read", ScopeKind::Path, Tier::Caution },
	{ Capability::FsWrite, "fs.write", ScopeKind::Path, Tier::Dangerous },
	{
		Capability::Automate,
		"unsafe.automate",
		ScopeKind::None,
		Tier::Dangerous,
	},
	{
		Capability::DisableApiFiltering,
		"unsafe.disableApiFiltering",
		ScopeKind::None,
		Tier::Dangerous,
	},
	{ Capability::AiProvide, "ai.provide", ScopeKind::None, Tier::Caution },
	{ Capability::MoneyRead, "money.read", ScopeKind::None, Tier::Dangerous },
};

const auto kTakeoverMethods = std::vector<std::string_view>{
	"account.getPasskeys",
	"account.deletePasskey",
	"account.registerPasskey",
	"account.initPasskeyRegistration",
	"account.registerDevice",
	"account.unregisterDevice",
	"account.deleteAccount",
	"account.changePhone",
	"account.getAuthorizations",
	"account.resetAuthorization",
	"account.acceptAuthorization",
	"account.verifyPhone",
	"account.verifyEmail",
	"account.resetPassword",
	"account.updatePasswordSettings",
	"messages.requestUrlAuth",
	"messages.acceptUrlAuth",
};

struct AccountMethod {
	std::string_view method;
	Capability capability;
	std::string_view scope;
};

const auto kAccountMethods = std::vector<AccountMethod>{
	{ "users.getUsers", Capability::AccountRead, "peers" },
	{ "users.getUsers", Capability::AccountRead, "self" },
	{ "users.getFullUser", Capability::AccountRead, "peers" },
	{ "users.getFullUser", Capability::AccountRead, "self" },
	{ "contacts.resolveUsername", Capability::AccountRead, "peers" },
	{ "channels.getChannels", Capability::AccountRead, "peers" },
	{ "channels.getFullChannel", Capability::AccountRead, "peers" },
	{ "messages.getChats", Capability::AccountRead, "peers" },
	{ "messages.getFullChat", Capability::AccountRead, "peers" },
	{ "messages.getMessages", Capability::AccountRead, "messages" },
	{ "channels.getMessages", Capability::AccountRead, "messages" },
	{ "messages.getHistory", Capability::AccountRead, "history" },
	{ "messages.search", Capability::AccountRead, "history" },
	{ "messages.getReplies", Capability::AccountRead, "history" },
	{ "messages.getDialogs", Capability::AccountRead, "dialogs" },
	{ "messages.getPeerDialogs", Capability::AccountRead, "dialogs" },
	{ "messages.getPinnedDialogs", Capability::AccountRead, "dialogs" },
	{ "messages.sendMessage", Capability::AccountWrite, "send" },
	{ "messages.sendMedia", Capability::AccountWrite, "send" },
	{ "messages.sendMultiMedia", Capability::AccountWrite, "send" },
	{ "messages.editMessage", Capability::AccountWrite, "edit" },
	{ "messages.deleteMessages", Capability::AccountWrite, "delete" },
	{ "channels.deleteMessages", Capability::AccountWrite, "delete" },
	{ "messages.forwardMessages", Capability::AccountWrite, "forward" },
	{ "messages.sendReaction", Capability::AccountWrite, "react" },
	{ "messages.readHistory", Capability::AccountWrite, "read" },
	{ "channels.readHistory", Capability::AccountWrite, "read" },
	{ "messages.setTyping", Capability::AccountWrite, "typing" },
	{ "messages.saveDraft", Capability::AccountWrite, "draft" },
	{ "messages.getPollResults", Capability::AccountRead, "messages" },
	{ "messages.sendVote", Capability::AccountWrite, "polls" },
	{ "messages.toggleTodoCompleted", Capability::AccountWrite, "polls" },
	{ "payments.getSavedStarGifts", Capability::AccountRead, "gifts" },
	{ "payments.getSavedStarGift", Capability::AccountRead, "gifts" },
	{ "payments.getUniqueStarGift", Capability::AccountRead, "gifts" },
	{ "payments.getStarGifts", Capability::AccountRead, "gifts" },
	{ "payments.getUniqueStarGiftValueInfo", Capability::AccountRead, "gifts" },
	{ "payments.getStarsStatus", Capability::AccountRead, "gifts" },
	{ "payments.getStarsTransactions", Capability::AccountRead, "gifts" },
	{ "payments.saveStarGift", Capability::AccountWrite, "gifts" },
	{ "payments.convertStarGift", Capability::AccountWrite, "gifts" },
	{ "payments.upgradeStarGift", Capability::AccountWrite, "gifts" },
	{ "payments.transferStarGift", Capability::AccountWrite, "gifts" },
	{ "payments.updateStarGiftPrice", Capability::AccountWrite, "gifts" },
	{ "payments.toggleStarGiftsPinnedToTop", Capability::AccountWrite, "gifts" },
	{ "stories.getPeerStories", Capability::AccountRead, "stories" },
	{ "stories.getStoriesByID", Capability::AccountRead, "stories" },
	{ "stories.getStoriesArchive", Capability::AccountRead, "stories" },
	{ "stories.getPinnedStories", Capability::AccountRead, "stories" },
	{ "stories.sendStory", Capability::AccountWrite, "stories" },
	{ "stories.editStory", Capability::AccountWrite, "stories" },
	{ "stories.deleteStories", Capability::AccountWrite, "stories" },
	{ "stories.readStories", Capability::AccountWrite, "stories" },
	{ "stories.sendReaction", Capability::AccountWrite, "stories" },
};

const auto kEvents = std::vector<std::string_view>{
	"new_message",
	"edit_message",
	"delete_message",
};

[[nodiscard]] const Definition &DefinitionOf(Capability capability) {
	const auto i = ranges::find(kDefinitions, capability, &Definition::capability);
	Assert(i != end(kDefinitions));
	return *i;
}

[[nodiscard]] bool ValidDomain(std::string_view host) {
	static const auto expression = QRegularExpression(
		u"^[A-Za-z0-9](?:[A-Za-z0-9-]*[A-Za-z0-9])?"
		"(?:\\.[A-Za-z0-9](?:[A-Za-z0-9-]*[A-Za-z0-9])?)*$"_q);
	return expression.match(QString::fromUtf8(
		host.data(),
		int(host.size()))).hasMatch();
}

[[nodiscard]] bool HostMatches(std::string_view scope, std::string_view host) {
	if (scope.empty() || scope == host) {
		return true;
	}
	return host.size() > scope.size()
		&& host.ends_with(scope)
		&& host[host.size() - scope.size() - 1] == '.';
}

[[nodiscard]] std::string_view Prefix(std::string_view pattern) {
	return IsGlob(pattern) ? pattern.substr(0, pattern.size() - 1) : pattern;
}

[[nodiscard]] bool ReadsOnly(std::string_view method) {
	static const auto verbs = std::vector<std::string_view>{
		"get",
		"search",
		"resolve",
		"check",
	};
	static const auto effects = std::vector<std::string_view>{
		"phone.getGroupCallStreamRtmpUrl",
		"messages.getMessagesViews",
		"contacts.getLocated",
		"messages.getWebPage",
		"messages.getWebPagePreview",
		"messages.getBotCallbackAnswer",
		"messages.getInlineBotResults",
	};
	const auto dot = method.find('.');
	if (IsGlob(method)
		|| dot == std::string_view::npos
		|| ranges::contains(effects, method)) {
		return false;
	}
	const auto verb = method.substr(dot + 1);
	return ranges::any_of(verbs, [&](std::string_view reading) {
		return verb.starts_with(reading);
	});
}

[[nodiscard]] bool RootFolder(const QString &folder) {
	static const auto expression = QRegularExpression(
		u"^(/|[A-Za-z]:/?|//[^/]+(/[^/]+)?/?)$"_q);
	return expression.match(folder).hasMatch();
}

[[nodiscard]] std::vector<QString> AppDataFolders() {
	const auto home = QDir::cleanPath(QDir::homePath());
	auto result = std::vector<QString>{
		home + u"/.config"_q,
		home + u"/.local/share"_q,
		home + u"/Library"_q,
		home + u"/.ssh"_q,
		home + u"/.gnupg"_q,
	};
#ifdef Q_OS_WIN
	for (const auto name : { "APPDATA", "LOCALAPPDATA" }) {
		const auto value = qEnvironmentVariable(name);
		if (!value.isEmpty()) {
			result.push_back(QDir::cleanPath(QDir::fromNativeSeparators(value)));
		}
	}
#endif // Q_OS_WIN
	return result;
}

[[nodiscard]] bool BroadFolder(std::string_view scope) {
	const auto folder = ResolveScopeFolder(scope);
	if (folder.isEmpty()
		|| RootFolder(folder)
		|| PathInside(QDir::cleanPath(QDir::homePath()), folder)) {
		return true;
	}
	return ranges::any_of(AppDataFolders(), [&](const QString &data) {
		return PathInside(folder, data) || PathInside(data, folder);
	});
}

[[nodiscard]] bool MethodMatches(
		Capability capability,
		std::string_view scope,
		std::string_view method) {
	if (scope == method) {
		return true;
	} else if (DangerousName(capability, method)) {
		return false;
	}
	return scope.empty()
		|| (IsGlob(scope) && method.starts_with(Prefix(scope)));
}

[[nodiscard]] bool Covers(const Grant &wide, const Grant &narrow) {
	if (wide.capability != narrow.capability) {
		return false;
	} else if (wide.capability == Capability::AccountWrite
		&& narrow.scope == "gifts") {
		return wide.scope == narrow.scope;
	} else if (wide.scope == narrow.scope || wide.scope.empty()) {
		return wide.scope == narrow.scope
			|| !DangerousName(narrow.capability, narrow.scope);
	}
	switch (DefinitionOf(wide.capability).kind) {
	case ScopeKind::Domain:
		return !narrow.scope.empty() && HostMatches(wide.scope, narrow.scope);
	case ScopeKind::Path:
		return !narrow.scope.empty()
			&& PathInside(
				ResolveScopeFolder(narrow.scope),
				ResolveScopeFolder(wide.scope));
	case ScopeKind::Method:
		if (narrow.scope.empty() || !IsGlob(wide.scope)) {
			return false;
		} else if (!IsGlob(narrow.scope)) {
			return MethodMatches(wide.capability, wide.scope, narrow.scope);
		}
		return Prefix(narrow.scope).starts_with(Prefix(wide.scope));
	default:
		return false;
	}
}

[[nodiscard]] std::vector<std::string> SplitScopes(std::string_view text) {
	auto result = std::vector<std::string>();
	while (!text.empty()) {
		const auto comma = text.find(',');
		auto part = text.substr(0, comma);
		while (!part.empty() && part.front() == ' ') {
			part.remove_prefix(1);
		}
		while (!part.empty() && part.back() == ' ') {
			part.remove_suffix(1);
		}
		result.emplace_back(part);
		if (comma == std::string_view::npos) {
			break;
		}
		text.remove_prefix(comma + 1);
	}
	return result;
}

} // namespace

const char *CapabilityName(Capability capability) {
	return DefinitionOf(capability).name;
}

QString GrantText(Capability capability, std::string_view scope) {
	const auto name = QString::fromLatin1(CapabilityName(capability));
	return scope.empty()
		? name
		: (name + '(' + QString::fromUtf8(scope.data(), int(scope.size())) + ')');
}

QString ResolveScopeFolder(std::string_view scope) {
	auto text = QString::fromUtf8(scope.data(), int(scope.size())).trimmed();
	text.replace('\\', '/');
	if (text.isEmpty()) {
		return QString();
	}
	const auto slash = text.indexOf('/');
	const auto head = (slash < 0) ? text : text.left(slash);
	const auto tail = (slash < 0) ? QString() : text.mid(slash);
	const auto location = [&]() -> std::optional<QStandardPaths::StandardLocation> {
		if (head == u"~"_q || head == u"home"_q) {
			return QStandardPaths::HomeLocation;
		} else if (head == u"documents"_q) {
			return QStandardPaths::DocumentsLocation;
		} else if (head == u"downloads"_q) {
			return QStandardPaths::DownloadLocation;
		} else if (head == u"desktop"_q) {
			return QStandardPaths::DesktopLocation;
		} else if (head == u"pictures"_q) {
			return QStandardPaths::PicturesLocation;
		} else if (head == u"music"_q) {
			return QStandardPaths::MusicLocation;
		} else if (head == u"videos"_q) {
			return QStandardPaths::MoviesLocation;
		} else if (head == u"temp"_q) {
			return QStandardPaths::TempLocation;
		}
		return std::nullopt;
	}();
	auto absolute = QString();
	if (location) {
		const auto root = QStandardPaths::writableLocation(*location);
		if (root.isEmpty()) {
			return QString();
		}
		absolute = root + tail;
	} else if (QDir::isAbsolutePath(text)) {
		absolute = text;
	} else {
		return QString();
	}
	auto clean = QDir::cleanPath(absolute);
	while (clean.size() > 1 && clean.endsWith('/') && !clean.endsWith(u":/"_q)) {
		clean.chop(1);
	}
	return clean;
}

bool PathInside(const QString &path, const QString &folder) {
	if (path.isEmpty() || folder.isEmpty()) {
		return false;
	}
	const auto clean = QDir::cleanPath(QString(path).replace('\\', '/'));
#ifdef Q_OS_WIN
	constexpr auto sensitivity = Qt::CaseInsensitive;
#else
	constexpr auto sensitivity = Qt::CaseSensitive;
#endif
	if (clean.compare(folder, sensitivity) == 0) {
		return true;
	}
	const auto prefix = folder.endsWith('/') ? folder : (folder + '/');
	return clean.startsWith(prefix, sensitivity);
}

Tier GrantTier(const Grant &grant) {
	switch (grant.capability) {
	case Capability::Call:
		return (grant.scope.empty()
			|| DangerousName(grant.capability, grant.scope)
			|| !ReadsOnly(grant.scope))
			? Tier::Dangerous
			: Tier::Caution;
	case Capability::FsRead:
		return BroadFolder(grant.scope) ? Tier::Dangerous : Tier::Caution;
	default:
		return DefinitionOf(grant.capability).tier;
	}
}

bool IsUpdateName(std::string_view name) {
	const auto combinator = TlRuntime::BundledSchema().constructor(name);
	return combinator
		&& (combinator->type == "Update"
			|| name == "updateShortMessage"
			|| name == "updateShortChatMessage"
			|| name == "updateShortSentMessage");
}

bool IsGlob(std::string_view pattern) {
	return !pattern.empty() && pattern.back() == '*';
}

bool DangerousName(Capability capability, std::string_view name) {
	return ((capability == Capability::Call)
			|| (capability == Capability::InterceptRpc))
		&& !name.empty()
		&& !IsGlob(name)
		&& IsDangerousMethod(name);
}

std::vector<Grant> AccountGrantsFor(std::string_view method) {
	auto result = std::vector<Grant>();
	for (const auto &entry : kAccountMethods) {
		if (entry.method == method) {
			result.push_back({
				.capability = entry.capability,
				.scope = std::string(entry.scope),
			});
		}
	}
	return result;
}

bool TakeoverMethod(std::string_view method) {
	return method.starts_with("auth.")
		|| ranges::contains(kTakeoverMethods, method);
}

Permissions Permissions::Parse(
		const QStringList &list,
		QString &error,
		QStringList *warnings) {
	auto result = Permissions();
	for (const auto &entry : list) {
		const auto text = entry.trimmed().toStdString();
		const auto open = text.find('(');
		auto name = std::string_view(text).substr(0, open);
		while (!name.empty() && name.back() == ' ') {
			name.remove_suffix(1);
		}
		const auto i = ranges::find_if(kDefinitions, [&](const Definition &d) {
			return name == d.name;
		});
		if (i == end(kDefinitions)) {
			if (warnings) {
				warnings->push_back(u"unknown grant '%1' is ignored"_q.arg(entry));
			}
			continue;
		}
		auto scopes = std::vector<std::string>();
		if (open != std::string::npos) {
			if (text.back() != ')') {
				error = u"grant '%1' is missing ')'"_q.arg(entry);
				return Permissions();
			}
			scopes = SplitScopes(std::string_view(text).substr(
				open + 1,
				text.size() - open - 2));
			if (scopes.empty()
				|| ranges::any_of(scopes, &std::string::empty)) {
				error = u"grant '%1' has an empty scope"_q.arg(entry);
				return Permissions();
			} else if (i->kind == ScopeKind::None) {
				error = u"grant '%1' takes no scopes"_q.arg(entry);
				return Permissions();
			}
		} else {
			scopes.emplace_back();
		}
		for (auto &scope : scopes) {
			if (scope == "*") {
				scope.clear();
			}
			const auto bad = [&](const QString &what) {
				error = u"grant '%1': '%2' is not %3"_q.arg(
					entry,
					QString::fromStdString(scope),
					what);
			};
			if (!scope.empty()) {
				switch (i->kind) {
				case ScopeKind::Method:
					if (!IsGlob(scope)
						&& !TlRuntime::BundledSchema().method(scope)) {
						bad(u"a method"_q);
						return Permissions();
					}
					break;
				case ScopeKind::Update:
					if (!IsUpdateName(scope)) {
						bad(u"an update"_q);
						return Permissions();
					}
					break;
				case ScopeKind::UpdateOrEvent:
					if (!IsUpdateName(scope) && !ranges::contains(kEvents, scope)) {
						bad(u"an update or new_message, edit_message, "
							"delete_message"_q);
						return Permissions();
					}
					break;
				case ScopeKind::List:
					if (!ranges::contains(i->list, scope)) {
						auto names = QStringList();
						for (const auto known : i->list) {
							names.push_back(QString::fromLatin1(
								known.data(),
								int(known.size())));
						}
						bad(u"one of "_q + names.join(u", "_q));
						return Permissions();
					}
					break;
				case ScopeKind::Domain:
					scope = QString::fromStdString(scope).toLower().toStdString();
					if (!ValidDomain(scope)) {
						bad(u"a host"_q);
						return Permissions();
					}
					break;
				case ScopeKind::Path:
					if (ResolveScopeFolder(scope).isEmpty()) {
						bad(u"a folder (an absolute path, ~ or documents, "
							"downloads, desktop, pictures, music, videos, "
							"home, temp, optionally followed by /sub)"_q);
						return Permissions();
					}
					break;
				case ScopeKind::None:
					break;
				}
			}
			auto grant = Grant{ .capability = i->capability, .scope = scope };
			if (!ranges::contains(result._grants, grant)) {
				result._grants.push_back(std::move(grant));
			}
		}
	}
	return result;
}

bool Permissions::allows(Capability capability, std::string_view name) const {
	const auto method = (capability == Capability::Call)
		|| (capability == Capability::InterceptRpc);
	if (method
		&& TakeoverMethod(name)
		&& !any(Capability::DisableApiFiltering)) {
		return false;
	}
	for (const auto &grant : _grants) {
		if (grant.capability != capability) {
			continue;
		}
		switch (DefinitionOf(capability).kind) {
		case ScopeKind::Method:
			if (MethodMatches(capability, grant.scope, name)) {
				return true;
			}
			break;
		case ScopeKind::Domain:
			if (HostMatches(grant.scope, name)) {
				return true;
			}
			break;
		case ScopeKind::Path:
			if (grant.scope.empty()
				|| PathInside(
					QString::fromUtf8(name.data(), int(name.size())),
					ResolveScopeFolder(grant.scope))) {
				return true;
			}
			break;
		default:
			if (grant.scope == name
				|| (grant.scope.empty()
					&& !(capability == Capability::AccountWrite
						&& name == "gifts"))) {
				return true;
			}
			break;
		}
	}
	return false;
}

bool Permissions::any(Capability capability) const {
	return ranges::any_of(_grants, [&](const Grant &grant) {
		return grant.capability == capability;
	});
}

bool Permissions::covers(const Permissions &other) const {
	return ranges::all_of(other._grants, [&](const Grant &narrow) {
		return ranges::any_of(_grants, [&](const Grant &wide) {
			return Covers(wide, narrow);
		});
	});
}

bool Permissions::empty() const {
	return _grants.empty();
}

QStringList Permissions::strings() const {
	auto result = QStringList();
	for (const auto &grant : _grants) {
		result.push_back(GrantText(grant.capability, grant.scope));
	}
	return result;
}

const std::vector<Grant> &Permissions::grants() const {
	return _grants;
}

} // namespace Tele::Scripting

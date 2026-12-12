#include "tele/tele_username_aliases.h"

#include "apiwrap.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "core/local_url_handlers.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "tele/tele_badges.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_menu_apply.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_entity.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_add_contact_box.h"
#include "styles/style_boxes.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"

#include <QtCore/QUrlQuery>

namespace Tele {
namespace {

constexpr auto kChannelShift = int64(1000000000000LL);
constexpr auto kMaxAliasLength = 32;

using Map = base::flat_map<QString, PeerId>;

struct State {
	State();

	Map production;
	Map test;
	rpl::event_stream<> changes;
	rpl::lifetime lifetime;
};

struct ServerAlias {
	QString alias;
	int position = -1;
};

struct ServerState {
	ServerState();

	void rebuild();

	base::flat_map<QString, QString> targets;
	base::flat_map<QString, std::vector<ServerAlias>> aliases;
	rpl::lifetime lifetime;
};

struct SearchResolves {
	base::flat_set<std::pair<uint64, QString>> requested;
	rpl::event_stream<not_null<Main::Session*>> resolved;
};

bool SkipAliases = false;

[[nodiscard]] PeerId ParseBotApiId(const QString &text) {
	auto ok = false;
	const auto id = text.toLongLong(&ok);
	if (!ok || !id) {
		return PeerId();
	} else if (id > 0) {
		return peerFromUser(UserId(uint64(id)));
	} else if (id > -kChannelShift) {
		return peerFromChat(ChatId(uint64(-id)));
	}
	return peerFromChannel(ChannelId(uint64(-id - kChannelShift)));
}

[[nodiscard]] QString BotApiId(PeerId id) {
	const auto bare = int64(id.value & PeerId::kChatTypeMask);
	return QString::number(peerIsChat(id)
		? -bare
		: peerIsChannel(id)
		? -(kChannelShift + bare)
		: bare);
}

[[nodiscard]] bool IsAliasChar(QChar ch) {
	return ch.isLetterOrNumber() || (ch == '_');
}

[[nodiscard]] bool IsValidAlias(const QString &alias) {
	if (alias.isEmpty() || alias.size() > kMaxAliasLength) {
		return false;
	}
	for (const auto ch : alias) {
		if (!IsAliasChar(ch)) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] QString NormalizeAlias(QString alias) {
	alias = alias.trimmed();
	while (alias.startsWith('@')) {
		alias = alias.mid(1);
	}
	return alias.toLower();
}

void Parse(const QString &value, Map &production, Map &test) {
	production.clear();
	test.clear();
	for (const auto &part : value.split(QChar(','), Qt::SkipEmptyParts)) {
		auto entry = part.trimmed();
		const auto isTest = entry.startsWith(u"test:"_q);
		if (isTest) {
			entry = entry.mid(5);
		}
		const auto pair = entry.split(QChar('='));
		if (pair.size() != 2) {
			continue;
		}
		const auto alias = pair[0].trimmed().toLower();
		const auto id = ParseBotApiId(pair[1].trimmed());
		if (id && IsValidAlias(alias)) {
			(isTest ? test : production)[alias] = id;
		}
	}
}

[[nodiscard]] QString Serialize(const Map &production, const Map &test) {
	auto list = QStringList();
	list.reserve(int(production.size() + test.size()));
	for (const auto &[alias, id] : production) {
		list.push_back(alias + '=' + BotApiId(id));
	}
	for (const auto &[alias, id] : test) {
		list.push_back(u"test:"_q + alias + '=' + BotApiId(id));
	}
	return list.join(QChar(','));
}

State::State() {
	UsernameAliasesValue(
	) | rpl::on_next([=](const QString &value) {
		Parse(value, production, test);
		changes.fire({});
	}, lifetime);
}

State &Get() {
	static State state;
	return state;
}

[[nodiscard]] const Map &SessionMap(not_null<Main::Session*> session) {
	auto &state = Get();
	return session->isTestMode() ? state.test : state.production;
}

void Save(not_null<Main::Session*> session, Map map) {
	auto &state = Get();
	SetUsernameAliases(session->isTestMode()
		? Serialize(state.production, map)
		: Serialize(map, state.test));
}

[[nodiscard]] PeerId AliasPeerId(
		not_null<Main::Session*> session,
		const QString &alias) {
	const auto &map = SessionMap(session);
	if (map.empty()) {
		return PeerId();
	}
	const auto i = map.find(alias.toLower());
	return (i != end(map)) ? i->second : PeerId();
}

void NotifyServerUsernames(const base::flat_set<QString> &usernames) {
	if (usernames.empty() || !Core::IsAppLaunched()) {
		return;
	}
	const auto notify = [&](not_null<PeerData*> peer) {
		for (const auto &username : peer->usernames()) {
			if (usernames.contains(username.toLower())) {
				peer->session().changes().peerUpdated(
					peer,
					Data::PeerUpdate::Flag::Usernames);
				return;
			}
		}
	};
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			session->data().enumerateUsers(notify);
			session->data().enumerateGroups(notify);
			session->data().enumerateBroadcasts(notify);
		}
	}
}

ServerState::ServerState() {
	rebuild();
	rpl::merge(
		FeedUsernamesChanges(),
		ServerUsernamesChanges()
	) | rpl::on_next([=] {
		auto usernames = base::flat_set<QString>();
		for (const auto &[username, list] : aliases) {
			usernames.emplace(username);
		}
		rebuild();
		for (const auto &[username, list] : aliases) {
			usernames.emplace(username);
		}
		NotifyServerUsernames(usernames);
	}, lifetime);
}

void ServerState::rebuild() {
	targets.clear();
	aliases.clear();
	for (const auto &entry : FeedUsernames()) {
		targets.emplace(entry.alias.toLower(), entry.username);
		aliases[entry.username.toLower()].push_back({
			.alias = entry.alias,
			.position = entry.position,
		});
	}
	for (auto &[username, list] : aliases) {
		ranges::stable_sort(list, ranges::less(), &ServerAlias::position);
	}
}

[[nodiscard]] ServerState &Server() {
	static auto state = ServerState();
	return state;
}

[[nodiscard]] bool ServerUsernamesOn(not_null<Main::Session*> session) {
	return ServerUsernames() && !session->isTestMode();
}

[[nodiscard]] QString ServerTarget(
		not_null<Main::Session*> session,
		const QString &alias) {
	if (!ServerUsernamesOn(session)) {
		return QString();
	}
	const auto &targets = Server().targets;
	const auto i = targets.find(alias.toLower());
	return (i != end(targets)) ? i->second : QString();
}

[[nodiscard]] PeerData *LoadedPeer(
		not_null<Main::Session*> session,
		PeerId id) {
	const auto peer = session->data().peerLoaded(id);
	return (peer && peer->isMinimalLoaded()) ? peer : nullptr;
}

[[nodiscard]] SearchResolves &Resolves() {
	static auto result = SearchResolves();
	return result;
}

[[nodiscard]] QString NormalizeSearchQuery(const QString &query) {
	auto result = query.trimmed();
	while (result.startsWith('@')) {
		result = result.mid(1);
	}
	result = TextUtilities::RemoveAccents(result).toLower();
	return IsValidAlias(result) ? result : QString();
}

[[nodiscard]] bool AliasMatches(const QString &alias, const QString &query) {
	return TextUtilities::RemoveAccents(alias).toLower().startsWith(query);
}

void ResolveSearchTarget(
		not_null<Main::Session*> session,
		const QString &username) {
	const auto key = std::make_pair(session->uniqueId(), username.toLower());
	if (!Resolves().requested.emplace(key).second) {
		return;
	}
	const auto weak = base::make_weak(session);
	session->api().request(MTPcontacts_ResolveUsername(
		MTP_flags(0),
		MTP_string(username),
		MTP_string()
	)).done([=](const MTPcontacts_ResolvedPeer &result) {
		const auto strong = weak.get();
		if (!strong) {
			return;
		}
		const auto &data = result.data();
		strong->data().processUsers(data.vusers());
		strong->data().processChats(data.vchats());
		Resolves().resolved.fire(not_null(strong));
	}).send();
}

[[nodiscard]] QString LinkUsername(const std::shared_ptr<ClickHandler> &link) {
	const auto url = link->url();
	if (link->getTextEntity().type == EntityType::Mention) {
		return url.startsWith('@') ? url.mid(1) : QString();
	}
	const auto local = Core::TryConvertUrlToLocal(url);
	const auto prefix = u"tg://resolve?"_q;
	if (!local.startsWith(prefix, Qt::CaseInsensitive)) {
		return QString();
	}
	return QUrlQuery(local.mid(prefix.size())).queryItemValue(u"domain"_q);
}

[[nodiscard]] QString PublicUsername(not_null<PeerData*> peer) {
	const auto &usernames = peer->usernames();
	return usernames.empty() ? peer->username() : usernames.front();
}

[[nodiscard]] bool KeepsText(EntityType type) {
	return (type == EntityType::Code)
		|| (type == EntityType::Pre)
		|| (type == EntityType::Url)
		|| (type == EntityType::CustomUrl)
		|| (type == EntityType::Email)
		|| (type == EntityType::MentionName)
		|| (type == EntityType::Hashtag)
		|| (type == EntityType::Cashtag)
		|| (type == EntityType::BotCommand)
		|| (type == EntityType::CustomEmoji);
}

[[nodiscard]] std::optional<int> ReplaceableMention(
		const EntitiesInText &entities,
		int from,
		int till) {
	auto result = -1;
	for (auto i = 0, count = int(entities.size()); i != count; ++i) {
		const auto &entity = entities[i];
		const auto start = entity.offset();
		const auto end = start + entity.length();
		if (end <= from || start >= till) {
			continue;
		} else if (KeepsText(entity.type())) {
			return std::nullopt;
		} else if (entity.type() == EntityType::Mention) {
			if (start != from || end != till) {
				return std::nullopt;
			}
			result = i;
		} else if (start > from || end < till) {
			return std::nullopt;
		}
	}
	return result;
}

void ReplaceToken(
		TextWithEntities &text,
		int from,
		int till,
		const QString &value,
		int mention,
		const QString &mentionName) {
	const auto delta = int(value.size()) - (till - from);
	text.text.replace(from, till - from, value);
	auto &entities = text.entities;
	for (auto &entity : entities) {
		const auto start = entity.offset();
		const auto length = entity.length();
		if (start >= till) {
			entity = EntityInText(
				entity.type(),
				start + delta,
				length,
				entity.data());
		} else if (start <= from && start + length >= till) {
			entity = EntityInText(
				entity.type(),
				start,
				length + delta,
				entity.data());
		}
	}
	if (mentionName.isEmpty()) {
		return;
	} else if (mention >= 0) {
		entities.erase(entities.begin() + mention);
	}
	const auto position = ranges::find_if(entities, [&](
			const EntityInText &entity) {
		return entity.offset() > from;
	});
	entities.insert(position, EntityInText(
		EntityType::MentionName,
		from,
		int(value.size()),
		mentionName));
}

[[nodiscard]] Ui::Toast::Config AliasCopiedToast() {
	return {
		.text = { Lower(u"Alias copied to clipboard."_q) },
		.iconLottie = u"toast/copy"_q,
		.iconLottieSize = st::toastLottieIconSize,
	};
}

[[nodiscard]] QString AliasDeletedText(const QString &alias) {
	return Lower(u"%1 deleted."_q).arg('@' + alias);
}

void ShowReplacedToast(
		not_null<History*> history,
		const std::vector<std::pair<QString, QString>> &replaced) {
	auto done = QStringList();
	auto skipped = QStringList();
	for (const auto &[alias, value] : replaced) {
		if (value.isEmpty()) {
			skipped.push_back('@' + alias);
		} else {
			done.push_back('@' + alias + ' ' + QChar(0x2192) + ' ' + value);
		}
	}
	auto message = done.join(u", "_q);
	if (!skipped.isEmpty()) {
		if (!message.isEmpty()) {
			message += u"; "_q;
		}
		message += Lower(u"Not replaced: %1"_q).arg(skipped.join(u", "_q));
	}
	const auto session = &history->session();
	if (const auto window = session->tryResolveWindow(history->peer)) {
		ShowTeleToast(window, message);
	}
}

void AliasBox(not_null<Ui::GenericBox*> box, not_null<PeerData*> peer) {
	const auto session = &peer->session();
	box->setTitle(rpl::single(Lower(u"Alias for %1"_q).arg(peer->name())));
	const auto wrap = box->addRow(object_ptr<Ui::RpWidget>(box));
	const auto field = Ui::CreateChild<Ui::InputField>(
		wrap,
		st::setupChannelLink,
		Ui::InputField::Mode::SingleLine,
		nullptr,
		QString());
	field->setMaxLength(kMaxAliasLength);
	const auto &font = st::setupChannelLink.style.font;
	const auto prefix = u"@"_q;
	field->setAdditionalMargins({ font->width(prefix), 0, 0, 0 });
	const auto at = Ui::CreateChild<Ui::RpWidget>(field);
	at->setAttribute(Qt::WA_TransparentForMouseEvents);
	field->sizeValue(
	) | rpl::on_next([=](QSize size) {
		const auto margins = field->fullTextMargins();
		at->setGeometry(
			margins.left() - font->width(prefix),
			0,
			font->width(prefix),
			size.height());
		at->raise();
	}, at->lifetime());
	at->paintRequest(
	) | rpl::on_next([=] {
		auto p = QPainter(at);
		const auto &st = st::setupChannelLink;
		const auto line = std::max(st.style.lineHeight, font->height);
		const auto ascent = line * 4. / 5.
			- std::max(font->fleading.toReal(), 0.);
		p.setFont(font);
		p.setPen(st.placeholderFg);
		p.drawText(
			QPointF(0., field->fullTextMargins().top() + ascent),
			prefix);
	}, at->lifetime());
	wrap->widthValue(
	) | rpl::on_next([=](int width) {
		field->resize(width, field->height());
		field->moveToLeft(0, 0, width);
	}, field->lifetime());
	field->heightValue(
	) | rpl::on_next([=](int height) {
		wrap->resize(wrap->width(), height);
	}, field->lifetime());
	box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		Lower(u"Mentions of it open this profile, only you see it."_q),
		st::boxDividerLabel));
	const auto save = [=] {
		const auto alias = NormalizeAlias(field->getLastText());
		if (!IsValidAlias(alias)) {
			field->showError();
			ShowTeleToast(box, Lower(
				u"Use 1-32 letters, digits or underscores."_q));
			return;
		}
		auto map = SessionMap(session);
		if (const auto i = map.find(alias); i != end(map)) {
			if (i->second != peer->id) {
				const auto other = session->data().peerLoaded(i->second);
				field->showError();
				ShowTeleToast(box, (other && other->isMinimalLoaded())
					? Lower(u"%1 already links to %2"_q).arg(
						'@' + alias,
						other->name())
					: Lower(u"%1 already links to another chat"_q).arg(
						'@' + alias));
				return;
			}
		} else {
			map.emplace(alias, peer->id);
			Save(session, std::move(map));
		}
		box->closeBox();
	};
	field->submits(
	) | rpl::on_next([=](Qt::KeyboardModifiers) {
		save();
	}, field->lifetime());
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	box->addButton(rpl::single(Lower(u"Add"_q)), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

} // namespace

std::vector<UsernameAlias> UsernameAliases(
		not_null<Main::Session*> session) {
	auto result = std::vector<UsernameAlias>();
	const auto &map = SessionMap(session);
	result.reserve(map.size());
	for (const auto &[alias, id] : map) {
		result.push_back({ alias, id });
	}
	return result;
}

rpl::producer<> UsernameAliasesChanges() {
	return Get().changes.events();
}

rpl::producer<QStringList> PeerAliasesValue(not_null<PeerData*> peer) {
	const auto session = &peer->session();
	const auto id = peer->id;
	return rpl::single(
		rpl::empty
	) | rpl::then(
		UsernameAliasesChanges()
	) | rpl::map([=] {
		auto list = QStringList();
		for (const auto &[alias, peerId] : SessionMap(session)) {
			if (peerId == id) {
				list.push_back('@' + alias);
			}
		}
		return list;
	});
}

rpl::producer<TextWithEntities> PeerAliasesTextValue(
		not_null<PeerData*> peer) {
	return PeerAliasesValue(peer) | rpl::map([](const QStringList &list) {
		auto result = TextWithEntities();
		for (auto i = 0; i != int(list.size()); ++i) {
			if (i) {
				result.append(u", "_q);
			}
			result.append(Ui::Text::Link(list[i], i + 1));
		}
		return result;
	});
}

void SetupPeerAliasesLabel(
		not_null<Ui::FlatLabel*> label,
		not_null<PeerData*> peer,
		not_null<Window::SessionController*> controller) {
	using Links = std::vector<std::pair<ClickHandlerPtr, QString>>;
	const auto weak = base::make_weak(controller);
	const auto session = &peer->session();
	const auto links = label->lifetime().make_state<Links>();
	const auto copy = [=](const QString &alias) {
		TextUtilities::SetClipboardText({ alias });
		if (const auto strong = weak.get()) {
			ShowCopiedToast(strong, AliasCopiedToast(), { alias });
		}
	};
	PeerAliasesValue(peer) | rpl::on_next([=](const QStringList &list) {
		links->clear();
		for (auto i = 0; i != int(list.size()); ++i) {
			const auto alias = list[i];
			const auto link = std::make_shared<LambdaClickHandler>([=] {
				copy(alias);
			});
			links->emplace_back(link, alias);
			label->setLink(i + 1, link);
		}
	}, label->lifetime());
	label->setContextMenuHook([=](
			Ui::FlatLabel::ContextMenuRequest request) {
		const auto i = ranges::find(
			*links,
			request.link,
			&Links::value_type::first);
		if (!request.selection.empty() || i == end(*links)) {
			label->fillContextMenu(request);
			return;
		}
		const auto alias = i->second;
		request.menu->addAction(Lower(u"Copy alias"_q), [=] {
			copy(alias);
		});
		request.menu->addAction(Lower(u"Delete alias"_q), [=] {
			RemoveUsernameAlias(session, alias.mid(1));
			if (const auto strong = weak.get()) {
				ShowTeleToast(strong, AliasDeletedText(alias.mid(1)));
			}
		});
	});
}

rpl::producer<int> UsernameAliasesCountValue(
		not_null<Main::Session*> session) {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		UsernameAliasesChanges()
	) | rpl::map([=] {
		return int(SessionMap(session).size());
	});
}

void RemoveUsernameAlias(
		not_null<Main::Session*> session,
		const QString &alias) {
	auto map = SessionMap(session);
	if (map.remove(alias)) {
		Save(session, std::move(map));
	}
}

void AddUsernameAliasAction(
		not_null<Window::SessionController*> controller,
		PeerData *peer,
		const Ui::Menu::MenuCallback &addAction) {
	if (!peer || !AliasMenu()) {
		return;
	}
	const auto weak = base::make_weak(controller);
	addAction(Lower(u"Add alias"_q) + QChar(0x2026), [=] {
		if (const auto strong = weak.get()) {
			strong->show(Box(AliasBox, not_null(peer)));
		}
	}, &st::menuIconUsername);
}

bool ResolveUsernameAlias(
		not_null<Window::SessionNavigation*> navigation,
		const QString &username,
		const Fn<void(not_null<PeerData*>)> &done,
		const Fn<void(QString)> &resolveReal) {
	if (SkipAliases) {
		return false;
	}
	const auto session = &navigation->session();
	const auto id = AliasPeerId(session, username);
	if (!id) {
		const auto target = ServerTarget(session, username);
		if (target.isEmpty()) {
			return false;
		}
		SkipAliases = true;
		resolveReal(target);
		SkipAliases = false;
		return true;
	} else if (const auto peer = LoadedPeer(session, id)) {
		done(peer);
	} else {
		ShowTeleToast(
			navigation,
			Lower(u"%1 links to a chat that isn't loaded yet."_q).arg(
				'@' + username.toLower()));
	}
	return true;
}

void AddOpenRealUsernameAction(
		not_null<Ui::PopupMenu*> menu,
		const std::shared_ptr<Main::SessionShow> &show,
		const std::shared_ptr<ClickHandler> &link) {
	if (!link || !show) {
		return;
	}
	const auto session = &show->session();
	const auto username = LinkUsername(link);
	if (username.isEmpty()
		|| (!AliasPeerId(session, username)
			&& ServerTarget(session, username).isEmpty())) {
		return;
	}
	const auto weak = base::make_weak(session->tryResolveWindow());
	menu->addAction(Lower(u"Open the real %1"_q).arg('@' + username), [=] {
		SkipAliases = true;
		link->onClick({
			Qt::LeftButton,
			QVariant::fromValue(ClickHandlerContext{
				.sessionWindow = weak,
			}),
		});
		SkipAliases = false;
	}, &st::menuIconUsername);
}

void AddAliasMentionActions(
		not_null<Ui::PopupMenu*> menu,
		const std::shared_ptr<Main::SessionShow> &show,
		const std::shared_ptr<ClickHandler> &link) {
	if (!link || !show || !AliasMenu()) {
		return;
	}
	const auto session = &show->session();
	const auto alias = LinkUsername(link).toLower();
	const auto id = alias.isEmpty() ? PeerId() : AliasPeerId(session, alias);
	if (!id) {
		return;
	}
	TagMenuAction(menu->addAction(Lower(u"Copy alias"_q), [=] {
		const auto text = '@' + alias;
		TextUtilities::SetClipboardText({ text });
		ShowCopiedToast(show, AliasCopiedToast(), { text });
	}, &st::menuIconCopy), u"alias_copy"_q);
	if (LoadedPeer(session, id)) {
		const auto weak = base::make_weak(session->tryResolveWindow());
		TagMenuAction(menu->addAction(Lower(u"Open profile"_q), [=] {
			const auto strong = weak.get();
			const auto peer = strong
				? LoadedPeer(&strong->session(), id)
				: nullptr;
			if (peer) {
				strong->showPeerInfo(peer);
			}
		}, &st::menuIconProfile), u"alias_open"_q);
	}
	TagMenuAction(menu->addAction(Lower(u"Delete alias"_q), [=] {
		RemoveUsernameAlias(&show->session(), alias);
		ShowTeleToast(show, AliasDeletedText(alias));
	}, &st::menuIconDelete), u"alias_delete"_q);
}

std::vector<UsernameAliasMention> UsernameAliasMentions(
		not_null<Main::Session*> session,
		const QString &filter) {
	auto result = std::vector<UsernameAliasMention>();
	if (filter.isEmpty()) {
		return result;
	}
	const auto query = filter.toLower();
	for (const auto &[alias, id] : SessionMap(session)) {
		if (alias.size() <= query.size()
			|| !TextUtilities::RemoveAccents(alias).toLower().startsWith(
				query)) {
			continue;
		}
		const auto peer = LoadedPeer(session, id);
		if (const auto user = peer ? peer->asUser() : nullptr) {
			result.push_back({ alias, not_null(user) });
		}
	}
	if (!ServerUsernamesOn(session)) {
		return result;
	}
	auto targets = base::flat_map<QString, std::vector<QString>>();
	for (const auto &[alias, username] : Server().targets) {
		if (alias.size() > query.size()
			&& alias.startsWith(query)
			&& !AliasPeerId(session, alias)) {
			targets[username.toLower()].push_back(alias);
		}
	}
	if (targets.empty()) {
		return result;
	}
	auto found = std::vector<UsernameAliasMention>();
	session->data().enumerateUsers([&](not_null<UserData*> user) {
		if (!user->isMinimalLoaded() || user->isInaccessible()) {
			return;
		}
		for (const auto &username : user->usernames()) {
			const auto i = targets.find(username.toLower());
			if (i != end(targets)) {
				for (const auto &alias : i->second) {
					found.push_back({ alias, user });
				}
				targets.erase(i);
			}
		}
	});
	ranges::sort(found, ranges::less(), &UsernameAliasMention::alias);
	result.insert(end(result), begin(found), end(found));
	return result;
}

std::vector<not_null<PeerData*>> UsernameAliasPeers(
		not_null<Main::Session*> session,
		const QString &query,
		bool resolve) {
	struct Found {
		QString alias;
		PeerData *peer = nullptr;
		bool local = false;
	};
	auto result = std::vector<not_null<PeerData*>>();
	const auto normalized = NormalizeSearchQuery(query);
	if (normalized.isEmpty()) {
		return result;
	}
	auto found = std::vector<Found>();
	for (const auto &[alias, id] : SessionMap(session)) {
		if (AliasMatches(alias, normalized)) {
			if (const auto peer = LoadedPeer(session, id)) {
				found.push_back({ alias, peer, true });
			}
		}
	}
	auto targets = base::flat_map<QString, std::vector<QString>>();
	if (ServerUsernamesOn(session)) {
		for (const auto &[alias, username] : Server().targets) {
			if (AliasMatches(alias, normalized)
				&& !AliasPeerId(session, alias)) {
				targets[username.toLower()].push_back(alias);
			}
		}
	}
	if (!targets.empty()) {
		auto missing = targets;
		const auto check = [&](not_null<PeerData*> peer) {
			if (!peer->isMinimalLoaded()) {
				return;
			}
			auto usernames = peer->usernames();
			usernames.push_back(peer->username());
			for (const auto &username : usernames) {
				const auto lower = username.toLower();
				const auto i = targets.find(lower);
				if (i == end(targets) || !missing.remove(lower)) {
					continue;
				}
				for (const auto &alias : i->second) {
					found.push_back({ alias, peer.get(), false });
				}
			}
		};
		session->data().enumerateUsers(check);
		session->data().enumerateGroups(check);
		session->data().enumerateBroadcasts(check);
		if (resolve && missing.size() == 1) {
			ResolveSearchTarget(session, missing.front().first);
		}
	}
	ranges::stable_sort(found, [&](const Found &a, const Found &b) {
		const auto aExact = (a.alias.size() == normalized.size());
		const auto bExact = (b.alias.size() == normalized.size());
		return (aExact != bExact)
			? aExact
			: (a.local != b.local)
			? a.local
			: (a.alias < b.alias);
	});
	for (const auto &entry : found) {
		const auto peer = not_null(entry.peer);
		if (!ranges::contains(result, peer)) {
			result.push_back(peer);
		}
	}
	return result;
}

rpl::producer<not_null<Main::Session*>> UsernameAliasPeersResolved() {
	return Resolves().resolved.events();
}

std::vector<QString> WithServerUsernames(
		not_null<PeerData*> peer,
		const std::vector<QString> &usernames) {
	const auto session = &peer->session();
	const auto &aliases = Server().aliases;
	if (usernames.empty()
		|| aliases.empty()
		|| !ServerUsernamesOn(session)) {
		return usernames;
	}
	auto found = std::vector<ServerAlias>();
	for (const auto &username : usernames) {
		const auto i = aliases.find(username.toLower());
		if (i != end(aliases)) {
			found.insert(end(found), begin(i->second), end(i->second));
		}
	}
	if (found.empty()) {
		return usernames;
	}
	ranges::stable_sort(found, ranges::less(), &ServerAlias::position);
	auto result = usernames;
	auto last = -1;
	for (const auto &[alias, position] : found) {
		const auto taken = ranges::any_of(result, [&](const QString &u) {
			return !u.compare(alias, Qt::CaseInsensitive);
		});
		if (taken || AliasPeerId(session, alias)) {
			continue;
		}
		const auto size = int(result.size());
		if (position < 0) {
			result.push_back(alias);
			continue;
		}
		const auto index = std::max(std::min(position, size), last + 1);
		result.insert(begin(result) + index, alias);
		last = index;
	}
	return result;
}

bool IsServerUsername(
		not_null<PeerData*> peer,
		const QString &username) {
	const auto target = ServerTarget(&peer->session(), username);
	return !target.isEmpty()
		&& !AliasPeerId(&peer->session(), username)
		&& ranges::any_of(peer->usernames(), [&](const QString &u) {
			return !u.compare(target, Qt::CaseInsensitive);
		});
}

void ReplaceUsernameAliases(
		not_null<History*> history,
		TextWithEntities &text) {
	const auto session = &history->session();
	const auto &map = SessionMap(session);
	if (map.empty()
		&& (!ServerUsernamesOn(session) || Server().targets.empty())) {
		return;
	}
	auto replaced = std::vector<std::pair<QString, QString>>();
	auto position = 0;
	while (true) {
		const auto from = int(text.text.indexOf('@', position));
		if (from < 0) {
			break;
		}
		auto till = from + 1;
		while (till < text.text.size() && IsAliasChar(text.text[till])) {
			++till;
		}
		position = till;
		const auto length = till - from - 1;
		if (!length || length > kMaxAliasLength) {
			continue;
		} else if (from > 0) {
			const auto previous = text.text.at(from - 1);
			if (previous.isLetterOrNumber()
				|| previous == '_'
				|| previous == '@') {
				continue;
			}
		}
		const auto alias = text.text.mid(from + 1, length).toLower();
		const auto i = map.find(alias);
		const auto target = (i == end(map))
			? ServerTarget(session, alias)
			: QString();
		if (i == end(map) && target.isEmpty()) {
			continue;
		}
		const auto mention = ReplaceableMention(text.entities, from, till);
		if (!mention) {
			continue;
		}
		const auto peer = (i != end(map))
			? LoadedPeer(session, i->second)
			: nullptr;
		const auto username = !target.isEmpty()
			? target
			: peer
			? PublicUsername(peer)
			: QString();
		const auto user = peer ? peer->asUser() : nullptr;
		auto value = QString();
		auto mentionName = QString();
		if (!username.isEmpty()) {
			value = '@' + username;
		} else if (user) {
			value = user->firstName.isEmpty()
				? user->name()
				: user->firstName;
			mentionName = TextUtilities::MentionNameDataFromFields({
				.selfId = session->userId().bare,
				.userId = peerToUser(user->id).bare,
				.accessHash = user->accessHash(),
			});
		}
		if (!value.isEmpty()) {
			ReplaceToken(text, from, till, value, *mention, mentionName);
			position = from + int(value.size());
		}
		if (!ranges::contains(
				replaced,
				alias,
				&std::pair<QString, QString>::first)) {
			replaced.emplace_back(alias, value);
		}
	}
	if (!replaced.empty()) {
		ShowReplacedToast(history, replaced);
	}
}

QString NormalizeUsernameAliases(const QString &value) {
	auto production = Map();
	auto test = Map();
	Parse(value, production, test);
	return Serialize(production, test);
}

QString InlineBotUsername(
		not_null<Main::Session*> session,
		const QString &username) {
	if (const auto id = AliasPeerId(session, username)) {
		const auto peer = LoadedPeer(session, id);
		const auto real = peer ? PublicUsername(peer) : QString();
		return real.isEmpty() ? username : real;
	}
	const auto target = ServerTarget(session, username);
	return target.isEmpty() ? username : target;
}

} // namespace Tele

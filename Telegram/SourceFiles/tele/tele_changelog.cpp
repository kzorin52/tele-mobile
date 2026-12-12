#include "tele/tele_changelog.h"

#include "base/weak_ptr.h"
#include "core/application.h"
#include "core/version.h"
#include "data/data_session.h"
#include "iv/iv_rich_page.h"
#include "iv/markdown/iv_markdown_prepare_serialize.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "settings/settings_tele.h"
#include "tele/tele_build.h"
#include "tele/tele_changelog_chat.h"
#include "tele/tele_changelog_history.h"
#include "tele/tele_launch_flags.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_new_settings.h"
#include "tele/tele_options.h"
#include "tele/tele_repo.h"
#include "ui/basic_click_handlers.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text.h"
#include "ui/text/text_entity.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/labels.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

namespace Tele {
namespace {

constexpr auto kTransferTimeout = 60 * 1000;
constexpr auto kMaxSize = qint64(256 * 1024);
constexpr auto kMaxItems = 100;
constexpr auto kMaxCategories = 16;
constexpr auto kMaxOptions = 16;
constexpr auto kMaxTitleLength = 64;
constexpr auto kMaxItemLength = 1024;
constexpr auto kMaxMessageLength = 4096;
constexpr auto kMaxSplitLength = 4000;
constexpr auto kTestBit = BareId(1) << 63;
constexpr auto kReleasesUrl = "https://github.com/nitreojs/tele/releases";
constexpr auto kReleasesPrefix = "https://github.com/nitreojs/tele/releases/";

struct Entry {
	QString text;
	QString where;
	std::vector<QString> options;
};

struct Group {
	QString name;
	std::vector<Entry> entries;
};

struct Notes {
	QString title;
	QString url;
	std::vector<Group> groups;
};

using Key = BareId;

enum class Missing {
	Unpublished,
	Offline,
	Local,
	Failed,
};

struct Opening {
	base::weak_ptr<Window::SessionController> controller;
	Window::SectionShow params;
};

class Changelog final : public QObject {
public:
	Changelog();

	void open(
		not_null<Window::SessionController*> controller,
		const Window::SectionShow &params);

private:
	void start();
	void activated(not_null<Main::Session*> session);
	void request(not_null<Main::Session*> session);
	void fetch();
	void fetched(const QByteArray &data);
	void fail(const QString &error, Missing missing);
	void flush();
	void post(not_null<Main::Session*> session);
	void show(
		not_null<Window::SessionController*> controller,
		const Window::SectionShow &params);

	QNetworkAccessManager _manager;
	base::flat_set<Key> _started;
	base::flat_set<not_null<Main::Account*>> _existing;
	base::flat_set<Key> _pending;
	std::vector<base::weak_ptr<Main::Session>> _waiting;
	std::vector<Opening> _opening;
	std::optional<Notes> _notes;
	bool _fetching = false;
	bool _failed = false;
	bool _posted = false;
	rpl::lifetime _lifetime;

};

QPointer<Changelog> Instance;

[[nodiscard]] QString Tag() {
	return u"v%1.%2.%3-tele.%4"_q.arg(
		QString::number(AppVersion / 1000000),
		QString::number((AppVersion / 1000) % 1000),
		QString::number(AppVersion % 1000),
		QString::number(BuildNumber()));
}

[[nodiscard]] QString Url() {
	return QString::fromLatin1(kReleasesPrefix)
		+ u"download/"_q
		+ Tag()
		+ u"/tele-changelog.json"_q;
}

[[nodiscard]] QString MissingText(Missing missing) {
	switch (missing) {
	case Missing::Unpublished:
		return u"There are no release notes for this tele version."_q;
	case Missing::Offline:
		return u"There are no release notes for this tele version: "
			"updates are off for this launch."_q;
	case Missing::Local:
		return u"There are no release notes for this tele version: "
			"it's a local build."_q;
	case Missing::Failed:
		return u"Couldn't load the release notes for this tele version, "
			"try again later."_q;
	}
	Unexpected("Missing in Tele::MissingText.");
}

void MissingBox(not_null<Ui::GenericBox*> box, Missing missing) {
	box->setTitle(rpl::single(Lower(u"What's new"_q)));
	box->addRow(object_ptr<Ui::FlatLabel>(
		box,
		Lower(MissingText(missing)),
		st::boxLabel));
	box->addButton(tr::lng_box_ok(), [=] {
		box->closeBox();
	});
	box->addButton(rpl::single(Lower(u"Full changelog"_q)), [=] {
		box->closeBox();
		UrlClickHandler::Open(QString::fromLatin1(kReleasesUrl));
	});
}

void ShowMissing(
		not_null<Window::SessionController*> controller,
		Missing missing) {
	controller->show(Box(MissingBox, missing));
}

void ShowFallback(
		not_null<Window::SessionController*> controller,
		Missing missing) {
	if (ChangelogHistory().empty()) {
		ShowMissing(controller, missing);
	} else {
		ShowWhatsNew(controller);
	}
}

[[nodiscard]] QString Category(const QJsonValue &value) {
	const auto result = value.toString().trimmed();
	return (result.size() > kMaxTitleLength) ? QString() : result;
}

[[nodiscard]] std::vector<QString> ItemOptions(const QJsonObject &item) {
	auto result = std::vector<QString>();
	const auto add = [&](const QJsonValue &value) {
		const auto option = value.toString();
		if (int(result.size()) < kMaxOptions
			&& !option.isEmpty()
			&& !ranges::contains(result, option)) {
			result.push_back(option);
		}
	};
	add(item.value(u"option"_q));
	for (const auto &value : item.value(u"options"_q).toArray()) {
		add(value);
	}
	return result.empty()
		? ChangelogItemOptions(item.value(u"url"_q).toString())
		: result;
}

[[nodiscard]] std::optional<Notes> Parse(const QByteArray &data) {
	auto error = QJsonParseError();
	const auto document = QJsonDocument::fromJson(data, &error);
	if (error.error != QJsonParseError::NoError || !document.isObject()) {
		return std::nullopt;
	}
	const auto object = document.object();
	const auto items = object.value(u"items"_q);
	if (object.value(u"tag"_q).toString() != Tag() || !items.isArray()) {
		return std::nullopt;
	}
	auto result = Notes();
	result.title = object.value(u"title"_q).toString().trimmed();
	if (result.title.isEmpty() || result.title.size() > kMaxTitleLength) {
		result.title = u"tele %1"_q.arg(BuildNumber());
	}
	result.url = object.value(u"url"_q).toString();
	if (!IsRepoUrl(result.url, u"releases/")) {
		result.url = QString::fromLatin1(kReleasesPrefix)
			+ u"tag/"_q
			+ Tag();
	}
	const auto group = [&](const QString &name) -> Group& {
		const auto i = ranges::find(result.groups, name, &Group::name);
		if (i != end(result.groups)) {
			return *i;
		}
		result.groups.push_back({ .name = name });
		return result.groups.back();
	};
	for (const auto &value : object.value(u"categories"_q).toArray()) {
		if (int(result.groups.size()) >= kMaxCategories) {
			break;
		} else if (const auto name = Category(value); !name.isEmpty()) {
			group(name);
		}
	}
	auto count = 0;
	for (const auto &value : items.toArray()) {
		const auto item = value.toObject();
		const auto text = item.value(u"text"_q).toString().trimmed();
		if (text.isEmpty()) {
			continue;
		} else if (++count > kMaxItems) {
			break;
		}
		group(Category(item.value(u"category"_q))).entries.push_back({
			.text = text.left(kMaxItemLength),
			.where = item.value(
				u"where"_q).toString().trimmed().left(kMaxItemLength),
			.options = ItemOptions(item),
		});
	}
	result.groups.erase(ranges::remove_if(result.groups, [](
			const Group &group) {
		return group.entries.empty();
	}), end(result.groups));
	return result;
}

[[nodiscard]] TextWithEntities Title(const Notes &notes) {
	return { Lower(u"%1 is here"_q).arg(LowerOnly(notes.title)) };
}

void AddButtons(ChangelogMessage &message, const Notes &notes) {
	if (!notes.url.isEmpty()) {
		message.buttons.push_back({
			.text = Lower(u"Full changelog"_q),
			.url = notes.url,
		});
	}
	if (!NewSettings().empty()) {
		message.buttons.push_back({
			.text = Lower(u"New settings"_q),
			.url = NewSettingsLink(),
		});
	}
}

void AppendUrlButton(
		TextWithEntities &text,
		const QString &label,
		const QString &url) {
	const auto data = Iv::Markdown::SerializeInlineTextObjectEntity({
		.kind = Iv::Markdown::InlineTextObjectKind::Button,
		.data = Iv::Markdown::InlineTextObjectButtonData{
			.label = { label },
			.data = url.toUtf8(),
			.type = HistoryMessageMarkupButton::Type::Url,
		},
	});
	if (data.isEmpty()) {
		text.append(Ui::Text::Link(label, url));
		return;
	}
	const auto from = int(text.text.size());
	text.append(QChar::ObjectReplacementCharacter);
	text.entities.push_back(
		EntityInText(EntityType::CustomEmoji, from, 1, data));
}

[[nodiscard]] TextWithEntities EntryText(
		const Entry &entry,
		const ::Settings::TeleWhereLink &whereLink,
		bool buttons) {
	auto result = TextWithEntities{ Lower(entry.text) };
	if (!entry.where.isEmpty()) {
		const auto where = Lower(entry.where);
		const auto link = whereLink(entry.options, entry.where);
		result.append('\n');
		if (link.isEmpty()) {
			result.append(Ui::Text::Italic(where));
		} else if (buttons) {
			AppendUrlButton(result, where, link);
		} else {
			result.append(Ui::Text::Link(Ui::Text::Italic(where), link));
		}
	}
	return result;
}

[[nodiscard]] Iv::RichPage::Block TextBlock(
		Iv::RichPage::BlockKind kind,
		TextWithEntities text,
		int headingLevel = 0) {
	auto result = Iv::RichPage::Block();
	result.kind = kind;
	result.headingLevel = headingLevel;
	result.text.text = std::move(text);
	return result;
}

[[nodiscard]] std::shared_ptr<const Iv::RichPage> RichNotes(
		not_null<Main::Session*> session,
		const Notes &notes,
		const ::Settings::TeleWhereLink &whereLink) {
	using Kind = Iv::RichPage::BlockKind;
	auto result = std::make_shared<Iv::RichPage>();
	auto &blocks = result->blocks;
	blocks.push_back(TextBlock(Kind::Heading, Title(notes), 2));
	for (const auto &group : notes.groups) {
		if (!group.name.isEmpty()) {
			blocks.push_back(TextBlock(
				Kind::Heading,
				{ Lower(group.name) },
				3));
		}
		auto list = Iv::RichPage::Block();
		list.kind = Kind::List;
		list.listKind = Iv::RichPage::ListKind::Bullet;
		list.listItems.reserve(group.entries.size());
		for (const auto &entry : group.entries) {
			auto item = Iv::RichPage::ListItem();
			item.text.text = EntryText(entry, whereLink, true);
			list.listItems.push_back(std::move(item));
		}
		blocks.push_back(std::move(list));
	}
	const auto limits = Iv::ResolveRichMessageLimits(session);
	if (Iv::ValidateRichMessage(*result, limits)) {
		return nullptr;
	}
	return result;
}

[[nodiscard]] TextWithEntities GroupText(
		const Group &group,
		const ::Settings::TeleWhereLink &whereLink) {
	auto result = TextWithEntities();
	if (!group.name.isEmpty()) {
		result.append(Ui::Text::Bold(Lower(group.name))).append('\n');
	}
	for (const auto &entry : group.entries) {
		result.append(Ui::kQBullet + ' ').append(
			EntryText(entry, whereLink, false));
		result.append('\n');
	}
	return result;
}

void AppendMessages(
		std::vector<ChangelogMessage> &messages,
		TextWithEntities text) {
	auto part = TextWithEntities();
	while (TextUtilities::CutPart(part, text, kMaxMessageLength)) {
		messages.push_back({ .text = std::move(part) });
		part = TextWithEntities();
	}
}

[[nodiscard]] std::vector<ChangelogMessage> PlainNotes(
		const Notes &notes,
		const ::Settings::TeleWhereLink &whereLink) {
	auto whole = Ui::Text::Bold(Title(notes).text);
	for (const auto &group : notes.groups) {
		whole.append('\n').append(GroupText(group, whereLink));
	}
	auto result = std::vector<ChangelogMessage>();
	if (whole.text.size() <= kMaxSplitLength) {
		AppendMessages(result, std::move(whole));
		return result;
	}
	for (auto i = 0, count = int(notes.groups.size()); i != count; ++i) {
		auto text = i
			? TextWithEntities()
			: Ui::Text::Bold(Title(notes).text).append(u"\n\n"_q);
		text.append(GroupText(notes.groups[i], whereLink));
		AppendMessages(result, std::move(text));
	}
	return result;
}

[[nodiscard]] std::vector<ChangelogMessage> Messages(
		not_null<Main::Session*> session,
		const Notes &notes) {
	const auto whereLink = ::Settings::TeleWhereLinks(session);
	auto result = std::vector<ChangelogMessage>();
	if (auto rich = RichNotes(session, notes, whereLink)) {
		result.push_back({ .rich = std::move(rich) });
	} else {
		result = PlainNotes(notes, whereLink);
	}
	if (!result.empty()) {
		AddButtons(result.back(), notes);
	}
	return result;
}

[[nodiscard]] Key SessionKey(not_null<Main::Session*> session) {
	return session->userId().bare
		| (session->isTestMode() ? kTestBit : Key());
}

[[nodiscard]] base::flat_map<Key, int> ParseAccounts(const QString &value) {
	auto result = base::flat_map<Key, int>();
	for (const auto &part : value.split(QChar(','), Qt::SkipEmptyParts)) {
		auto entry = part.trimmed();
		const auto test = entry.startsWith(u"test:"_q);
		if (test) {
			entry = entry.mid(5);
		}
		const auto pair = entry.split(QChar('='));
		if (pair.size() != 2) {
			continue;
		}
		auto idOk = false;
		auto buildOk = false;
		const auto id = pair[0].trimmed().toULongLong(&idOk);
		const auto build = pair[1].trimmed().toInt(&buildOk);
		if (idOk && buildOk && id && !(id & kTestBit) && build > 0) {
			result[id | (test ? kTestBit : Key())] = build;
		}
	}
	return result;
}

[[nodiscard]] QString SerializeAccounts(
		const base::flat_map<Key, int> &accounts) {
	auto list = QStringList();
	list.reserve(int(accounts.size()));
	for (const auto &[key, build] : accounts) {
		list.push_back(((key & kTestBit) ? u"test:"_q : QString())
			+ QString::number(key & ~kTestBit)
			+ '='
			+ QString::number(build));
	}
	return list.join(QChar(','));
}

void Store(Key key) {
	auto accounts = ParseAccounts(ChangelogAccounts());
	accounts[key] = BuildNumber();
	SetChangelogAccounts(SerializeAccounts(accounts));
}

void StoreAll() {
	auto accounts = ParseAccounts(ChangelogAccounts());
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			accounts[SessionKey(session)] = BuildNumber();
		}
	}
	SetChangelogAccounts(SerializeAccounts(accounts));
}

Changelog::Changelog()
: QObject(QCoreApplication::instance()) {
	const auto domain = &Core::App().domain();
	domain->activeValue(
	) | rpl::to_empty | rpl::filter([=] {
		return domain->started();
	}) | rpl::take(1) | rpl::on_next([=] {
		start();
	}, _lifetime);
}

void Changelog::start() {
	const auto build = BuildNumber();
	const auto show = ShowChangelog();
	const auto old = ChangelogShown();
	auto accounts = ParseAccounts(ChangelogAccounts());
	auto changed = false;
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		_existing.emplace(account.get());
		const auto session = account->maybeSession();
		if (!session) {
			continue;
		}
		const auto key = SessionKey(session);
		_started.emplace(key);
		const auto i = accounts.find(key);
		const auto stored = (i != end(accounts)) ? i->second : old;
		if (stored >= build) {
			continue;
		} else if (show) {
			_pending.emplace(key);
		} else {
			accounts[key] = build;
			changed = true;
		}
	}
	if (changed) {
		SetChangelogAccounts(SerializeAccounts(accounts));
	}
	Core::App().domain().activeSessionValue(
	) | rpl::on_next([=](Main::Session *session) {
		if (session) {
			activated(session);
		}
	}, _lifetime);
}

void Changelog::activated(not_null<Main::Session*> session) {
	const auto key = SessionKey(session);
	if (_posted) {
		_pending.remove(key);
		if (_started.emplace(key).second) {
			Store(key);
		}
		return;
	} else if (_pending.remove(key)) {
		request(session);
		return;
	} else if (!_started.emplace(key).second) {
		return;
	}
	const auto accounts = ParseAccounts(ChangelogAccounts());
	const auto i = accounts.find(key);
	const auto existed = _existing.contains(&session->account());
	const auto stored = (i != end(accounts))
		? i->second
		: existed
		? ChangelogShown()
		: BuildNumber();
	if (stored >= BuildNumber()) {
		if (i == end(accounts)) {
			Store(key);
		}
	} else if (!ShowChangelog()) {
		Store(key);
	} else {
		request(session);
	}
}

void Changelog::request(not_null<Main::Session*> session) {
	_waiting.push_back(base::make_weak(session));
	if (_notes) {
		flush();
	} else if (!_fetching && !_failed) {
		fetch();
	}
}

void Changelog::fetch() {
	if (UpdatesOffForLaunch()) {
		fail(u"off for this launch"_q, Missing::Offline);
		return;
	}
	_fetching = true;
	auto request = QNetworkRequest(QUrl(Url()));
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setTransferTimeout(std::chrono::milliseconds(kTransferTimeout));
	const auto reply = _manager.get(request);
	const auto tooLarge = std::make_shared<bool>(false);
	connect(reply, &QNetworkReply::downloadProgress, this, [=](
			qint64 ready,
			qint64 total) {
		if (ready > kMaxSize || total > kMaxSize) {
			*tooLarge = true;
			reply->abort();
		}
	});
	connect(reply, &QNetworkReply::finished, this, [=] {
		reply->deleteLater();
		const auto code = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		if (*tooLarge) {
			fail(u"response is too large"_q, Missing::Failed);
		} else if (code == 404) {
			fail(u"not published"_q, Missing::Unpublished);
		} else if (reply->error() != QNetworkReply::NoError) {
			fail(
				u"network error: %1"_q.arg(reply->errorString()),
				Missing::Failed);
		} else if (code != 200) {
			fail(
				u"unexpected http status %1"_q.arg(code),
				Missing::Failed);
		} else {
			fetched(reply->readAll());
		}
	});
}

void Changelog::fetched(const QByteArray &data) {
	_fetching = false;
	auto notes = Parse(data);
	if (!notes) {
		fail(u"malformed changelog"_q, Missing::Unpublished);
		return;
	}
	_notes = std::move(notes);
	RememberChangelogRelease(data);
	flush();
	for (const auto &opening : base::take(_opening)) {
		if (const auto controller = opening.controller.get()) {
			show(controller, opening.params);
		}
	}
}

void Changelog::fail(const QString &error, Missing missing) {
	LOG(("Tele Changelog Error: %1").arg(error));
	_fetching = false;
	_failed = true;
	_waiting.clear();
	for (const auto &opening : base::take(_opening)) {
		if (const auto controller = opening.controller.get()) {
			ShowFallback(controller, missing);
		}
	}
}

void Changelog::open(
		not_null<Window::SessionController*> controller,
		const Window::SectionShow &params) {
	if (_notes) {
		show(controller, params);
		return;
	} else if (UpdatesOffForLaunch()) {
		ShowFallback(controller, Missing::Offline);
		return;
	}
	_opening.push_back({ base::make_weak(controller), params });
	if (!_fetching) {
		fetch();
	}
}

void Changelog::show(
		not_null<Window::SessionController*> controller,
		const Window::SectionShow &params) {
	const auto session = &controller->session();
	if (!HasChangelog(session)) {
		PostChangelog(session, Messages(session, *_notes));
		Store(SessionKey(session));
	}
	if (HasChangelog(session)) {
		ShowChangelogHistory(controller, params);
	} else {
		ShowFallback(controller, Missing::Unpublished);
	}
}

void Changelog::flush() {
	for (const auto &weak : base::take(_waiting)) {
		if (const auto session = weak.get()) {
			post(session);
		}
	}
}

void Changelog::post(not_null<Main::Session*> session) {
	const auto data = &session->data();
	const auto key = SessionKey(session);
	const auto messages = Messages(session, *_notes);
	const auto add = [=] {
		if (_posted) {
			Store(key);
			return;
		} else if (!HasChangelog(session)) {
			PostChangelog(session, messages);
		}
		_posted = true;
		_pending.clear();
		StoreAll();
	};
	if (data->chatsListLoaded()) {
		add();
	} else {
		data->chatsListLoadedEvents(
		) | rpl::filter([](Data::Folder *folder) {
			return !folder;
		}) | rpl::take(1) | rpl::on_next(add, session->lifetime());
	}
}

} // namespace

void StartChangelog() {
	StartNewSettings();
	StartChangelogHistory();
	if (BuildNumber() <= 0 || Instance) {
		return;
	}
	Instance = new Changelog();
}

void OpenChangelog(
		not_null<Window::SessionController*> controller,
		const Window::SectionShow &params) {
	if (const auto instance = Instance.data()) {
		instance->open(controller, params);
	} else {
		ShowFallback(controller, Missing::Local);
	}
}

} // namespace Tele

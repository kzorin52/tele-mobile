#include "tele/tele_view_tl.h"

#include "api/api_credits.h"
#include "base/platform/base_platform_info.h"
#include "base/random.h"
#include "apiwrap.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_document.h"
#include "data/data_forum_topic.h"
#include "data/data_peer.h"
#include "data/data_saved_sublist.h"
#include "data/data_star_gift.h"
#include "data/data_story.h"
#include "data/data_user.h"
#include "data/stickers/data_stickers.h"
#include "data/stickers/data_stickers_set.h"
#include "dialogs/dialogs_key.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "mtproto/details/mtproto_dump_to_text.h"
#include "scheme-dump_to_text.h"
#include "tele/tele_launch_flags.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "tele/tele_unsorted_folder.h"
#include "tele/tele_view_tl_window.h"
#include "ui/basic_click_handlers.h"
#include "window/themes/window_theme.h"
#include "styles/style_menu_icons.h"

#include <QtCore/QDir>
#include <QtGui/QDesktopServices>

#include <zlib.h>

namespace Tele {
namespace {

constexpr auto kPackFrom = 512;
constexpr auto kDirectUrlLength = 2000;


void ViewPeerTl(
		std::shared_ptr<Main::SessionShow> show,
		not_null<PeerData*> peer) {
	if (const auto user = peer->asUser()) {
		RequestTl(show, MTPusers_GetFullUser(user->inputUser()));
	} else if (const auto chat = peer->asChat()) {
		RequestTl(show, MTPmessages_GetFullChat(chat->inputChat()));
	} else if (const auto channel = peer->asChannel()) {
		RequestTl(show, MTPchannels_GetFullChannel(channel->inputChannel()));
	}
}

void ViewTopicTl(
		std::shared_ptr<Main::SessionShow> show,
		not_null<PeerData*> peer,
		MsgId rootId) {
	RequestTl(show, MTPmessages_GetForumTopicsByID(
		peer->input(),
		MTP_vector<MTPint>(1, MTP_int(rootId))));
}

[[nodiscard]] QByteArray FindDocument(
		const QVector<MTPDocument> &list,
		DocumentId id) {
	for (const auto &document : list) {
		if (document.type() == mtpc_document
			&& document.c_document().vid().v == id) {
			return SerializeTl(document);
		}
	}
	return QByteArray();
}

void ViewDocumentTl(
		std::shared_ptr<Main::SessionShow> show,
		not_null<DocumentData*> document) {
	const auto id = document->id;
	const auto sticker = document->sticker();
	if (sticker
		&& sticker->set
		&& sticker->setType != Data::StickersType::Emoji) {
		RequestTl(show, MTPmessages_GetStickerSet(
			Data::InputStickerSet(sticker->set),
			MTP_int(0)
		), [=](const MTPmessages_StickerSet &result) {
			return result.match([&](const MTPDmessages_stickerSet &data) {
				return FindDocument(data.vdocuments().v, id);
			}, [](const MTPDmessages_stickerSetNotModified &) {
				return QByteArray();
			});
		});
	} else {
		RequestTl(show, MTPmessages_GetCustomEmojiDocuments(
			MTP_vector<MTPlong>(1, MTP_long(id))
		), [=](const MTPVector<MTPDocument> &result) {
			return FindDocument(result.v, id);
		});
	}
}

void ViewStoryTl(
		std::shared_ptr<Main::SessionShow> show,
		not_null<PeerData*> peer,
		StoryId id) {
	RequestTl(show, MTPstories_GetStoriesByID(
		peer->input(),
		MTP_vector<MTPint>(1, MTP_int(id))));
}

[[nodiscard]] QByteArray RawDeflate(const QByteArray &bytes) {
	auto stream = z_stream();
	if (deflateInit2(
			&stream,
			Z_BEST_COMPRESSION,
			Z_DEFLATED,
			-MAX_WBITS,
			9,
			Z_DEFAULT_STRATEGY) != Z_OK) {
		return QByteArray();
	}
	const auto guard = gsl::finally([&] { deflateEnd(&stream); });
	auto result = QByteArray(
		int(deflateBound(&stream, uLong(bytes.size()))),
		Qt::Uninitialized);
	stream.next_in = reinterpret_cast<Bytef*>(
		const_cast<char*>(bytes.constData()));
	stream.avail_in = uInt(bytes.size());
	stream.next_out = reinterpret_cast<Bytef*>(result.data());
	stream.avail_out = uInt(result.size());
	if (deflate(&stream, Z_FINISH) != Z_STREAM_END) {
		return QByteArray();
	}
	result.resize(int(stream.total_out));
	return result;
}

[[nodiscard]] QString WriteRedirectPage(const QString &url) {
	const auto folder = QDir(QDir::tempPath());
	for (const auto &old : folder.entryInfoList(
			{ u"tele-tl-*.html"_q },
			QDir::Files)) {
		if (old.lastModified().secsTo(QDateTime::currentDateTime()) > 60) {
			QFile::remove(old.absoluteFilePath());
		}
	}
	const auto path = folder.absoluteFilePath(u"tele-tl-%1.html"_q.arg(
		base::RandomValue<uint32>()));
	auto file = QFile(path);
	if (!file.open(QIODevice::WriteOnly)) {
		return QString();
	}
	file.write((u"<!doctype html><meta charset=\"utf-8\"><title>tele</title>"
		"<script>location.replace(\"%1\")</script>"
		"<a href=\"%1\">open</a>"_q).arg(url).toUtf8());
	return path;
}

[[nodiscard]] QString TlTitle(const QByteArray &bytes) {
	if (bytes.size() < int(sizeof(mtpPrime))) {
		return ViewTlText();
	}
	auto from = reinterpret_cast<const mtpPrime*>(bytes.constData());
	const auto end = from + 1;
	MTP::details::DumpToTextBuffer to;
	[[maybe_unused]] const auto dumped = MTP::details::DumpToTextType(
		to,
		from,
		end);
	const auto text = QLatin1String(to.p, to.size);
	const auto prefix = QLatin1String("{ ");
	if (!text.startsWith(prefix)) {
		return ViewTlText();
	}
	auto length = 0;
	for (auto i = prefix.size(); i != text.size(); ++i, ++length) {
		const auto ch = QChar(text[i]);
		if (!ch.isLetterOrNumber() && ch != '_') {
			break;
		}
	}
	return length
		? QString(text.mid(prefix.size(), length)).replace('_', '.')
		: ViewTlText();
}

} // namespace

void OpenTl(not_null<Main::Session*> session, const QByteArray &bytes) {
	const auto packed = (bytes.size() > kPackFrom)
		? RawDeflate(bytes)
		: QByteArray();
	const auto compressed = !packed.isEmpty() && packed.size() < bytes.size();
	const auto data = (compressed ? packed : bytes).toBase64(
		QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
	const auto url = u"https://schema.jppgr.am/embed#layer=%1&theme=%2%3&data=%4"_q
		.arg(int(MTP::details::kCurrentLayer))
		.arg(Window::Theme::IsNightMode() ? u"dark"_q : u"light"_q)
		.arg(compressed ? u"&z=1"_q : QString())
		.arg(QString::fromLatin1(data));
	if (!OfflineForLaunch() && ShowTlWindow(session, url, TlTitle(bytes))) {
		return;
	} else if (Platform::IsIOS() || url.size() <= kDirectUrlLength) {
		UrlClickHandler::Open(url);
	} else if (const auto page = WriteRedirectPage(url); !page.isEmpty()) {
		QDesktopServices::openUrl(QUrl::fromLocalFile(page));
	}
}

MTP::Sender &TlSender(const std::shared_ptr<Main::SessionShow> &show) {
	return show->session().api();
}

void OpenTlResult(
		const std::shared_ptr<Main::SessionShow> &show,
		const QByteArray &bytes) {
	if (bytes.isEmpty()) {
		ShowTeleToast(show, Lower(u"The server didn't return this object."_q));
	} else {
		OpenTl(&show->session(), bytes);
	}
}

void ShowTlError(
		const std::shared_ptr<Main::SessionShow> &show,
		const MTP::Error &error) {
	ShowTeleToast(show, error.type());
}

QString ViewTlText() {
	return Lower(u"View as TL"_q);
}

void ViewMessageTl(
		std::shared_ptr<Main::SessionShow> show,
		not_null<PeerData*> peer,
		MsgId id) {
	const auto extract = [=](const MTPmessages_Messages &result) {
		const auto list = result.match([](
				const MTPDmessages_messagesNotModified &) {
			return QVector<MTPMessage>();
		}, [](const auto &data) {
			return data.vmessages().v;
		});
		for (const auto &message : list) {
			if (message.type() != mtpc_messageEmpty
				&& IdFromMessage(message) == id) {
				return SerializeTl(message);
			}
		}
		return QByteArray();
	};
	const auto ids = MTP_vector<MTPInputMessage>(
		1,
		MTP_inputMessageID(MTP_int(id)));
	if (const auto channel = peer->asChannel()) {
		RequestTl(
			show,
			MTPchannels_GetMessages(channel->inputChannel(), ids),
			extract);
	} else {
		RequestTl(show, MTPmessages_GetMessages(ids), extract);
	}
}

void AddViewTlAction(
		const Ui::Menu::MenuCallback &addAction,
		std::shared_ptr<Main::SessionShow> show,
		const Dialogs::EntryState &request) {
	using Section = Dialogs::EntryState::Section;
	const auto section = request.section;
	if (!ViewAsTl()
		|| section == Section::Scheduled
		|| section == Section::Pinned
		|| section == Section::ShortcutMessages
		|| section == Section::WelcomeMessages) {
		return;
	}
	const auto &key = request.key;
	if (const auto topic = key.topic()) {
		const auto peer = topic->peer();
		const auto rootId = topic->rootId();
		addAction(ViewTlText(), [=] {
			ViewTopicTl(show, peer, rootId);
		}, &st::menuIconInfo);
	} else if (section == Section::Replies) {
		return;
	} else if (const auto sublist = key.sublist()) {
		AddViewTlAction(addAction, show, sublist->sublistPeer());
	} else if (const auto history = key.history()) {
		AddViewTlAction(addAction, show, history->peer);
	}
}

void AddViewTlAction(
		const Ui::Menu::MenuCallback &addAction,
		std::shared_ptr<Main::SessionShow> show,
		not_null<PeerData*> peer) {
	if (!ViewAsTl()) {
		return;
	}
	addAction(ViewTlText(), [=] {
		ViewPeerTl(show, peer);
	}, &st::menuIconInfo);
}

void AddViewTlAction(
		const Ui::Menu::MenuCallback &addAction,
		std::shared_ptr<Main::SessionShow> show,
		DocumentData *document) {
	if (!ViewAsTl() || !document) {
		return;
	}
	const auto strong = not_null<DocumentData*>(document);
	addAction(ViewTlText(), [=] {
		ViewDocumentTl(show, strong);
	}, &st::menuIconInfo);
}

void AddViewTlAction(
		const Ui::Menu::MenuCallback &addAction,
		std::shared_ptr<Main::SessionShow> show,
		const StickerSetIdentifier &set) {
	if (!ViewAsTl() || !set) {
		return;
	}
	addAction(ViewTlText(), [=] {
		RequestTl(show, MTPmessages_GetStickerSet(
			Data::InputStickerSet(set),
			MTP_int(0)));
	}, &st::menuIconInfo);
}

void AddViewTlAction(
		const Ui::Menu::MenuCallback &addAction,
		std::shared_ptr<Main::SessionShow> show,
		Data::Story *story,
		HistoryItem *item) {
	if (!ViewAsTl()) {
		return;
	} else if (story) {
		const auto peer = story->peer();
		const auto id = story->id();
		addAction(ViewTlText(), [=] {
			ViewStoryTl(show, peer, id);
		}, &st::mediaMenuIconInfo);
	} else if (item && item->isRegular() && IsServerMsgId(item->id)) {
		const auto peer = item->history()->peer;
		const auto id = item->id;
		addAction(ViewTlText(), [=] {
			ViewMessageTl(show, peer, id);
		}, &st::mediaMenuIconInfo);
	}
}

void AddViewTlAction(
		const Ui::Menu::MenuCallback &addAction,
		std::shared_ptr<Main::SessionShow> show,
		const std::shared_ptr<Data::UniqueGift> &unique,
		const Data::SavedStarGiftId &savedId) {
	if (!ViewAsTl()) {
		return;
	} else if (unique && !unique->slug.isEmpty()) {
		const auto slug = unique->slug;
		addAction(ViewTlText(), [=] {
			RequestTl(show, MTPpayments_GetUniqueStarGift(MTP_string(slug)));
		}, &st::menuIconInfo);
	} else if (savedId) {
		const auto input = Api::InputSavedStarGiftId(savedId);
		addAction(ViewTlText(), [=] {
			RequestTl(show, MTPpayments_GetSavedStarGift(
				MTP_vector<MTPInputSavedStarGift>(1, input)));
		}, &st::menuIconInfo);
	}
}

void AddViewFolderTlAction(
		const Ui::Menu::MenuCallback &addAction,
		std::shared_ptr<Main::SessionShow> show,
		FilterId id) {
	if (!ViewAsTl() || IsUnsortedFolder(id)) {
		return;
	}
	const auto extract = [=](const MTPmessages_DialogFilters &result) {
		for (const auto &filter : result.data().vfilters().v) {
			const auto found = filter.match([&](
					const MTPDdialogFilterDefault &) {
				return !id;
			}, [&](const auto &data) {
				return (data.vid().v == id);
			});
			if (found) {
				return SerializeTl(filter);
			}
		}
		return QByteArray();
	};
	addAction(ViewTlText(), [=] {
		RequestTl(show, MTPmessages_GetDialogFilters(), extract);
	}, &st::menuIconInfo);
}

} // namespace Tele

#include "tele/tele_peer_id.h"

#include "base/options.h"
#include "base/unixtime.h"
#include "chat_helpers/compose/compose_show.h"
#include "data/data_changes.h"
#include "data/data_chat.h"
#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_photo.h"
#include "data/data_session.h"
#include "data/data_shared_media.h"
#include "history/history_item.h"
#include "info/profile/info_profile_actions.h"
#include "lang/lang_tag.h"
#include "main/main_session.h"
#include "mtproto/mtp_instance.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "ui/image/image_location.h"
#include "ui/text/format_values.h"
#include "ui/text/text_utilities.h"
#include "ui/toast/toast.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_menu_icons.h"

namespace Tele {
namespace {

constexpr auto kLinkIndex = uint16(1);
constexpr auto kChannelShift = int64(1000000000000LL);
constexpr auto kPhotoHistoryLimit = 500;
constexpr auto kUploadDateSkip = TimeId(5 * 60);

struct PeerDcInfo {
	int dc = 0;
	bool uncertain = false;

	friend inline bool operator==(
		const PeerDcInfo &,
		const PeerDcInfo &) = default;
};

struct PhotoHistory {
	int oldest = 0;
	base::flat_set<int> dcs;
	bool complete = false;
};

class CopyClickHandler final : public ClickHandler {
public:
	CopyClickHandler(QString text, Fn<void()> copy)
	: _text(std::move(text))
	, _copy(std::move(copy)) {
	}

	void onClick(ClickContext context) const override {
		if (context.button == Qt::LeftButton) {
			_copy();
		}
	}
	QString dragText() const override {
		return _text;
	}

private:
	const QString _text;
	const Fn<void()> _copy;

};

[[nodiscard]] rpl::producer<QString> PeerIdValue(not_null<PeerData*> peer) {
	return rpl::single(
		rpl::empty
	) | rpl::then(
		PeerIdFormatChanges()
	) | rpl::map([=] {
		return FormatPeerId(peer);
	});
}

[[nodiscard]] int PeerDc(not_null<PeerData*> peer) {
	if (peer->isSelf()) {
		return peer->session().mtp().mainDcId();
	}
	const auto &data = peer->userpicLocation().file().data;
	const auto file = std::get_if<StorageFileLocation>(&data);
	return file ? file->dcId() : 0;
}

[[nodiscard]] int PhotoDc(not_null<PhotoData*> photo) {
	for (const auto size : {
		Data::PhotoSize::Large,
		Data::PhotoSize::Thumbnail,
		Data::PhotoSize::Small,
	}) {
		const auto &data = photo->location(size).file().data;
		if (const auto file = std::get_if<StorageFileLocation>(&data)) {
			if (const auto dc = file->dcId()) {
				return dc;
			}
		}
	}
	return 0;
}

[[nodiscard]] PhotoHistory ParsePhotoHistory(
		not_null<PeerData*> peer,
		const SparseIdsMergedSlice &slice) {
	auto result = PhotoHistory{ .complete = (slice.skippedAfter() == 0) };
	for (auto i = 0, count = slice.size(); i != count; ++i) {
		const auto item = peer->owner().message(slice[i]);
		const auto media = item ? item->media() : nullptr;
		const auto photo = media ? media->photo() : nullptr;
		if (const auto dc = photo ? PhotoDc(photo) : 0) {
			if (!result.oldest) {
				result.oldest = dc;
			}
			result.dcs.emplace(dc);
		}
	}
	return result;
}

[[nodiscard]] rpl::producer<std::optional<PhotoHistory>> PhotoHistoryValue(
		not_null<PeerData*> peer) {
	const auto migrated = peer->migrateFrom();
	const auto migratedPeerId = migrated ? migrated->id : PeerId();
	return SharedMediaMergedViewer(
		&peer->session(),
		SharedMediaMergedKey(
			SparseIdsMergedSlice::Key(
				peer->id,
				MsgId(),
				PeerId(),
				migratedPeerId,
				(migrated ? (MsgId(1) - ServerMaxMsgId) : MsgId(1))),
			Storage::SharedMediaType::ChatPhoto),
		0,
		kPhotoHistoryLimit
	) | rpl::map([=](
			SparseIdsMergedSlice &&slice) -> std::optional<PhotoHistory> {
		if (!slice.fullCount()) {
			return std::nullopt;
		}
		return ParsePhotoHistory(peer, slice);
	});
}

[[nodiscard]] QString DcLocation(not_null<PeerData*> peer, int dc) {
	if (peer->session().isTestMode()) {
		return QString();
	}
	switch (dc) {
	case 1:
	case 3: return u"Miami"_q;
	case 2:
	case 4: return u"Amsterdam"_q;
	case 5: return u"Singapore"_q;
	}
	return QString();
}

[[nodiscard]] QString DcText(not_null<PeerData*> peer, int dc) {
	const auto location = DcLocation(peer, dc);
	return location.isEmpty()
		? QString::number(dc)
		: u"%1, %2"_q.arg(dc).arg(Lower(location));
}

[[nodiscard]] PeerDcInfo ComputePeerDc(
		not_null<PeerData*> peer,
		const std::optional<PhotoHistory> &history) {
	const auto current = PeerDc(peer);
	if (!current || !history) {
		return { .dc = current };
	}
	if (!history->oldest) {
		return { .dc = current, .uncertain = true };
	}
	return {
		.dc = history->oldest,
		.uncertain = !history->complete
			|| (history->dcs.size() > 1)
			|| (current != history->oldest),
	};
}

[[nodiscard]] rpl::producer<PeerDcInfo> PeerDcValue(
		not_null<PeerData*> peer) {
	using History = std::optional<PhotoHistory>;
	return ShowDcValue(
	) | rpl::map([=](bool shown) -> rpl::producer<PeerDcInfo> {
		if (!shown) {
			return rpl::single(PeerDcInfo());
		}
		const auto photo = [=] {
			return peer->session().changes().peerFlagsValue(
				peer,
				Data::PeerUpdate::Flag::Photo
			) | rpl::to_empty;
		};
		return rpl::combine(
			photo(),
			photo() | rpl::map([=] {
				return !peer->isUser() && PeerDc(peer);
			}) | rpl::distinct_until_changed(
			) | rpl::map([=](bool load) -> rpl::producer<History> {
				return load
					? PhotoHistoryValue(peer)
					: rpl::single(History());
			}) | rpl::flatten_latest()
		) | rpl::map([=](rpl::empty_value, const History &history) {
			return ComputePeerDc(peer, history);
		});
	}) | rpl::flatten_latest() | rpl::distinct_until_changed();
}

[[nodiscard]] QString UncertainText() {
	return Lower(u"uncertain"_q);
}

[[nodiscard]] rpl::producer<bool> ShowPeerIdValue() {
	const auto option = &base::options::lookup<bool>(
		::Info::Profile::kOptionShowPeerIdBelowAbout);
	return rpl::single(
		rpl::empty
	) | rpl::then(
		option->changes()
	) | rpl::map([=] {
		return option->value();
	});
}

[[nodiscard]] rpl::producer<PeerDcInfo> MergedDcValue(
		not_null<PeerData*> peer) {
	return rpl::combine(
		MergeIdDcValue(),
		ShowDcValue(),
		PeerDcValue(peer)
	) | rpl::map([](bool merge, bool show, PeerDcInfo info) {
		return (merge && show) ? info : PeerDcInfo();
	}) | rpl::distinct_until_changed();
}

void CopyDc(int dc, base::weak_ptr<Window::SessionController> weak) {
	const auto text = QString::number(dc);
	TextUtilities::SetClipboardText({ text });
	if (const auto strong = weak.get()) {
		ShowCopiedToast(strong, {
			.text = { Lower(u"DC copied to clipboard."_q) },
			.iconLottie = u"toast/copy"_q,
			.iconLottieSize = st::toastLottieIconSize,
		}, { text });
	}
}

[[nodiscard]] int64 PeerIdNumber(not_null<PeerData*> peer) {
	const auto bare = int64(peer->id.value & PeerId::kChatTypeMask);
	return !BotApiPeerIds()
		? bare
		: peer->isChat()
		? -bare
		: peer->isChannel()
		? -(kChannelShift + bare)
		: bare;
}

[[nodiscard]] QString CopiedPeerId(not_null<PeerData*> peer) {
	return QString::number(PeerIdNumber(peer));
}

} // namespace

QString FormatPeerId(not_null<PeerData*> peer) {
	const auto id = PeerIdNumber(peer);
	return PeerIdsWithoutSpaces()
		? QString::number(id)
		: Lang::FormatCountDecimal(id);
}

rpl::producer<TextWithEntities> PeerIdTextValue(not_null<PeerData*> peer) {
	return rpl::combine(
		ShowPeerIdValue(),
		PeerIdValue(peer),
		MergedDcValue(peer)
	) | rpl::map([=](
			bool shown,
			const QString &id,
			PeerDcInfo info) {
		if (!shown) {
			return TextWithEntities();
		}
		return Ui::Text::Link(
			(info.dc
				? u"%1 (%2%3%4)"_q.arg(
					id,
					Lower(u"DC"_q),
					DcText(peer, info.dc),
					(info.uncertain
						? u", "_q + UncertainText()
						: QString()))
				: id),
			kLinkIndex);
	});
}

void SetupPeerIdLabel(
		not_null<Ui::FlatLabel*> label,
		not_null<PeerData*> peer,
		not_null<Window::SessionController*> controller) {
	const auto weak = base::make_weak(controller);
	const auto copy = [=] {
		const auto text = CopiedPeerId(peer);
		TextUtilities::SetClipboardText({ text });
		if (const auto strong = weak.get()) {
			ShowCopiedToast(strong, {
				.text = { Lower(u"ID copied to clipboard."_q) },
				.iconLottie = u"toast/copy"_q,
				.iconLottieSize = st::toastLottieIconSize,
			}, { text });
		}
	};
	PeerIdTextValue(peer) | rpl::on_next([=] {
		label->setLink(
			kLinkIndex,
			std::make_shared<CopyClickHandler>(CopiedPeerId(peer), copy));
	}, label->lifetime());
	const auto mergedDc = label->lifetime().make_state<int>(0);
	MergedDcValue(peer) | rpl::on_next([=](PeerDcInfo info) {
		*mergedDc = info.dc;
	}, label->lifetime());
	label->setContextMenuHook([=](
			Ui::FlatLabel::ContextMenuRequest request) {
		if (request.selection.empty()) {
			request.menu->addAction(Lower(u"Copy ID"_q), copy);
			if (*mergedDc) {
				request.menu->addAction(Lower(u"Copy DC"_q), [=] {
					CopyDc(*mergedDc, weak);
				});
			}
		} else {
			label->fillContextMenu(request);
		}
	});
}

rpl::producer<TextWithEntities> PeerDcTextValue(not_null<PeerData*> peer) {
	return rpl::combine(
		ShowDcValue(),
		MergeIdDcValue(),
		ShowPeerIdValue(),
		PeerDcValue(peer)
	) | rpl::map([=](
			bool shown,
			bool merge,
			bool idShown,
			PeerDcInfo info) {
		if (!shown || (merge && idShown) || !info.dc) {
			return TextWithEntities();
		}
		const auto text = DcText(peer, info.dc);
		return Ui::Text::Link(
			(info.uncertain
				? u"%1 (%2)"_q.arg(text, UncertainText())
				: text),
			kLinkIndex);
	});
}

void SetupPeerDcLabel(
		not_null<Ui::FlatLabel*> label,
		not_null<PeerData*> peer,
		not_null<Window::SessionController*> controller) {
	const auto weak = base::make_weak(controller);
	const auto dc = label->lifetime().make_state<int>(0);
	const auto copy = [=] {
		CopyDc(*dc, weak);
	};
	PeerDcValue(peer) | rpl::on_next([=](PeerDcInfo info) {
		*dc = info.dc;
	}, label->lifetime());
	PeerDcTextValue(peer) | rpl::on_next([=] {
		label->setLink(
			kLinkIndex,
			std::make_shared<CopyClickHandler>(
				QString::number(*dc),
				copy));
	}, label->lifetime());
	label->setContextMenuHook([=](
			Ui::FlatLabel::ContextMenuRequest request) {
		if (request.selection.empty()) {
			request.menu->addAction(Lower(u"Copy DC"_q), copy);
		} else {
			label->fillContextMenu(request);
		}
	});
}

int MediaDc(PhotoData *photo, DocumentData *document) {
	if (!ShowDc()) {
		return 0;
	} else if (document) {
		return document->videoPreloadLocation().dcId();
	}
	return photo ? PhotoDc(photo) : 0;
}

QString AppendDc(QString text, int dc, const QString &separator) {
	if (!dc) {
		return text;
	}
	const auto label = Lower(u"DC %1"_q).arg(dc);
	return text.isEmpty() ? label : (text + separator + label);
}

[[nodiscard]] uint64 SetOwnerId(uint64 setId) {
	// id = (owner & 0x7fffffff) << 32 | ~((owner >> 31) << 22 | counter),
	// sets from before the band field keep the owner in the high word.
	// see github.com/madrik1337/SPOwnerBot
	const auto high = setId >> 32;
	const auto low = setId & 0xffffffffULL;
	if (!(low >> 24)) {
		return high;
	}
	const auto band = (~low & 0xffffffffULL) >> 22;
	return high + (band << 31);
}

void AddCopySetOwnerAction(
		not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<ChatHelpers::Show> show,
		uint64 setId) {
	if (!StickerSetOwner() || !setId) {
		return;
	}
	menu->addAction(Lower(u"Copy owner ID"_q), [=] {
		const auto text = QString::number(SetOwnerId(setId));
		TextUtilities::SetClipboardText({ text });
		ShowCopiedToast(show, {
			.text = { Lower(u"Owner ID copied to clipboard."_q) },
			.iconLottie = u"toast/copy"_q,
			.iconLottieSize = st::toastLottieIconSize,
		}, { text });
	}, &st::menuIconProfile);
}

QString AppendUploadDate(
		QString text,
		const HistoryItem *item,
		PhotoData *photo,
		DocumentData *document,
		const QString &separator) {
	const auto date = !MediaUploadDate()
		? TimeId()
		: photo
		? photo->date()
		: document
		? document->date
		: TimeId();
	if (!item || !date || std::abs(date - item->date()) < kUploadDateSkip) {
		return text;
	}
	const auto label = Lower(u"uploaded %1"_q).arg(LowerOnly(
		Ui::FormatDateTime(base::unixtime::parse(date))));
	return text.isEmpty() ? label : (text + separator + label);
}

} // namespace Tele

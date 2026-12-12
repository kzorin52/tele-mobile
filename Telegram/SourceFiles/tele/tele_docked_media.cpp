#include "tele/tele_docked_media.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "base/invoke_queued.h"
#include "base/weak_ptr.h"
#include "boxes/premium_limits_box.h"
#include "boxes/premium_preview_box.h"
#include "boxes/send_gif_with_caption_box.h"
#include "boxes/send_files_box.h"
#include "chat_helpers/compose/compose_show.h"
#include "chat_helpers/message_field.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/mime_type.h"
#include "data/data_channel.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_media_types.h"
#include "data/data_user.h"
#include "main/main_app_config.h"
#include "menu/menu_send_details.h"
#include "core/file_utilities.h"
#include "data/data_chat_participant_status.h"
#include "data/data_peer.h"
#include "data/data_premium_limits.h"
#include "data/data_session.h"
#include "data/stickers/data_custom_emoji.h"
#include "data/data_thread.h"
#include "editor/photo_editor_common.h"
#include "editor/photo_editor_layer_widget.h"
#include "editor/video/video_editor_common.h"
#include "editor/video/video_editor_layer.h"
#include "ffmpeg/ffmpeg_frame_generator.h"
#include "history/view/history_view_schedule_box.h"
#include "lang/lang_keys.h"
#include "lottie/lottie_common.h"
#include "lottie/lottie_frame_generator.h"
#include "main/main_session.h"
#include "media/media_video_encode.h"
#include "media/media_video_frames.h"
#include "menu/menu_checked_action.h"
#include "menu/menu_send.h"
#include "storage/localimageloader.h"
#include "storage/storage_media_prepare.h"
#include "tele/scripting/tele_script_hooks.h"
#include "tele/tele_audio_voice.h"
#include "tele/tele_drafts_compose.h"
#include "tele/tele_gif_video.h"
#include "tele/tele_lowercase.h"
#include "tele/tele_notices.h"
#include "tele/tele_options.h"
#include "tele/tele_send_files.h"
#include "tele/tele_shortcuts.h"
#include "tele/tele_sticker_captions.h"
#include "tele/tele_translations.h"
#include "tele/tele_upload_edit.h"
#include "ui/chat/attach/attach_prepare.h"
#include "ui/chat/attach/attach_send_files_way.h"
#include "ui/effects/frame_generator.h"
#include "ui/effects/spoiler_mess.h"
#include "ui/grouped_layout.h"
#include "ui/image/image.h"
#include "ui/image/image_prepare.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/power_saving.h"
#include "ui/rp_widget.h"
#include "ui/text/format_values.h"
#include "ui/ui_utility.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/popup_menu.h"
#include "ui/widgets/fields/number_input.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/padding_wrap.h"
#include "ui/widgets/menu/menu_multiline_action.h"
#include "ui/boxes/time_picker_box.h"
#include "styles/style_media_player.h"
#include "window/window_session_controller.h"
#include "ui/widgets/tooltip.h"
#include "styles/style_basic.h"
#include "styles/style_boxes.h"
#include "styles/style_chat.h"
#include "styles/style_chat_helpers.h"
#include "styles/style_dialogs.h"
#include "styles/style_iv.h"
#include "styles/style_menu_icons.h"
#include "styles/style_widgets.h"

#include <QtCore/QDataStream>
#include <QtCore/QFileInfo>
#include <QtGui/QContextMenuEvent>
#include <QtGui/QCursor>
#include <QtGui/QPainterPath>
#include <QtWidgets/QApplication>

namespace Tele {
namespace {

constexpr auto kCopyLimit = int64(256) * 1024 * 1024;

using FileType = Ui::PreparedFile::Type;
using ImageInfo = Ui::PreparedFileInformation::Image;
using VideoInfo = Ui::PreparedFileInformation::Video;

enum class EditKind {
	None,
	Photo,
	Video,
};

struct TransferEntry {
	uint64 id = 0;
	int revision = 0;
	bool cover = false;
};

enum class Stage {
	Restored,
	Pending,
	Processing,
	Ready,
};

struct Item {
	uint64 id = 0;
	Stage stage = Stage::Ready;
	SavedDockedFile saved;
	QString coverPath;
	int revision = 0;
	int coverRevision = 0;
	bool importing = false;
	bool importFailed = false;
	bool baked = false;
	bool stale = false;
	bool coverDirty = false;
	int64 estimatedSize = 0;
	int estimateRevision = 0;
};

struct DockedSticker {
	not_null<DocumentData*> document;
	std::shared_ptr<Data::DocumentMedia> media;
	QImage image;
	uint64 id = 0;
	bool ready = false;
};

struct Tray {
	Ui::PreparedList list;
	std::vector<Item> items;
	std::optional<DockedSticker> sticker;
	Ui::SendFilesWay way;
	bool collapsed = false;
	bool exporting = false;
	bool processing = false;
	bool optionsKnown = false;
	bool groupShown = false;
	bool asFileShown = false;
	bool invert = false;
	uint64 price = 0;
	std::shared_ptr<ChatHelpers::Show> show;
	std::vector<Fn<void()>> whenReady;
};

[[nodiscard]] int Scaled(int value) {
	return style::ConvertScale(value);
}

[[nodiscard]] FileType TypeFromInt(int32 value) {
	return (value >= int32(FileType::None) && value <= int32(FileType::File))
		? FileType(value)
		: FileType::File;
}

[[nodiscard]] Ui::PreparedFile Clone(const Ui::PreparedFile &file) {
	auto result = Ui::PreparedFile(file.path);
	result.id = file.id;
	result.displayName = file.displayName;
	result.caption = file.caption;
	result.content = file.content;
	result.size = file.size;
	if (file.information) {
		result.information = std::make_unique<Ui::PreparedFileInformation>(
			*file.information);
	}
	if (file.videoCover) {
		result.videoCover = std::make_unique<Ui::PreparedFile>(
			Clone(*file.videoCover));
	}
	result.preview = file.preview;
	result.shownDimensions = file.shownDimensions;
	result.originalDimensions = file.originalDimensions;
	result.type = file.type;
	result.ttlSeconds = file.ttlSeconds;
	result.spoiler = file.spoiler;
	result.sendLargePhotos = file.sendLargePhotos;
	result.animationJob = file.animationJob;
	result.archive = file.archive;
	return result;
}

[[nodiscard]] bool Consumed(const Ui::PreparedBundle &bundle) {
	return ranges::any_of(bundle.groups, [](const Ui::PreparedGroup &group) {
		return group.list.files.empty()
			|| ranges::any_of(
				group.list.files,
				[](const Ui::PreparedFile &file) { return !file.information; });
	});
}

[[nodiscard]] std::shared_ptr<Ui::PreparedBundle> WatchBundle(
		std::shared_ptr<Ui::PreparedBundle> bundle,
		Fn<void(bool)> done) {
	return std::shared_ptr<Ui::PreparedBundle>(
		new Ui::PreparedBundle(std::move(*bundle)),
		[=](Ui::PreparedBundle *raw) {
			const auto consumed = Consumed(*raw);
			delete raw;
			done(consumed);
		});
}

[[nodiscard]] bool Prepared(const Ui::PreparedList &list) {
	return ranges::all_of(list.files, [](const Ui::PreparedFile &file) {
		return (file.information != nullptr);
	});
}

[[nodiscard]] bool Slowmode(PeerData *peer) {
	return peer && bool(DefaultLimitsForPeer(peer) & SendFilesAllow::OnlyOne);
}

[[nodiscard]] ImageInfo *LookupImage(const Ui::PreparedFile &file) {
	return file.information
		? std::get_if<ImageInfo>(&file.information->media)
		: nullptr;
}

[[nodiscard]] VideoInfo *LookupVideo(const Ui::PreparedFile &file) {
	return file.information
		? std::get_if<VideoInfo>(&file.information->media)
		: nullptr;
}

[[nodiscard]] EditKind KindOf(const Ui::PreparedFile &file, bool compress) {
	if (!compress || !file.information) {
		return EditKind::None;
	} else if (file.type == FileType::Photo && LookupImage(file)) {
		return EditKind::Photo;
	} else if (file.canEditVideo()) {
		return EditKind::Video;
	}
	return EditKind::None;
}

[[nodiscard]] QByteArray SerializeVideoModifications(
		const Ui::PreparedFile &file) {
	const auto video = LookupVideo(file);
	if (!video) {
		return QByteArray();
	}
	const auto &mods = video->modifications;
	const auto &geometry = mods.geometry;
	if (!mods.from
		&& !mods.till
		&& !mods.cover
		&& !mods.quality
		&& !mods.gif
		&& !geometry.angle
		&& !geometry.flipped
		&& geometry.crop.isEmpty()) {
		return QByteArray();
	}
	auto result = QByteArray();
	{
		QDataStream stream(&result, QIODevice::WriteOnly);
		stream.setVersion(QDataStream::Qt_5_1);
		stream
			<< qint64(mods.from)
			<< qint64(mods.till)
			<< qint64(mods.cover)
			<< qint32(mods.quality)
			<< qint32(mods.gif ? 1 : 0)
			<< qint32(geometry.angle)
			<< qint32(geometry.flipped ? 1 : 0)
			<< geometry.crop;
	}
	return result;
}

void ApplySavedVideo(
		Ui::PreparedFile &file,
		const QByteArray &serialized,
		int sideLimit) {
	const auto video = LookupVideo(file);
	if (!video || serialized.isEmpty()) {
		return;
	}
	QDataStream stream(serialized);
	stream.setVersion(QDataStream::Qt_5_1);
	auto from = qint64();
	auto till = qint64();
	auto cover = qint64();
	auto quality = qint32();
	auto gif = qint32();
	auto angle = qint32();
	auto flipped = qint32();
	auto crop = QRect();
	stream
		>> from
		>> till
		>> cover
		>> quality
		>> gif
		>> angle
		>> flipped
		>> crop;
	if (stream.status() != QDataStream::Ok) {
		return;
	}
	auto &mods = video->modifications;
	mods.from = from;
	mods.till = till;
	mods.cover = cover;
	mods.quality = quality;
	mods.gif = (gif != 0);
	mods.geometry.angle = angle;
	mods.geometry.flipped = (flipped != 0);
	mods.geometry.crop = crop;
	if (cover) {
		auto frame = Media::Video::ExtractFrame(
			file.path,
			file.content,
			cover,
			video->thumbnail.size());
		if (!frame.isNull()) {
			video->thumbnail = std::move(frame);
		}
	}
	Storage::UpdateVideoDetails(file, st::sendMediaPreviewSize, sideLimit);
}

void AttachSavedCover(
		Ui::PreparedFile &file,
		const QString &path,
		int sideLimit) {
	if (path.isEmpty() || !LookupVideo(file)) {
		return;
	}
	auto cover = std::make_unique<Ui::PreparedFile>(path);
	cover->size = QFileInfo(path).size();
	Storage::PrepareDetails(*cover, st::sendMediaPreviewSize, sideLimit);
	if (LookupImage(*cover)) {
		file.videoCover = std::move(cover);
	}
}

[[nodiscard]] QString BakedName(const Ui::PreparedFile &file) {
	const auto base = QFileInfo(!file.displayName.isEmpty()
		? file.displayName
		: file.path).completeBaseName();
	return (base.isEmpty() ? u"image"_q : base) + u".png"_q;
}

[[nodiscard]] std::optional<DraftFileSource> BakedSource(
		const Ui::PreparedFile &file,
		const QString &name) {
	const auto image = LookupImage(file);
	if (!image || image->data.isNull()) {
		return std::nullopt;
	}
	auto baked = image->modifications
		? Editor::ImageModified(image->data, image->modifications)
		: image->data;
	if (baked.isNull()) {
		return std::nullopt;
	}
	return DraftFileSource{
		.image = baked,
		.name = name,
		.thumbnail = file.preview.isNull() ? baked : file.preview,
		.spoiler = file.spoiler,
	};
}

[[nodiscard]] Ui::PreparedFile Placeholder(const SavedDockedFile &saved) {
	auto result = Ui::PreparedFile(QString());
	result.displayName = saved.file.name;
	result.size = saved.file.size;
	result.type = TypeFromInt(saved.type);
	result.spoiler = saved.file.spoiler;
	result.caption = saved.file.caption;
	result.ttlSeconds = saved.file.ttl;
	if (!saved.file.thumbnail.isEmpty()) {
		result.preview = QImage::fromData(saved.file.thumbnail);
	}
	return result;
}

[[nodiscard]] Ui::PreparedFile PendingPlaceholder(
		const Ui::PreparedFile &file) {
	auto result = Ui::PreparedFile(file.path);
	result.displayName = file.displayName;
	result.size = file.size;
	result.type = file.type;
	result.spoiler = file.spoiler;
	result.caption = file.caption;
	result.ttlSeconds = file.ttlSeconds;
	result.preview = file.preview;
	return result;
}

[[nodiscard]] bool CanSpoiler(const Ui::PreparedFile &file, bool compress) {
	return compress
		&& (file.type == FileType::Photo || file.type == FileType::Video);
}

[[nodiscard]] QString CountText(
		int count,
		const QString &one,
		const QString &other) {
	return Lower(Plural(one, other, count)).arg(count);
}

[[nodiscard]] bool StickerFile(const Ui::PreparedFile &file, bool compress) {
	if (!file.information) {
		return false;
	}
	using Video = Ui::PreparedFileInformation::Video;
	const auto &mime = file.information->filemime;
	if (const auto video = std::get_if<Video>(&file.information->media)) {
		return video->isWebmSticker && (mime == u"video/webm"_q);
	}
	return Core::IsMimeStickerAnimated(mime)
		|| (Core::IsMimeSticker(mime)
			&& !(compress && file.type == FileType::Photo));
}

[[nodiscard]] QString TitleText(const Tray &tray) {
	const auto compress = tray.way.sendImagesAsPhotos();
	const auto gif = tray.sticker && tray.sticker->document->isGifv();
	auto stickers = (tray.sticker && !gif) ? 1 : 0;
	auto photos = 0;
	auto videos = 0;
	auto files = 0;
	for (const auto &file : tray.list.files) {
		if (StickerFile(file, compress)) {
			++stickers;
		} else if (file.type == FileType::Photo) {
			++photos;
		} else if (file.type == FileType::Video) {
			++videos;
		} else {
			++files;
		}
	}
	auto parts = QStringList();
	if (gif) {
		parts.push_back(Lower(u"1 GIF"_q));
	}
	if (stickers) {
		parts.push_back(
			CountText(stickers, u"%1 sticker"_q, u"%1 stickers"_q));
	}
	if (photos) {
		parts.push_back(CountText(photos, u"%1 photo"_q, u"%1 photos"_q));
	}
	if (videos) {
		parts.push_back(CountText(videos, u"%1 video"_q, u"%1 videos"_q));
	}
	if (files) {
		parts.push_back(CountText(files, u"%1 file"_q, u"%1 files"_q));
	}
	return parts.join(u", "_q);
}

[[nodiscard]] QImage PreviewImage(const Ui::PreparedFile &file) {
	if (!file.preview.isNull()) {
		return file.preview;
	} else if (file.information) {
		using Image = Ui::PreparedFileInformation::Image;
		using Video = Ui::PreparedFileInformation::Video;
		if (const auto image = std::get_if<Image>(&file.information->media)) {
			return image->data;
		} else if (const auto video = std::get_if<Video>(
				&file.information->media)) {
			return video->thumbnail;
		}
	}
	return QImage();
}

[[nodiscard]] bool Empty(const Tray &tray) {
	return tray.items.empty() && !tray.sticker;
}

[[nodiscard]] QImage StickerFrame(
		not_null<DocumentData*> document,
		not_null<Data::DocumentMedia*> media) {
	const auto sticker = document->sticker();
	if (!sticker || !media->loaded()) {
		return QImage();
	}
	const auto bytes = Lottie::ReadContent(
		media->bytes(),
		document->filepath());
	if (bytes.isEmpty()) {
		return QImage();
	}
	auto generator = std::unique_ptr<Ui::FrameGenerator>();
	switch (sticker->type) {
	case StickerType::Tgs:
		generator = std::make_unique<Lottie::FrameGenerator>(bytes);
		break;
	case StickerType::Webm:
		generator = std::make_unique<FFmpeg::FrameGenerator>(bytes);
		break;
	case StickerType::Webp:
		generator = std::make_unique<Ui::ImageFrameGenerator>(bytes);
		break;
	}
	if (!generator) {
		return QImage();
	}
	const auto side = Scaled(72) * style::DevicePixelRatio();
	return generator->renderNext(
		QImage(),
		QSize(side, side),
		Qt::KeepAspectRatio).image;
}

bool RefreshSticker(Tray &tray) {
	if (!tray.sticker || tray.sticker->ready) {
		return false;
	}
	auto &sticker = *tray.sticker;
	auto frame = StickerFrame(sticker.document, sticker.media.get());
	if (!frame.isNull()) {
		sticker.image = std::move(frame);
		sticker.ready = true;
		return true;
	} else if (!sticker.image.isNull()) {
		return false;
	} else if (const auto thumbnail = sticker.media->thumbnail()) {
		sticker.image = thumbnail->original();
		sticker.ready = !sticker.document->sticker();
		return !sticker.image.isNull();
	}
	return false;
}

class DockedStore final : public base::has_weak_ptr {
public:
	explicit DockedStore(not_null<Main::Session*> session);

	[[nodiscard]] const Tray *find(DockedKey key) const;
	[[nodiscard]] rpl::producer<DockedKey> changes() const;
	[[nodiscard]] bool ready(DockedKey key) const;

	void add(
		DockedKey key,
		std::shared_ptr<ChatHelpers::Show> show,
		Ui::PreparedList &&list);
	void addSticker(
		DockedKey key,
		std::shared_ptr<ChatHelpers::Show> show,
		not_null<DocumentData*> document);
	void removeSticker(DockedKey key);
	[[nodiscard]] DocumentData *sticker(DockedKey key) const;
	[[nodiscard]] bool hasItems(DockedKey key) const;
	void remove(DockedKey key, uint64 id);
	void move(DockedKey key, int from, int to);
	void toggleSpoiler(DockedKey key, uint64 id);
	void toggleGroup(DockedKey key);
	void toggleAsFile(DockedKey key, std::shared_ptr<ChatHelpers::Show> show);
	void toggleCollapsed(DockedKey key);
	void clear(DockedKey key);
	[[nodiscard]] std::vector<uint64> ids(DockedKey key) const;
	void sent(DockedKey key, const std::vector<uint64> &ids);
	[[nodiscard]] const Data::Draft *listDraft(DockedKey key) const;
	[[nodiscard]] const Ui::PreparedFile *file(DockedKey key, uint64 id) const;
	[[nodiscard]] EditKind editKind(DockedKey key, uint64 id) const;
	[[nodiscard]] bool canEditCover(DockedKey key, uint64 id) const;
	[[nodiscard]] bool compressed(DockedKey key) const;
	[[nodiscard]] bool album(DockedKey key) const;
	[[nodiscard]] std::unique_ptr<Ui::PreparedFile> copy(
		DockedKey key,
		uint64 id) const;
	void applyEdited(
		DockedKey key,
		uint64 id,
		Ui::PreparedFile &&file,
		bool photo);
	void estimateSize(DockedKey key, uint64 id);
	void setCover(
		DockedKey key,
		uint64 id,
		std::unique_ptr<Ui::PreparedFile> cover);
	void clearCover(DockedKey key, uint64 id);
	[[nodiscard]] std::optional<TextWithTags> caption(
		DockedKey key,
		uint64 id) const;
	void setCaption(DockedKey key, uint64 id, TextWithTags caption);
	[[nodiscard]] uint64 firstId(DockedKey key) const;
	[[nodiscard]] bool hasSpoilerMenu(DockedKey key) const;
	[[nodiscard]] bool allSpoilers(DockedKey key) const;
	void setAllSpoilers(DockedKey key, bool enabled);
	[[nodiscard]] bool canMoveCaption(DockedKey key) const;
	[[nodiscard]] bool invert(DockedKey key) const;
	void setInvert(DockedKey key, bool invert);
	[[nodiscard]] bool hasLargePhotosOption(DockedKey key) const;
	[[nodiscard]] bool largePhotos(DockedKey key) const;
	void setLargePhotos(DockedKey key, bool enabled);
	[[nodiscard]] bool canChangePrice(DockedKey key) const;
	[[nodiscard]] uint64 price(DockedKey key) const;
	void setPrice(DockedKey key, uint64 price);
	[[nodiscard]] bool hasTtl(DockedKey key) const;
	[[nodiscard]] bool canSetTtl(DockedKey key, uint64 id) const;
	void setTtl(DockedKey key, uint64 id, crl::time ttl);
	[[nodiscard]] bool canRename(DockedKey key, uint64 id) const;
	void rename(DockedKey key, uint64 id, QString name);
	void replace(DockedKey key, uint64 id, Ui::PreparedList &&list);
	[[nodiscard]] int captionOverflow(DockedKey key) const;
	void toggleGif(
		DockedKey key,
		uint64 id,
		std::shared_ptr<ChatHelpers::Show> show);
	void attachShow(
		DockedKey key,
		std::shared_ptr<ChatHelpers::Show> show);
	void materialize(DockedKey key);
	void whenReady(DockedKey key, Fn<void()> callback);
	bool loadDraft(const SavedDraft &draft);
	bool restoreDraft(const SavedDraft &draft);
	void discard(DockedKey key);
	void setAfterSend(DockedKey key, Fn<void()> callback);
	[[nodiscard]] Fn<void()> takeAfterSend(DockedKey key);
	[[nodiscard]] std::optional<DockedDraftMedia> draftMedia(
		DockedKey key) const;
	[[nodiscard]] std::shared_ptr<Ui::PreparedBundle> prepareBundle(
		DockedKey key,
		std::shared_ptr<ChatHelpers::Show> show,
		TextWithTags caption) const;

private:
	[[nodiscard]] Tray *lookup(DockedKey key);
	[[nodiscard]] std::pair<DockedKey, Tray*> locate(
		uint64 id,
		DockedKey fallback);
	void reconcileDrafting();
	void beginDraft(DraftsThread thread, uint64 id);
	void endDraft(DraftsThread thread);
	void dropTray(DockedKey key);
	void appendSaved(Tray &tray, const std::vector<SavedDraftFile> &files);
	void moveTray(DockedKey from, DockedKey to);
	[[nodiscard]] PeerData *peer(DockedKey key) const;
	[[nodiscard]] static int IndexOf(const Tray &tray, uint64 id);
	[[nodiscard]] int readyIndex(DockedKey key, uint64 id) const;
	[[nodiscard]] bool validate(
		DockedKey key,
		Tray &tray,
		int index,
		bool silent) const;
	[[nodiscard]] bool fits(
		DockedKey key,
		const Tray &tray,
		const Ui::PreparedList &added,
		Ui::SendFilesWay way) const;
	static void RemoveIndex(Tray &tray, int index);
	void refreshPrepared(DockedKey key, Tray &tray) const;
	void startPending(Tray &tray, int index, const QString &path);
	void exported(
		DockedKey fallback,
		std::vector<TransferEntry> entries,
		QStringList paths);
	void processNext(DockedKey key);
	void processed(
		DockedKey fallback,
		uint64 id,
		Ui::PreparedFile &&file);
	void importItems(DockedKey key);
	void imported(
		DockedKey fallback,
		std::vector<TransferEntry> entries,
		std::optional<std::vector<SavedDraftFile>> files);
	void finish(DockedKey key);
	void persist(DockedKey key);
	void notify(DockedKey key);
	bool refreshListDraft(DockedKey key);
	void repaintListRow(DockedKey key);
	void refreshStickers();

	const not_null<Main::Session*> _session;
	std::map<DockedKey, Tray> _trays;
	base::flat_map<DockedKey, std::unique_ptr<Data::Draft>> _listDrafts;
	base::flat_map<DraftsThread, uint64> _drafting;
	base::flat_map<DockedKey, Fn<void()>> _afterSend;
	uint64 _autoId = 0;
	rpl::event_stream<DockedKey> _changes;
	rpl::lifetime _lifetime;

};

DockedStore::DockedStore(not_null<Main::Session*> session)
: _session(session) {
	for (const auto &[key, docked] : Drafts(session).docked()) {
		auto &tray = _trays[key];
		tray.way = Ui::SendFilesWay::FromSerialized(
			docked.way
		).value_or(DefaultSendFilesWay());
		tray.collapsed = docked.collapsed;
		tray.invert = docked.invert;
		tray.price = uint64(std::max(docked.price, int64()));
		for (const auto &entry : docked.files) {
			tray.list.files.push_back(Placeholder(entry));
			tray.items.push_back({
				.id = ++_autoId,
				.stage = Stage::Restored,
				.saved = entry,
			});
		}
		refreshListDraft(key);
	}
	DockedAttachmentsChanges(
	) | rpl::on_next([=] {
		for (const auto &[key, draft] : _listDrafts) {
			repaintListRow(key);
		}
	}, _lifetime);
	Drafts(session).editingChanges(
	) | rpl::on_next([=] {
		reconcileDrafting();
	}, _lifetime);
	session->downloaderTaskFinished(
	) | rpl::on_next([=] {
		refreshStickers();
	}, _lifetime);
	FollowLocalEditDrafts(session, _lifetime);
	crl::on_main(this, [=] {
		reconcileDrafting();
	});
}

std::pair<DockedKey, Tray*> DockedStore::locate(
		uint64 id,
		DockedKey fallback) {
	for (auto &[key, tray] : _trays) {
		if (IndexOf(tray, id) >= 0) {
			return { key, &tray };
		}
	}
	return { fallback, lookup(fallback) };
}

void DockedStore::moveTray(DockedKey from, DockedKey to) {
	_trays.erase(to);
	const auto i = _trays.find(from);
	if (i != end(_trays)) {
		auto tray = std::move(i->second);
		_trays.erase(i);
		_trays.emplace(to, std::move(tray));
	}
	persist(from);
	persist(to);
}

void DockedStore::dropTray(DockedKey key) {
	_afterSend.remove(key);
	if (_trays.erase(key)) {
		persist(key);
		notify(key);
	}
}

void DockedStore::beginDraft(DraftsThread thread, uint64 id) {
	const auto key = DockedKey{ .thread = thread };
	const auto stash = DockedKey{ .thread = thread, .stashed = true };
	_drafting[thread] = id;
	if (_trays.contains(key) && !_trays.contains(stash)) {
		moveTray(key, stash);
	}
	notify(key);
	notify(stash);
}

void DockedStore::endDraft(DraftsThread thread) {
	const auto key = DockedKey{ .thread = thread };
	const auto stash = DockedKey{ .thread = thread, .stashed = true };
	_drafting.remove(thread);
	_afterSend.remove(key);
	moveTray(stash, key);
	notify(key);
	notify(stash);
}

void DockedStore::reconcileDrafting() {
	const auto now = Drafts(_session).editingList();
	const auto editingId = [&](DraftsThread thread) {
		for (const auto &[editing, id] : now) {
			if (editing == thread) {
				return id;
			}
		}
		return uint64();
	};
	const auto was = _drafting;
	for (const auto &[thread, id] : was) {
		const auto current = editingId(thread);
		if (!current) {
			endDraft(thread);
		} else if (current != id) {
			_drafting[thread] = current;
			dropTray({ .thread = thread });
		}
	}
	auto stale = std::vector<DraftsThread>();
	for (const auto &[key, tray] : _trays) {
		if (key.stashed && !_drafting.contains(key.thread)) {
			stale.push_back(key.thread);
		}
	}
	for (const auto thread : stale) {
		endDraft(thread);
	}
	for (const auto &[thread, id] : now) {
		if (!_drafting.contains(thread)) {
			beginDraft(thread, id);
		}
	}
}

void DockedStore::appendSaved(
		Tray &tray,
		const std::vector<SavedDraftFile> &files) {
	auto &store = Drafts(_session);
	for (const auto &file : files) {
		if (store.fileMissing(file)) {
			continue;
		}
		const auto saved = SavedDockedFile{
			.file = file,
			.type = (file.type
				? file.type
				: int32(file.thumbnail.isEmpty()
					? FileType::File
					: FileType::Photo)),
			.cover = SavedDraftFile{
				.name = u"cover.png"_q,
				.stored = file.cover,
			},
			.modifications = file.modifications,
		};
		tray.list.files.push_back(Placeholder(saved));
		tray.items.push_back({
			.id = ++_autoId,
			.stage = Stage::Restored,
			.saved = saved,
		});
	}
}

bool DockedStore::restoreDraft(const SavedDraft &draft) {
	if (!ResolveDraftsThread(_session, draft.thread)) {
		return false;
	}
	const auto key = DockedKey{ .thread = draft.thread };
	auto &tray = _trays[key];
	if (tray.items.empty()) {
		tray.way = Ui::SendFilesWay::FromSerialized(
			draft.filesWay
		).value_or(DefaultSendFilesWay());
		tray.price = draft.price;
		tray.invert = draft.invertCaption;
	}
	tray.collapsed = false;
	appendSaved(tray, draft.files);
	if (Empty(tray)) {
		_trays.erase(key);
		return false;
	}
	persist(key);
	notify(key);
	return true;
}

void DockedStore::discard(DockedKey key) {
	const auto tray = find(key);
	if (!tray) {
		return;
	}
	const auto editor = !key.scheduled && _drafting.contains(key.thread);
	const auto show = tray->show;
	auto media = (editor || key.stashed || !show)
		? std::optional<DockedDraftMedia>()
		: draftMedia(key);
	if (media && !media->sources.empty()) {
		ImportMediaDraft(show, std::move(media->sources), {
			.thread = key.thread,
			.reply = NormalizeDraftReply(FullReplyTo(), key.thread),
			.way = media->way,
			.price = media->price,
			.invert = media->invert,
			.toast = false,
			.discarded = true,
		});
		ShowTeleToast(
			show,
			Lower(u"Files moved to recently discarded drafts."_q));
	}
	clear(key);
}

bool DockedStore::loadDraft(const SavedDraft &draft) {
	reconcileDrafting();
	const auto i = _drafting.find(draft.thread);
	if (i == end(_drafting) || i->second != draft.id) {
		return false;
	}
	const auto key = DockedKey{ .thread = draft.thread };
	auto tray = Tray();
	tray.way = Ui::SendFilesWay::FromSerialized(
		draft.filesWay
	).value_or(DefaultSendFilesWay());
	tray.invert = draft.invertCaption;
	tray.price = draft.price;
	appendSaved(tray, draft.files);
	_afterSend.remove(key);
	_trays.erase(key);
	if (!tray.items.empty()) {
		_trays.emplace(key, std::move(tray));
	}
	persist(key);
	notify(key);
	return true;
}

void DockedStore::setAfterSend(DockedKey key, Fn<void()> callback) {
	_afterSend[key] = std::move(callback);
}

Fn<void()> DockedStore::takeAfterSend(DockedKey key) {
	const auto i = _afterSend.find(key);
	if (i == end(_afterSend)) {
		return nullptr;
	}
	auto result = std::move(i->second);
	_afterSend.erase(i);
	return result;
}

std::optional<DockedDraftMedia> DockedStore::draftMedia(
		DockedKey key) const {
	const auto tray = find(key);
	if (!tray || tray->items.empty()) {
		return std::nullopt;
	}
	auto &store = Drafts(_session);
	const auto compress = tray->way.sendImagesAsPhotos();
	auto result = DockedDraftMedia{
		.way = tray->way.serialize(),
		.price = tray->price,
		.invert = tray->invert,
	};
	for (auto i = 0; i != int(tray->items.size()); ++i) {
		const auto &item = tray->items[i];
		const auto &file = tray->list.files[i];
		auto thumbnail = PreviewImage(file);
		if (thumbnail.isNull() && !item.saved.file.thumbnail.isEmpty()) {
			thumbnail = QImage::fromData(item.saved.file.thumbnail);
		}
		auto source = std::optional<DraftFileSource>();
		if (!item.stale && !item.saved.file.stored.isEmpty()) {
			source = DraftFileSource{
				.path = item.saved.path,
				.name = item.saved.file.name,
				.reuse = item.saved.file.stored,
				.size = item.saved.file.size,
				.thumbnail = thumbnail,
			};
		} else if (item.baked && LookupImage(file)) {
			source = BakedSource(file, BakedName(file));
		} else if (!item.saved.path.isEmpty()) {
			source = DraftFileSource{
				.path = item.saved.path,
				.name = item.saved.file.name,
				.size = item.saved.file.size,
				.thumbnail = thumbnail,
			};
		} else {
			source = DraftSourceFromFile(file, store);
		}
		if (!source) {
			result.failed = true;
			continue;
		}
		source->spoiler = file.spoiler && CanSpoiler(file, compress);
		source->caption = file.caption;
		source->ttl = compress ? int32(file.ttlSeconds) : 0;
		source->type = (item.stage == Stage::Ready)
			? int32(file.type)
			: item.saved.type;
		source->modifications = (item.stage == Stage::Ready)
			? SerializeVideoModifications(file)
			: item.saved.modifications;
		source->cover = nullptr;
		if (!item.coverDirty
			&& !item.saved.cover.stored.isEmpty()
			&& !store.fileMissing(item.saved.cover)) {
			source->cover = std::make_shared<DraftFileSource>(
				DraftFileSource{
					.name = u"cover.png"_q,
					.reuse = item.saved.cover.stored,
					.size = item.saved.cover.size,
				});
		} else if (file.videoCover) {
			if (auto cover = BakedSource(*file.videoCover, u"cover.png"_q)) {
				source->cover = std::make_shared<DraftFileSource>(
					std::move(*cover));
			}
		}
		result.ids.push_back(item.id);
		result.sources.push_back(std::move(*source));
	}
	return result;
}

const Tray *DockedStore::find(DockedKey key) const {
	const auto i = _trays.find(key);
	return (i != end(_trays)) ? &i->second : nullptr;
}

Tray *DockedStore::lookup(DockedKey key) {
	const auto i = _trays.find(key);
	return (i != end(_trays)) ? &i->second : nullptr;
}

PeerData *DockedStore::peer(DockedKey key) const {
	return _session->data().peerLoaded(key.thread.peer);
}

rpl::producer<DockedKey> DockedStore::changes() const {
	return _changes.events();
}

bool DockedStore::ready(DockedKey key) const {
	const auto tray = find(key);
	return tray
		&& !Empty(*tray)
		&& ranges::all_of(tray->items, [](const Item &item) {
			return (item.stage == Stage::Ready);
		});
}

int DockedStore::IndexOf(const Tray &tray, uint64 id) {
	const auto i = ranges::find(tray.items, id, &Item::id);
	return (i != end(tray.items)) ? int(i - begin(tray.items)) : -1;
}

void DockedStore::RemoveIndex(Tray &tray, int index) {
	tray.list.files.erase(begin(tray.list.files) + index);
	tray.items.erase(begin(tray.items) + index);
}

bool DockedStore::validate(
		DockedKey key,
		Tray &tray,
		int index,
		bool silent) const {
	const auto to = peer(key);
	if (!to) {
		return true;
	}
	const auto show = silent ? nullptr : tray.show;
	if (!tray.list.files[index].information) {
		return true;
	} else if (DefaultLimitsForPeer(to) & SendFilesAllow::OnlyOne) {
		tray.way.setGroupFiles(true);
		if (!Prepared(tray.list) || tray.list.canBeSentInSlowmode()) {
			return true;
		} else if (show) {
			Data::ShowSendErrorToast(
				show,
				to,
				tr::lng_slowmode_no_many(tr::now));
		}
		return false;
	}
	const auto error = Data::FileRestrictionError(
		to,
		tray.list.files[index],
		tray.way.sendImagesAsPhotos());
	if (error && show) {
		Data::ShowSendErrorToast(show, to, error);
	}
	return !error;
}

void DockedStore::refreshPrepared(DockedKey key, Tray &tray) const {
	if (!Prepared(tray.list)) {
		return;
	}
	const auto slowmode = Slowmode(peer(key));
	tray.way.setHasCompressedStickers(tray.list.hasSticker());
	tray.groupShown = tray.list.hasGroupOption(slowmode);
	tray.asFileShown = tray.list.hasSendImagesAsPhotosOption(slowmode);
	tray.optionsKnown = true;
}

bool DockedStore::fits(
		DockedKey key,
		const Tray &tray,
		const Ui::PreparedList &added,
		Ui::SendFilesWay way) const {
	const auto to = peer(key);
	if (!to) {
		return true;
	}
	const auto compress = way.sendImagesAsPhotos();
	const auto check = [&](const Ui::PreparedFile &file) {
		return !file.information
			|| !Data::FileRestrictionError(to, file, compress);
	};
	return ranges::all_of(tray.list.files, check)
		&& ranges::all_of(added.files, check);
}

void DockedStore::add(
		DockedKey key,
		std::shared_ptr<ChatHelpers::Show> show,
		Ui::PreparedList &&list) {
	auto &tray = _trays[key];
	const auto fresh = tray.items.empty();
	tray.show = std::move(show);
	tray.collapsed = false;
	if (fresh) {
		tray.way = DefaultSendFilesWay();
	}
	if (list.overrideSendImagesAsPhotos.has_value()) {
		auto candidate = tray.way;
		candidate.setSendImagesAsPhotos(*list.overrideSendImagesAsPhotos);
		if (fits(key, tray, list, candidate)) {
			tray.way = candidate;
		}
	} else if (fresh && !fits(key, tray, list, tray.way)) {
		tray.way.setSendImagesAsPhotos(!tray.way.sendImagesAsPhotos());
	}
	auto silent = false;
	for (auto &file : list.files) {
		const auto stage = file.information ? Stage::Ready : Stage::Pending;
		tray.list.files.push_back(std::move(file));
		tray.items.push_back({ .id = ++_autoId, .stage = stage });
		const auto index = int(tray.items.size()) - 1;
		if (stage == Stage::Ready && !validate(key, tray, index, silent)) {
			RemoveIndex(tray, index);
			silent = true;
		}
	}
	for (auto &file : list.filesToProcess) {
		tray.list.files.push_back(std::move(file));
		tray.items.push_back({ .id = ++_autoId, .stage = Stage::Pending });
	}
	refreshPrepared(key, tray);
	if (Empty(tray)) {
		_trays.erase(key);
		notify(key);
		return;
	}
	importItems(key);
	persist(key);
	processNext(key);
	notify(key);
}

void DockedStore::addSticker(
		DockedKey key,
		std::shared_ptr<ChatHelpers::Show> show,
		not_null<DocumentData*> document) {
	auto &tray = _trays[key];
	tray.show = std::move(show);
	tray.collapsed = false;
	if (!tray.sticker || tray.sticker->document != document) {
		auto media = document->createMediaView();
		media->checkStickerLarge();
		if (!document->sticker()) {
			document->loadThumbnail(document->stickerOrGifOrigin());
		}
		tray.sticker = DockedSticker{
			.document = document,
			.media = std::move(media),
			.id = ++_autoId,
		};
		RefreshSticker(tray);
	}
	notify(key);
}

void DockedStore::removeSticker(DockedKey key) {
	const auto tray = lookup(key);
	if (!tray || !tray->sticker) {
		return;
	}
	tray->sticker = std::nullopt;
	if (Empty(*tray)) {
		_trays.erase(key);
	}
	notify(key);
}

DocumentData *DockedStore::sticker(DockedKey key) const {
	const auto tray = find(key);
	return (tray && tray->sticker) ? tray->sticker->document.get() : nullptr;
}

bool DockedStore::hasItems(DockedKey key) const {
	const auto tray = find(key);
	return tray && !tray->items.empty();
}

void DockedStore::refreshStickers() {
	auto changed = std::vector<DockedKey>();
	for (auto &[key, tray] : _trays) {
		if (RefreshSticker(tray)) {
			changed.push_back(key);
		}
	}
	for (const auto &key : changed) {
		notify(key);
	}
}

void DockedStore::remove(DockedKey key, uint64 id) {
	if (const auto tray = lookup(key)
		; tray && tray->sticker && tray->sticker->id == id) {
		removeSticker(key);
		return;
	}
	const auto tray = lookup(key);
	const auto index = tray ? IndexOf(*tray, id) : -1;
	if (index < 0) {
		return;
	}
	RemoveIndex(*tray, index);
	if (Empty(*tray)) {
		_trays.erase(key);
	} else {
		finish(key);
	}
	persist(key);
	notify(key);
}

void DockedStore::move(DockedKey key, int from, int to) {
	const auto tray = lookup(key);
	const auto count = tray ? int(tray->items.size()) : 0;
	if (from == to || from < 0 || to < 0 || from >= count || to >= count) {
		return;
	}
	auto file = std::move(tray->list.files[from]);
	auto item = std::move(tray->items[from]);
	RemoveIndex(*tray, from);
	tray->list.files.insert(begin(tray->list.files) + to, std::move(file));
	tray->items.insert(begin(tray->items) + to, std::move(item));
	persist(key);
	notify(key);
}

void DockedStore::toggleSpoiler(DockedKey key, uint64 id) {
	const auto tray = lookup(key);
	const auto index = tray ? IndexOf(*tray, id) : -1;
	if (index < 0) {
		return;
	}
	auto &file = tray->list.files[index];
	if (!CanSpoiler(file, tray->way.sendImagesAsPhotos())) {
		return;
	}
	file.spoiler = !file.spoiler;
	persist(key);
	notify(key);
}

void DockedStore::toggleGroup(DockedKey key) {
	const auto tray = lookup(key);
	if (!tray) {
		return;
	}
	tray->way.setGroupFiles(!tray->way.groupFiles());
	persist(key);
	notify(key);
}

void DockedStore::toggleAsFile(
		DockedKey key,
		std::shared_ptr<ChatHelpers::Show> show) {
	const auto tray = lookup(key);
	const auto to = peer(key);
	if (!tray || !to) {
		return;
	}
	auto candidate = tray->way;
	candidate.setSendImagesAsPhotos(!candidate.sendImagesAsPhotos());
	const auto compress = candidate.sendImagesAsPhotos();
	for (const auto &file : tray->list.files) {
		if (!file.information) {
			continue;
		} else if (const auto error = Data::FileRestrictionError(
				to,
				file,
				compress)) {
			Data::ShowSendErrorToast(show, to, error);
			return;
		}
	}
	tray->way = candidate;
	persist(key);
	notify(key);
}

void DockedStore::toggleCollapsed(DockedKey key) {
	if (const auto tray = lookup(key)) {
		tray->collapsed = !tray->collapsed;
		persist(key);
		notify(key);
	}
}

void DockedStore::clear(DockedKey key) {
	_afterSend.remove(key);
	if (_trays.erase(key)) {
		persist(key);
		notify(key);
	}
}

std::vector<uint64> DockedStore::ids(DockedKey key) const {
	const auto tray = find(key);
	return tray
		? (tray->items | ranges::views::transform(&Item::id) | ranges::to_vector)
		: std::vector<uint64>();
}

void DockedStore::sent(DockedKey key, const std::vector<uint64> &ids) {
	const auto tray = lookup(key);
	if (!tray) {
		return;
	}
	for (const auto id : ids) {
		const auto index = IndexOf(*tray, id);
		if (index >= 0) {
			RemoveIndex(*tray, index);
		}
	}
	if (Empty(*tray)) {
		_trays.erase(key);
	} else {
		finish(key);
	}
	persist(key);
	notify(key);
}

const Data::Draft *DockedStore::listDraft(DockedKey key) const {
	const auto i = _listDrafts.find(key);
	return (i != end(_listDrafts)) ? i->second.get() : nullptr;
}

int DockedStore::readyIndex(DockedKey key, uint64 id) const {
	const auto tray = find(key);
	const auto index = tray ? IndexOf(*tray, id) : -1;
	return (index >= 0
		&& tray->items[index].stage == Stage::Ready
		&& tray->list.files[index].information)
		? index
		: -1;
}

const Ui::PreparedFile *DockedStore::file(DockedKey key, uint64 id) const {
	const auto index = readyIndex(key, id);
	return (index >= 0) ? &find(key)->list.files[index] : nullptr;
}

EditKind DockedStore::editKind(DockedKey key, uint64 id) const {
	const auto file = this->file(key, id);
	return file ? KindOf(*file, compressed(key)) : EditKind::None;
}

bool DockedStore::canEditCover(DockedKey key, uint64 id) const {
	const auto file = this->file(key, id);
	const auto to = peer(key);
	return file
		&& to
		&& file->isVideoFile()
		&& (to->isBroadcast() || to->isSelf() || to->isBot());
}

bool DockedStore::compressed(DockedKey key) const {
	const auto tray = find(key);
	return tray && tray->way.sendImagesAsPhotos();
}

bool DockedStore::album(DockedKey key) const {
	const auto tray = find(key);
	return tray && (tray->items.size() > 1) && tray->way.groupFiles();
}

std::unique_ptr<Ui::PreparedFile> DockedStore::copy(
		DockedKey key,
		uint64 id) const {
	const auto file = this->file(key, id);
	return file ? std::make_unique<Ui::PreparedFile>(Clone(*file)) : nullptr;
}

void DockedStore::applyEdited(
		DockedKey key,
		uint64 id,
		Ui::PreparedFile &&file,
		bool photo) {
	const auto index = readyIndex(key, id);
	if (index < 0) {
		return;
	}
	const auto tray = lookup(key);
	auto &current = tray->list.files[index];
	file.spoiler = current.spoiler;
	file.caption = current.caption;
	file.ttlSeconds = current.ttlSeconds;
	auto previous = std::move(current);
	current = std::move(file);
	if (!validate(key, *tray, index, false)) {
		current = std::move(previous);
		return;
	}
	auto &item = tray->items[index];
	if (photo) {
		item.stale = true;
		item.baked = true;
		item.importFailed = false;
		++item.revision;
	} else if (const auto preview = PreviewImage(current)
		; !preview.isNull()) {
		item.saved.file.thumbnail = DraftThumbnail(preview);
	}
	refreshPrepared(key, *tray);
	importItems(key);
	persist(key);
	notify(key);
	if (!photo) {
		estimateSize(key, id);
	}
}

void DockedStore::estimateSize(DockedKey key, uint64 id) {
	const auto index = readyIndex(key, id);
	if (index < 0) {
		return;
	}
	const auto tray = lookup(key);
	const auto &file = tray->list.files[index];
	auto &item = tray->items[index];
	item.estimatedSize = 0;
	const auto marker = ++item.estimateRevision;
	const auto video = LookupVideo(file);
	if (!video || file.path.isEmpty()) {
		return;
	}
	const auto path = file.path;
	const auto mods = video->modifications;
	crl::async([=, weak = base::make_weak(this)] {
		const auto info = Media::Encode::ProbeSource(path);
		const auto dimensions = info.display.isEmpty()
			? info.coded
			: info.display;
		const auto bytes = (!info.empty()
			&& Editor::VideoEdited(
				mods,
				dimensions,
				std::max(info.duration, crl::time(1)),
				info.hasAudio))
			? Media::Encode::EstimateTranscodedSize(
				Editor::ComposeVideoSource(path, mods, {}, false),
				info)
			: int64(0);
		crl::on_main(weak, [=] {
			const auto index = readyIndex(key, id);
			if (index < 0) {
				return;
			}
			const auto tray = lookup(key);
			auto &item = tray->items[index];
			if (item.estimateRevision != marker) {
				return;
			}
			item.estimatedSize = bytes;
			notify(key);
		});
	});
}

void DockedStore::setCover(
		DockedKey key,
		uint64 id,
		std::unique_ptr<Ui::PreparedFile> cover) {
	const auto index = readyIndex(key, id);
	if (index < 0 || !cover) {
		return;
	}
	const auto tray = lookup(key);
	tray->list.files[index].videoCover = std::move(cover);
	auto &item = tray->items[index];
	item.saved.cover = SavedDraftFile();
	item.coverDirty = true;
	item.importFailed = false;
	++item.coverRevision;
	importItems(key);
	persist(key);
	notify(key);
}

void DockedStore::clearCover(DockedKey key, uint64 id) {
	const auto index = readyIndex(key, id);
	if (index < 0) {
		return;
	}
	const auto tray = lookup(key);
	tray->list.files[index].videoCover = nullptr;
	auto &item = tray->items[index];
	item.saved.cover = SavedDraftFile();
	item.coverDirty = false;
	++item.coverRevision;
	persist(key);
	notify(key);
}

std::optional<TextWithTags> DockedStore::caption(
		DockedKey key,
		uint64 id) const {
	const auto tray = find(key);
	const auto index = tray ? IndexOf(*tray, id) : -1;
	return (index >= 0)
		? std::make_optional(tray->list.files[index].caption)
		: std::nullopt;
}

void DockedStore::setCaption(
		DockedKey key,
		uint64 id,
		TextWithTags caption) {
	const auto tray = lookup(key);
	const auto index = tray ? IndexOf(*tray, id) : -1;
	if (index < 0) {
		return;
	}
	tray->list.files[index].caption = std::move(caption);
	persist(key);
	notify(key);
}

uint64 DockedStore::firstId(DockedKey key) const {
	const auto tray = find(key);
	return (tray && !tray->items.empty()) ? tray->items.front().id : 0;
}

bool DockedStore::hasSpoilerMenu(DockedKey key) const {
	const auto tray = find(key);
	return tray
		&& Prepared(tray->list)
		&& !(canChangePrice(key) && tray->price > 0)
		&& tray->list.hasSpoilerMenu(tray->way.sendImagesAsPhotos());
}

bool DockedStore::allSpoilers(DockedKey key) const {
	const auto tray = find(key);
	return tray && ranges::all_of(tray->list.files, &Ui::PreparedFile::spoiler);
}

void DockedStore::setAllSpoilers(DockedKey key, bool enabled) {
	const auto tray = lookup(key);
	if (!tray) {
		return;
	}
	for (auto &file : tray->list.files) {
		file.spoiler = enabled;
	}
	persist(key);
	notify(key);
}

bool DockedStore::canMoveCaption(DockedKey key) const {
	const auto tray = find(key);
	if (!tray || tray->sticker || !Prepared(tray->list)) {
		return false;
	}
	const auto &way = tray->way;
	if (!way.sendImagesAsPhotos() || !tray->list.canAddCaption(true)) {
		return false;
	}
	const auto count = int(tray->list.files.size());
	if (count < 1 || count > Ui::MaxAlbumItems()) {
		return false;
	}
	return (count == 1 || way.groupFiles())
		&& ranges::all_of(tray->list.files, [](const Ui::PreparedFile &f) {
			return (f.type == FileType::Photo)
				|| (f.type == FileType::Video);
		});
}

bool DockedStore::invert(DockedKey key) const {
	const auto tray = find(key);
	return tray && tray->invert;
}

void DockedStore::setInvert(DockedKey key, bool invert) {
	if (const auto tray = lookup(key); tray && tray->invert != invert) {
		tray->invert = invert;
		persist(key);
		notify(key);
	}
}

bool DockedStore::hasLargePhotosOption(DockedKey key) const {
	const auto tray = find(key);
	return tray
		&& Prepared(tray->list)
		&& tray->list.hasSendLargePhotosOption(
			tray->way.sendImagesAsPhotos());
}

bool DockedStore::largePhotos(DockedKey key) const {
	const auto tray = find(key);
	return tray && tray->way.sendLargePhotos();
}

void DockedStore::setLargePhotos(DockedKey key, bool enabled) {
	const auto tray = lookup(key);
	if (!tray || tray->way.sendLargePhotos() == enabled) {
		return;
	}
	tray->way.setSendLargePhotos(enabled);
	persist(key);
	notify(key);
}

bool DockedStore::canChangePrice(DockedKey key) const {
	const auto tray = find(key);
	const auto to = peer(key);
	const auto broadcast = to ? to->asBroadcast() : nullptr;
	if (!tray || !broadcast || !Prepared(tray->list)) {
		return false;
	}
	const auto &way = tray->way;
	return broadcast->canPostPaidMedia()
		&& tray->list.canChangePrice(
			way.groupFiles() && way.sendImagesAsPhotos(),
			way.sendImagesAsPhotos());
}

uint64 DockedStore::price(DockedKey key) const {
	const auto tray = find(key);
	return (tray && canChangePrice(key)) ? tray->price : 0;
}

void DockedStore::setPrice(DockedKey key, uint64 price) {
	const auto tray = lookup(key);
	if (!tray || tray->price == price) {
		return;
	}
	tray->price = price;
	if (price > 0) {
		for (auto &file : tray->list.files) {
			file.spoiler = false;
		}
	}
	persist(key);
	notify(key);
}

bool DockedStore::hasTtl(DockedKey key) const {
	const auto tray = find(key);
	return tray
		&& tray->way.sendImagesAsPhotos()
		&& ranges::any_of(tray->list.files, &Ui::PreparedFile::ttlSeconds);
}

bool DockedStore::canSetTtl(DockedKey key, uint64 id) const {
	const auto tray = find(key);
	const auto index = tray ? IndexOf(*tray, id) : -1;
	const auto to = peer(key);
	const auto user = to ? to->asUser() : nullptr;
	if (index < 0 || key.scheduled || !user || user->isSelf() || user->isBot()) {
		return false;
	}
	const auto &file = tray->list.files[index];
	return (price(key) == 0)
		&& tray->way.sendImagesAsPhotos()
		&& (file.type == FileType::Photo || file.type == FileType::Video);
}

void DockedStore::setTtl(DockedKey key, uint64 id, crl::time ttl) {
	const auto tray = lookup(key);
	const auto index = tray ? IndexOf(*tray, id) : -1;
	if (index < 0) {
		return;
	}
	tray->list.files[index].ttlSeconds = ttl;
	persist(key);
	notify(key);
}

bool DockedStore::canRename(DockedKey key, uint64 id) const {
	const auto tray = find(key);
	const auto index = tray ? IndexOf(*tray, id) : -1;
	if (index < 0 || tray->items[index].stage != Stage::Ready) {
		return false;
	}
	const auto &file = tray->list.files[index];
	return tray->way.sendImagesAsPhotos()
		? !(file.type == FileType::Photo || file.type == FileType::Video)
		: !file.isSticker();
}

void DockedStore::rename(DockedKey key, uint64 id, QString name) {
	const auto tray = lookup(key);
	const auto index = tray ? IndexOf(*tray, id) : -1;
	if (index < 0 || name.isEmpty()) {
		return;
	}
	tray->list.files[index].displayName = name;
	tray->items[index].saved.file.name = name;
	persist(key);
	notify(key);
}

void DockedStore::replace(
		DockedKey key,
		uint64 id,
		Ui::PreparedList &&list) {
	const auto tray = lookup(key);
	const auto index = tray ? IndexOf(*tray, id) : -1;
	if (index < 0) {
		return;
	}
	auto file = std::optional<Ui::PreparedFile>();
	if (!list.files.empty()) {
		file.emplace(std::move(list.files.front()));
	} else if (!list.filesToProcess.empty()) {
		file.emplace(std::move(list.filesToProcess.front()));
	}
	if (!file) {
		return;
	}
	auto &current = tray->list.files[index];
	file->caption = current.caption;
	auto previous = std::move(current);
	current = std::move(*file);
	auto &item = tray->items[index];
	const auto wasItem = item;
	item.stage = current.information ? Stage::Ready : Stage::Pending;
	if (item.stage == Stage::Ready && !validate(key, *tray, index, false)) {
		current = std::move(previous);
		item = wasItem;
		return;
	}
	item.saved = SavedDockedFile();
	item.coverPath = QString();
	item.baked = item.stale = item.coverDirty = false;
	item.importFailed = false;
	++item.revision;
	++item.coverRevision;
	refreshPrepared(key, *tray);
	importItems(key);
	persist(key);
	processNext(key);
	notify(key);
}

int DockedStore::captionOverflow(DockedKey key) const {
	const auto tray = find(key);
	if (!tray) {
		return 0;
	}
	const auto limit = Data::PremiumLimits(_session).captionLengthCurrent();
	auto result = 0;
	for (const auto &file : tray->list.files) {
		result = std::max(result, int(file.caption.text.size()) - limit);
	}
	return result;
}

void DockedStore::toggleGif(
		DockedKey key,
		uint64 id,
		std::shared_ptr<ChatHelpers::Show> show) {
	const auto index = readyIndex(key, id);
	if (index < 0) {
		return;
	}
	const auto tray = lookup(key);
	ToggleSendAsGif(tray->list.files[index], show);
	refreshPrepared(key, *tray);
	persist(key);
	notify(key);
}

void DockedStore::attachShow(
		DockedKey key,
		std::shared_ptr<ChatHelpers::Show> show) {
	if (const auto tray = lookup(key); tray && !tray->show) {
		tray->show = std::move(show);
	}
}

bool DockedStore::refreshListDraft(DockedKey key) {
	const auto tray = (key.scheduled || key.stashed) ? nullptr : find(key);
	if (!tray || Empty(*tray)) {
		return _listDrafts.remove(key);
	}
	const auto text = TitleText(*tray);
	auto &draft = _listDrafts[key];
	if (draft && draft->textWithTags.text == text) {
		return false;
	} else if (!draft) {
		draft = std::make_unique<Data::Draft>();
	}
	draft->textWithTags = { text };
	return true;
}

void DockedStore::repaintListRow(DockedKey key) {
	if (const auto thread = ResolveDraftsThread(_session, key.thread)) {
		thread->cloudDraftTextCache().clear();
		thread->updateChatListEntry();
	}
}

void DockedStore::startPending(Tray &tray, int index, const QString &path) {
	auto &placeholder = tray.list.files[index];
	auto file = Ui::PreparedFile(path);
	file.size = QFileInfo(path).size();
	if (!placeholder.displayName.isEmpty()) {
		file.displayName = placeholder.displayName;
	}
	file.type = placeholder.type;
	file.spoiler = placeholder.spoiler;
	file.caption = placeholder.caption;
	file.ttlSeconds = placeholder.ttlSeconds;
	file.preview = placeholder.preview;
	placeholder = std::move(file);
	tray.items[index].stage = Stage::Pending;
}

void DockedStore::materialize(DockedKey key) {
	const auto tray = lookup(key);
	if (!tray || tray->exporting) {
		return;
	}
	auto &store = Drafts(_session);
	auto entries = std::vector<TransferEntry>();
	auto files = std::vector<SavedDraftFile>();
	auto removed = false;
	for (auto i = 0; i < int(tray->items.size());) {
		const auto &item = tray->items[i];
		if (item.stage != Stage::Restored) {
			++i;
			continue;
		}
		const auto stored = !item.saved.file.stored.isEmpty()
			&& !store.fileMissing(item.saved.file);
		const auto referenced = !stored
			&& !item.saved.path.isEmpty()
			&& QFileInfo(item.saved.path).isFile();
		if (!stored && !referenced) {
			RemoveIndex(*tray, i);
			removed = true;
			continue;
		}
		const auto cover = !item.saved.cover.stored.isEmpty()
			&& !store.fileMissing(item.saved.cover);
		if (stored) {
			entries.push_back({ .id = item.id });
			files.push_back(item.saved.file);
		}
		if (cover) {
			entries.push_back({ .id = item.id, .cover = true });
			files.push_back(item.saved.cover);
		}
		if (!stored && !cover) {
			startPending(*tray, i, item.saved.path);
		}
		++i;
	}
	if (Empty(*tray)) {
		_trays.erase(key);
		persist(key);
		notify(key);
		return;
	}
	if (!files.empty()) {
		tray->exporting = true;
		const auto weak = base::make_weak(this);
		store.exportFiles(std::move(files), [=](QStringList paths) {
			if (const auto strong = weak.get()) {
				strong->exported(key, entries, paths);
			}
		});
	}
	if (removed) {
		persist(key);
	}
	processNext(key);
	notify(key);
}

void DockedStore::exported(
		DockedKey fallback,
		std::vector<TransferEntry> entries,
		QStringList paths) {
	const auto located = entries.empty()
		? std::make_pair(fallback, lookup(fallback))
		: locate(entries.front().id, fallback);
	const auto key = located.first;
	const auto tray = located.second;
	if (!tray) {
		return;
	}
	tray->exporting = false;
	const auto failed = (paths.size() != int(entries.size()));
	auto mains = base::flat_map<uint64, QString>();
	for (auto i = 0; i != int(entries.size()); ++i) {
		const auto &entry = entries[i];
		const auto index = IndexOf(*tray, entry.id);
		if (index < 0
			|| tray->items[index].stage != Stage::Restored
			|| failed) {
			continue;
		} else if (entry.cover) {
			tray->items[index].coverPath = paths[i];
		} else {
			mains[entry.id] = paths[i];
		}
	}
	for (const auto &entry : entries) {
		const auto index = IndexOf(*tray, entry.id);
		if (index < 0 || tray->items[index].stage != Stage::Restored) {
			continue;
		} else if (failed) {
			RemoveIndex(*tray, index);
			continue;
		}
		const auto i = mains.find(entry.id);
		startPending(
			*tray,
			index,
			(i != end(mains)) ? i->second : tray->items[index].saved.path);
	}
	if (failed && tray->show) {
		ShowTeleToast(
			tray->show,
			Lower(u"Couldn't restore the attached files."_q));
	}
	if (Empty(*tray)) {
		_trays.erase(key);
	} else {
		processNext(key);
	}
	persist(key);
	notify(key);
}

void DockedStore::processNext(DockedKey key) {
	const auto tray = lookup(key);
	if (!tray || tray->processing) {
		return;
	}
	const auto i = ranges::find(tray->items, Stage::Pending, &Item::stage);
	if (i == end(tray->items)) {
		finish(key);
		return;
	}
	const auto index = int(i - begin(tray->items));
	auto file = std::move(tray->list.files[index]);
	tray->list.files[index] = PendingPlaceholder(file);
	i->stage = Stage::Processing;
	tray->processing = true;
	const auto id = i->id;
	const auto modifications = i->saved.modifications;
	const auto coverPath = i->coverPath;
	const auto sideLimit = PhotoSideLimit(tray->way.sendLargePhotos());
	const auto weak = base::make_weak(this);
	crl::async([=, file = std::move(file)]() mutable {
		Storage::PrepareDetails(file, st::sendMediaPreviewSize, sideLimit);
		ApplySavedVideo(file, modifications, sideLimit);
		AttachSavedCover(file, coverPath, sideLimit);
		crl::on_main([=, file = std::move(file)]() mutable {
			if (const auto strong = weak.get()) {
				strong->processed(key, id, std::move(file));
			}
		});
	});
}

void DockedStore::processed(
		DockedKey fallback,
		uint64 id,
		Ui::PreparedFile &&file) {
	const auto located = locate(id, fallback);
	const auto key = located.first;
	const auto tray = located.second;
	if (!tray) {
		return;
	}
	tray->processing = false;
	const auto index = IndexOf(*tray, id);
	if (index >= 0) {
		const auto &saved = tray->items[index].saved;
		if (TypeFromInt(saved.type) == FileType::Video
			&& file.type != FileType::Video
			&& LookupImage(file)
			&& tray->show) {
			ToggleSendAsGif(file, tray->show);
		}
		file.spoiler = tray->list.files[index].spoiler;
		file.caption = tray->list.files[index].caption;
		file.ttlSeconds = tray->list.files[index].ttlSeconds;
		tray->list.files[index] = std::move(file);
		tray->items[index].stage = Stage::Ready;
		if (!validate(key, *tray, index, false)) {
			RemoveIndex(*tray, index);
		}
		refreshPrepared(key, *tray);
	}
	if (Empty(*tray)) {
		_trays.erase(key);
		persist(key);
		notify(key);
		return;
	}
	importItems(key);
	persist(key);
	notify(key);
	processNext(key);
}

void DockedStore::importItems(DockedKey key) {
	const auto tray = lookup(key);
	if (!tray) {
		return;
	}
	auto &store = Drafts(_session);
	auto entries = std::vector<TransferEntry>();
	auto sources = std::vector<DraftFileSource>();
	for (auto i = 0; i != int(tray->items.size()); ++i) {
		auto &item = tray->items[i];
		if (item.stage != Stage::Ready
			|| item.importing
			|| item.importFailed) {
			continue;
		}
		const auto &file = tray->list.files[i];
		const auto main = item.stale
			|| (item.saved.file.stored.isEmpty()
				&& item.saved.path.isEmpty());
		const auto cover = item.coverDirty
			&& item.saved.cover.stored.isEmpty()
			&& file.videoCover;
		if (main
			&& !item.baked
			&& !file.path.isEmpty()
			&& file.size > kCopyLimit) {
			item.saved.path = file.path;
			item.saved.file.name = file.displayName;
			item.saved.file.size = file.size;
		} else if (main) {
			auto source = item.baked
				? BakedSource(file, BakedName(file))
				: DraftSourceFromFile(file, store);
			if (!source) {
				item.importFailed = true;
				continue;
			}
			item.importing = true;
			entries.push_back({ .id = item.id, .revision = item.revision });
			sources.push_back(std::move(*source));
		}
		if (cover) {
			if (auto source = BakedSource(*file.videoCover, u"cover.png"_q)) {
				item.importing = true;
				entries.push_back({
					.id = item.id,
					.revision = item.coverRevision,
					.cover = true,
				});
				sources.push_back(std::move(*source));
			} else {
				item.coverDirty = false;
			}
		}
	}
	if (sources.empty()) {
		return;
	}
	const auto weak = base::make_weak(this);
	store.importFiles(std::move(sources), [=](
			std::optional<std::vector<SavedDraftFile>> files) {
		if (const auto strong = weak.get()) {
			strong->imported(key, entries, std::move(files));
		}
	});
}

void DockedStore::imported(
		DockedKey fallback,
		std::vector<TransferEntry> entries,
		std::optional<std::vector<SavedDraftFile>> files) {
	const auto located = entries.empty()
		? std::make_pair(fallback, lookup(fallback))
		: locate(entries.front().id, fallback);
	const auto key = located.first;
	if (const auto tray = located.second) {
		for (auto i = 0; i != int(entries.size()); ++i) {
			const auto &entry = entries[i];
			const auto index = IndexOf(*tray, entry.id);
			if (index < 0) {
				continue;
			}
			auto &item = tray->items[index];
			item.importing = false;
			const auto current = entry.cover
				? (entry.revision == item.coverRevision)
				: (entry.revision == item.revision);
			if (!current) {
				continue;
			} else if (!files || i >= int(files->size())) {
				item.importFailed = true;
			} else if (entry.cover) {
				item.saved.cover = (*files)[i];
				item.coverDirty = false;
			} else {
				item.saved.file = (*files)[i];
				item.saved.path = QString();
				item.stale = false;
			}
		}
	}
	persist(key);
	importItems(key);
}

void DockedStore::finish(DockedKey key) {
	if (!ready(key)) {
		return;
	}
	const auto tray = lookup(key);
	for (const auto &callback : base::take(tray->whenReady)) {
		callback();
	}
}

void DockedStore::whenReady(DockedKey key, Fn<void()> callback) {
	const auto tray = lookup(key);
	if (!tray) {
		return;
	} else if (ready(key)) {
		callback();
		return;
	}
	tray->whenReady.clear();
	tray->whenReady.push_back(std::move(callback));
	materialize(key);
	processNext(key);
}

void DockedStore::persist(DockedKey key) {
	auto docked = SavedDocked();
	if (const auto tray = lookup(key)) {
		docked.way = tray->way.serialize();
		docked.collapsed = tray->collapsed;
		docked.invert = tray->invert;
		docked.price = int64(tray->price);
		for (auto i = 0; i != int(tray->items.size()); ++i) {
			const auto &item = tray->items[i];
			if (item.saved.file.stored.isEmpty() && item.saved.path.isEmpty()) {
				continue;
			}
			const auto &file = tray->list.files[i];
			auto entry = item.saved;
			entry.file.spoiler = file.spoiler;
			entry.file.caption = file.caption;
			entry.file.ttl = int32(file.ttlSeconds);
			entry.type = int32(file.type);
			if (item.stage == Stage::Ready) {
				entry.modifications = SerializeVideoModifications(file);
			}
			docked.files.push_back(std::move(entry));
		}
	}
	Drafts(_session).setDocked(key, std::move(docked));
}

void DockedStore::notify(DockedKey key) {
	if (const auto tray = lookup(key)) {
		refreshPrepared(key, *tray);
	}
	const auto had = _listDrafts.contains(key);
	if (refreshListDraft(key)) {
		repaintListRow(key);
		if (had && !_listDrafts.contains(key)) {
			if (const auto thread = ResolveDraftsThread(
					_session,
					key.thread)) {
				_session->api().saveDraftToCloudDelayed(thread);
			}
		}
	}
	_changes.fire_copy(key);
}

std::shared_ptr<Ui::PreparedBundle> DockedStore::prepareBundle(
		DockedKey key,
		std::shared_ptr<ChatHelpers::Show> show,
		TextWithTags caption) const {
	const auto tray = find(key);
	const auto to = peer(key);
	if (!tray || !to || tray->items.empty() || !Prepared(tray->list)) {
		return nullptr;
	}
	auto way = tray->way;
	const auto limits = DefaultLimitsForPeer(to);
	const auto onlyOne = bool(limits & SendFilesAllow::OnlyOne);
	auto list = Ui::PreparedList();
	for (const auto &file : tray->list.files) {
		list.files.push_back(Clone(file));
	}
	if (onlyOne
		&& list.files.size() > 1
		&& ranges::any_of(list.files, [](const Ui::PreparedFile &file) {
			return file.hasAnimatedEditScene();
		})) {
		ShowTeleToast(show, tr::lng_slowmode_no_many(tr::now));
		return nullptr;
	}
	if (onlyOne && list.files.size() > 1) {
		way.setGroupFiles(true);
		if (!list.canBeSentInSlowmode()) {
			Data::ShowSendErrorToast(
				show,
				to,
				tr::lng_slowmode_no_many(tr::now));
			return nullptr;
		}
	}
	const auto compress = way.sendImagesAsPhotos();
	const auto paid = (price(key) > 0);
	for (auto &file : list.files) {
		file.sendLargePhotos = way.sendLargePhotos();
		if (!CanSpoiler(file, compress) || paid) {
			file.spoiler = false;
		}
		if (file.isSticker() && !compress) {
			file.caption = TextWithTags();
		}
		if (!compress) {
			file.ttlSeconds = 0;
		}
	}
	const auto animated = bool(limits & SendFilesAllow::Gifs)
		|| bool(limits & SendFilesAllow::Videos);
	Storage::ApplyModifications(list, animated);
	auto groupsWay = way;
	if (ranges::any_of(list.files, &Ui::PreparedFile::ttlSeconds)) {
		groupsWay.setGroupFiles(false);
	}
	auto groups = Ui::DivideByGroups(std::move(list), groupsWay, onlyOne);
	auto bundle = Ui::PrepareFilesBundle(std::move(groups), way, false);
	if (!bundle->groups.empty() && !caption.text.isEmpty()) {
		auto &files = bundle->groups.front().list.files;
		if (!files.empty()
			&& (!files.front().isSticker() || compress)) {
			files.front().caption = std::move(caption);
		}
	}
	return bundle;
}

void DockedCaptionBox(
		not_null<Ui::GenericBox*> box,
		Window::SessionController *controller,
		not_null<Main::Session*> session,
		PeerData *peer,
		TextWithTags current,
		Fn<void(TextWithTags)> apply) {
	box->setTitle(tr::lng_context_upload_edit_caption());
	const auto &st = st::defaultComposeControls;
	const auto wrap = box->addRow(
		object_ptr<Ui::RpWidget>(box),
		st::boxRowPadding);
	const auto field = Ui::CreateChild<Ui::InputField>(
		wrap,
		st.files.caption,
		Ui::InputField::Mode::MultiLine,
		tr::lng_photo_caption());
	field->setMaxLength(Data::PremiumLimits(session).captionLengthCurrent());
	field->setSubmitSettings(Core::App().settings().sendSubmitWay());
	Ui::ResizeFitChild(wrap, field);
	if (controller) {
		const auto allow = [=](not_null<DocumentData*> emoji) {
			return peer && Data::AllowEmojiWithoutPremium(peer, emoji);
		};
		Ui::SetupCaptionFieldInBox(
			box,
			controller,
			field,
			peer,
			allow,
			PremiumFeature::EmojiStatus);
		const auto style = InitMessageFieldHandlers({
			.session = session,
			.show = controller->uiShow(),
			.field = field,
			.customEmojiPaused = [=] {
				return controller->isGifPausedAtLeastFor(
					Window::GifPauseReason::Layer);
			},
			.allowPremiumEmoji = allow,
			.fieldStyle = &st.files.caption,
		});
		box->lifetime().add([style] {});
	}
	field->setTextWithTags(std::move(current));
	box->setFocusCallback([=] {
		field->setFocusFast();
	});
	const auto save = [=] {
		apply(field->getTextWithAppliedMarkdown());
		box->closeBox();
	};
	field->submits() | rpl::on_next([=] {
		save();
	}, box->lifetime());
	box->addButton(tr::lng_settings_save(), save);
	box->addButton(tr::lng_cancel(), [=] {
		box->closeBox();
	});
}

[[nodiscard]] DockedStore &Docked(not_null<Main::Session*> session) {
	static auto stores = std::map<
		not_null<Main::Session*>,
		std::unique_ptr<DockedStore>>();
	const auto i = stores.find(session);
	if (i != end(stores)) {
		return *i->second;
	}
	session->lifetime().add([=] {
		stores.erase(session);
	});
	return *stores.emplace(
		session,
		std::make_unique<DockedStore>(session)).first->second;
}

struct DockedTile {
	uint64 id = 0;
	FileType type = FileType::File;
	QString name;
	QImage image;
	QSize dimensions;
	bool spoiler = false;
	bool spoilerAllowed = false;
	bool loading = false;
	bool editable = false;
	TextWithTags caption;
	crl::time ttl = 0;
	int quality = 0;
	bool large = false;
	bool sticker = false;
};

struct DockedSegment {
	int from = 0;
	int till = 0;
	bool album = false;
};

struct DockedContent {
	std::vector<DockedTile> tiles;
	uint64 price = 0;
	int overflow = 0;
	std::vector<DockedSegment> segments;
	bool grid = false;
	bool gridAvailable = false;
	QString title;
	QString size;
	bool group = false;
	bool groupShown = false;
	bool asFile = false;
	bool asFileShown = false;
	bool collapsed = false;
};

struct DockedCallbacks {
	Fn<void(uint64)> remove;
	Fn<void(uint64)> spoiler;
	Fn<void(int, int)> move;
	Fn<void()> add;
	Fn<void()> clear;
	Fn<void()> collapse;
	Fn<void()> group;
	Fn<void()> asFile;
	Fn<void()> grid;
	Fn<void(uint64)> edit;
	Fn<void(uint64, QPoint)> menu;
	Fn<void(uint64)> caption;
};

[[nodiscard]] std::vector<DockedSegment> Segments(
		const Tray &tray,
		bool slowmode) {
	auto probes = Ui::PreparedList();
	for (auto i = 0; i != int(tray.list.files.size()); ++i) {
		const auto &file = tray.list.files[i];
		auto probe = Ui::PreparedFile(QString());
		probe.id = i;
		probe.type = file.type;
		probe.animationJob = file.animationJob;
		if (const auto video = LookupVideo(file)) {
			auto info = VideoInfo();
			info.hasAudio = video->hasAudio;
			info.modifications.gif = video->modifications.gif;
			probe.information = std::make_unique<Ui::PreparedFileInformation>();
			probe.information->media = std::move(info);
		}
		probes.files.push_back(std::move(probe));
	}
	auto result = std::vector<DockedSegment>();
	auto groups = Ui::DivideByGroups(std::move(probes), tray.way, slowmode);
	for (const auto &group : groups) {
		const auto &files = group.list.files;
		if (files.empty()) {
			continue;
		}
		result.push_back({
			.from = int(files.front().id),
			.till = int(files.back().id) + 1,
			.album = (group.type == Ui::AlbumType::PhotoVideo)
				&& (files.size() > 1),
		});
	}
	return result;
}

[[nodiscard]] DockedContent BuildContent(
		const Tray &tray,
		bool slowmode) {
	auto result = DockedContent();
	const auto compress = tray.way.sendImagesAsPhotos();
	auto size = int64();
	auto estimated = false;
	if (const auto &sticker = tray.sticker) {
		result.tiles.push_back({
			.id = sticker->id,
			.type = FileType::None,
			.name = Lower(sticker->document->isGifv()
				? u"GIF"_q
				: u"Sticker"_q),
			.image = sticker->image,
			.dimensions = sticker->document->dimensions,
			.loading = sticker->image.isNull(),
			.sticker = true,
		});
	}
	const auto shift = int(result.tiles.size());
	for (auto i = 0; i != int(tray.items.size()); ++i) {
		const auto &file = tray.list.files[i];
		const auto &item = tray.items[i];
		if (item.estimatedSize > 0) {
			size += item.estimatedSize;
			estimated = true;
		} else {
			size += file.size ? file.size : int64(file.content.size());
		}
		result.tiles.push_back({
			.id = item.id,
			.type = file.type,
			.name = (!file.displayName.isEmpty()
				? file.displayName
				: QFileInfo(file.path).fileName()),
			.image = PreviewImage(file),
			.dimensions = file.shownDimensions,
			.spoiler = file.spoiler && CanSpoiler(file, compress),
			.spoilerAllowed = CanSpoiler(file, compress),
			.loading = (item.stage == Stage::Pending
				|| item.stage == Stage::Processing),
			.editable = (item.stage == Stage::Ready
				&& KindOf(file, compress) != EditKind::None),
			.caption = file.caption,
			.ttl = compress ? file.ttlSeconds : 0,
			.quality = ((compress && LookupVideo(file))
				? LookupVideo(file)->modifications.quality
				: 0),
			.large = (compress
				&& tray.way.sendLargePhotos()
				&& file.information
				&& file.canUseHighQualityPhoto()),
		});
	}
	result.title = TitleText(tray);
	result.price = tray.price;
	result.size = (size > 0)
		? ((estimated ? u"~"_q : QString()) + Ui::FormatSizeText(size))
		: QString();
	result.group = tray.way.groupFiles();
	if (Prepared(tray.list)) {
		result.groupShown = tray.list.hasGroupOption(slowmode);
		result.asFileShown = tray.list.hasSendImagesAsPhotosOption(slowmode);
	} else if (tray.optionsKnown) {
		result.groupShown = tray.groupShown;
		result.asFileShown = tray.asFileShown;
	} else {
		const auto media = int(ranges::count_if(
			tray.list.files,
			[](const Ui::PreparedFile &file) {
				return (file.type == FileType::Photo)
					|| (file.type == FileType::Video);
			}));
		result.groupShown = !slowmode && (tray.items.size() > 1);
		result.asFileShown = (media > 0);
	}
	result.asFile = !compress;
	result.collapsed = tray.collapsed;
	result.segments = Segments(tray, slowmode);
	if (shift) {
		for (auto &segment : result.segments) {
			segment.from += shift;
			segment.till += shift;
		}
		result.segments.insert(
			begin(result.segments),
			DockedSegment{ .from = 0, .till = shift });
	}
	result.grid = DockedGrid();
	result.gridAvailable = ranges::any_of(
		result.segments,
		&DockedSegment::album);
	return result;
}

[[nodiscard]] bool LocalCommand(
		not_null<PeerData*> peer,
		const QString &command) {
	if (command.contains('@')) {
		return false;
	}
	const auto name = command.mid(1);
	for (const auto &row : Scripting::ScriptCommands(peer)) {
		if (!row.name.compare(name, Qt::CaseInsensitive)) {
			return true;
		}
	}
	return MatchesShortcutByName(peer, command);
}

} // namespace

class DockedTray final
	: public Ui::RpWidget
	, public Ui::AbstractTooltipShower {
public:
	DockedTray(QWidget *parent, DockedCallbacks callbacks);

	void setContent(DockedContent &&content, bool reset);
	void setOverflow(int overflow);
	[[nodiscard]] int desiredHeight();

	QString tooltipText() const override;
	QPoint tooltipPos() const override;
	bool tooltipWindowActive() const override;

protected:
	void paintEvent(QPaintEvent *e) override;
	void resizeEvent(QResizeEvent *e) override;
	void mouseMoveEvent(QMouseEvent *e) override;
	void mousePressEvent(QMouseEvent *e) override;
	void mouseReleaseEvent(QMouseEvent *e) override;
	void wheelEvent(QWheelEvent *e) override;
	void contextMenuEvent(QContextMenuEvent *e) override;
	void leaveEventHook(QEvent *e) override;

private:
	enum class Part {
		None,
		Handle,
		Grid,
		Group,
		AsFile,
		Clear,
		Tile,
		Remove,
		Spoiler,
		More,
		Caption,
		Add,
	};
	struct Hit {
		Part part = Part::None;
		int index = -1;

		friend inline bool operator==(const Hit &, const Hit &) = default;
	};
	struct Cached {
		qint64 key = 0;
		QSize size;
		QImage normal;
		QPixmap blurred;
	};

	[[nodiscard]] bool grid() const;
	[[nodiscard]] int gridCap() const;
	void layout();
	void layoutRow();
	[[nodiscard]] Hit hitTest(QPoint point) const;
	[[nodiscard]] int rowTop() const;
	[[nodiscard]] int step() const;
	[[nodiscard]] QRect tileRect(int index) const;
	[[nodiscard]] QRect stripRect(int slot) const;
	[[nodiscard]] QRect addRect() const;
	[[nodiscard]] bool hasControls(QRect tile) const;
	[[nodiscard]] QRect removeRect(QRect tile) const;
	[[nodiscard]] QRect spoilerRect(QRect tile) const;
	[[nodiscard]] QRect moreRect(QRect tile) const;
	[[nodiscard]] QRect captionRect(QRect tile) const;
	[[nodiscard]] int maxScroll() const;
	[[nodiscard]] int fixedCount() const;
	[[nodiscard]] int dragIndex() const;
	[[nodiscard]] int dragTarget() const;
	[[nodiscard]] QRect dragRect(int index) const;
	void setScroll(int value);
	void updateHover(QPoint point);
	void paintHeader(QPainter &p);
	void paintGridToggle(QPainter &p);
	void paintPill(
		QPainter &p,
		QRect rect,
		const style::IconEmoji &icon,
		const QString &text,
		bool active,
		bool hovered);
	void paintTile(
		QPainter &p,
		const DockedTile &tile,
		int index,
		QRect rect,
		RectParts corners);
	void paintAdd(QPainter &p, QRect rect);
	[[nodiscard]] const QImage &prepared(
		const DockedTile &tile,
		QSize size);
	[[nodiscard]] const QPixmap &blurred(
		const DockedTile &tile,
		QSize size);
	void paintSpoiler(QPainter &p, QRect rect);

	const DockedCallbacks _callbacks;
	DockedContent _content;
	base::flat_map<uint64, Cached> _cache;
	std::unique_ptr<Ui::SpoilerAnimation> _spoiler;
	std::vector<QRect> _rects;
	std::vector<RectParts> _corners;
	QRect _add;
	int _contentWidth = 0;
	int _rowHeight = 0;
	int _cap = 0;
	QRect _titleRect;
	QRect _gridRect;
	QRect _groupRect;
	QRect _asFileRect;
	QRect _clearRect;
	int _scroll = 0;
	Hit _over;
	Hit _pressed;
	QPoint _pressPoint;
	uint64 _dragId = 0;
	QPoint _dragPoint;
	QPoint _dragOffset;

};

namespace {

[[nodiscard]] int HandleHeight() {
	return Scaled(14);
}

[[nodiscard]] int HeaderHeight() {
	return Scaled(32);
}

[[nodiscard]] int ThumbSide() {
	return Scaled(72);
}

[[nodiscard]] int Gap() {
	return Scaled(8);
}

[[nodiscard]] int Padding() {
	return Scaled(16);
}

[[nodiscard]] int PillHeight() {
	return st::sendBoxAlbumGroupSize.height();
}

[[nodiscard]] int PillPaddingLeft() {
	return st::sendBoxAlbumGroupEditInternalSkip;
}

[[nodiscard]] int PillPaddingRight() {
	return st::sendMediaRowSkip;
}

[[nodiscard]] int PillIconSkip() {
	return st::defaultVerticalListSkip;
}

[[nodiscard]] int RowSkip() {
	return st::sendMediaRowSkip;
}

[[nodiscard]] const style::IconEmoji &GroupIcon() {
	return st::ivSummaryTableIcon;
}

[[nodiscard]] const style::IconEmoji &AsFileIcon() {
	return st::dialogsMiniFileIcon;
}

[[nodiscard]] QString GroupText() {
	return Lower(u"Group items"_q);
}

[[nodiscard]] QString AsFileText() {
	return Lower(u"As file"_q);
}

[[nodiscard]] int PillWidth(
		const style::IconEmoji &icon,
		const QString &text) {
	return PillPaddingLeft()
		+ icon.icon.width()
		+ PillIconSkip()
		+ st::normalFont->width(text)
		+ PillPaddingRight();
}

[[nodiscard]] QSize TileDimensions(const DockedTile &tile) {
	const auto size = !tile.dimensions.isEmpty()
		? tile.dimensions
		: !tile.image.isNull()
		? tile.image.size()
		: QSize(ThumbSide(), ThumbSide());
	return QSize(std::max(size.width(), 1), std::max(size.height(), 1));
}

[[nodiscard]] QPainterPath TilePath(QRect rect, RectParts corners) {
	const auto radius = st::roundRadiusLarge;
	auto result = QPainterPath();
	result.addRoundedRect(rect, radius, radius);
	const auto square = [&](RectPart corner, QPoint origin) {
		if (!(corners & corner)) {
			auto patch = QPainterPath();
			patch.addRect(QRect(origin, QSize(radius, radius)));
			result = result.united(patch);
		}
	};
	const auto right = rect.x() + rect.width() - radius;
	const auto bottom = rect.y() + rect.height() - radius;
	square(RectPart::TopLeft, rect.topLeft());
	square(RectPart::TopRight, QPoint(right, rect.y()));
	square(RectPart::BottomLeft, QPoint(rect.x(), bottom));
	square(RectPart::BottomRight, QPoint(right, bottom));
	return result;
}

} // namespace

DockedTray::DockedTray(QWidget *parent, DockedCallbacks callbacks)
: RpWidget(parent)
, _callbacks(std::move(callbacks)) {
	setMouseTracking(true);
	layoutRow();
	resize(width(), desiredHeight());
}

bool DockedTray::grid() const {
	return _content.grid && _content.gridAvailable;
}

int DockedTray::gridCap() const {
	const auto limit = std::min(
		st::sendMediaPreviewSize * 2 / 3,
		window()->height() / 3);
	return std::max(limit, 2 * ThumbSide());
}

int DockedTray::desiredHeight() {
	if (grid() && _cap != gridCap()) {
		layoutRow();
		setScroll(_scroll);
		update();
	}
	return HandleHeight()
		+ HeaderHeight()
		+ (_content.collapsed ? 0 : (RowSkip() + _rowHeight))
		+ RowSkip();
}

QString DockedTray::tooltipText() const {
	if (_over.part == Part::Caption
		&& _over.index >= 0
		&& _over.index < int(_content.tiles.size())) {
		return _content.tiles[_over.index].caption.text;
	}
	return (_over.part != Part::Grid)
		? QString()
		: grid()
		? Lower(u"Show as a strip"_q)
		: Lower(u"Show as the album will look"_q);
}

QPoint DockedTray::tooltipPos() const {
	return QCursor::pos();
}

bool DockedTray::tooltipWindowActive() const {
	return Ui::AppInFocus() && Ui::InFocusChain(window());
}

void DockedTray::setContent(DockedContent &&content, bool reset) {
	const auto was = int(_content.tiles.size());
	const auto wasFirst = _content.tiles.empty()
		? uint64()
		: _content.tiles.front().id;
	const auto wasGrid = grid();
	_content = std::move(content);
	const auto spoilers = ranges::any_of(_content.tiles, &DockedTile::spoiler);
	if (!spoilers) {
		_spoiler = nullptr;
	} else if (!_spoiler) {
		_spoiler = std::make_unique<Ui::SpoilerAnimation>([=] { update(); });
	}
	for (auto i = begin(_cache); i != end(_cache);) {
		const auto found = ranges::find(
			_content.tiles,
			i->first,
			&DockedTile::id) != end(_content.tiles);
		i = found ? (i + 1) : _cache.erase(i);
	}
	if (_dragId && dragIndex() < 0) {
		_dragId = 0;
	}
	if (_pressed.index >= int(_content.tiles.size())) {
		_pressed = Hit();
	}
	if (reset || wasGrid != grid()) {
		_scroll = 0;
		_dragId = 0;
		_pressed = Hit();
	}
	layout();
	layoutRow();
	if (!reset
		&& int(_content.tiles.size()) > was
		&& fixedCount() > 0
		&& _content.tiles.front().id != wasFirst) {
		setScroll(0);
	} else if (!reset && int(_content.tiles.size()) > was) {
		setScroll(maxScroll());
	} else {
		setScroll(_scroll);
	}
	update();
}

void DockedTray::setOverflow(int overflow) {
	if (_content.overflow != overflow) {
		_content.overflow = overflow;
		update();
	}
}

void DockedTray::resizeEvent(QResizeEvent *e) {
	layout();
	setScroll(_scroll);
}

void DockedTray::layout() {
	const auto top = HandleHeight();
	const auto header = HeaderHeight();
	_clearRect = QRect(
		width() - header - Padding() / 2,
		top,
		header,
		header);
	const auto pillTop = top + (header - PillHeight()) / 2;
	const auto skip = st::sendBoxAlbumGroupEditInternalSkip;
	auto right = _clearRect.x() - Scaled(4);
	_asFileRect = QRect();
	_groupRect = QRect();
	_gridRect = QRect();
	if (_content.asFileShown) {
		const auto w = PillWidth(AsFileIcon(), AsFileText());
		_asFileRect = QRect(right - w, pillTop, w, PillHeight());
		right = _asFileRect.x() - skip;
	}
	if (_content.groupShown) {
		const auto w = PillWidth(GroupIcon(), GroupText());
		_groupRect = QRect(right - w, pillTop, w, PillHeight());
		right = _groupRect.x() - skip;
	}
	if (_content.gridAvailable) {
		const auto w = PillHeight();
		_gridRect = QRect(right - w, pillTop, w, PillHeight());
		right = _gridRect.x() - skip;
	}
	_titleRect = QRect(
		Padding(),
		top,
		std::max(right - Padding(), 0),
		header);
}

void DockedTray::layoutRow() {
	const auto count = int(_content.tiles.size());
	_rects.assign(count, QRect());
	_corners.assign(count, RectPart::AllCorners);
	_rowHeight = ThumbSide();
	_cap = grid() ? gridCap() : 0;
	auto x = Padding();
	const auto single = [&](int index) {
		_rects[index] = QRect(x, 0, ThumbSide(), ThumbSide());
		x += step();
	};
	if (!grid()) {
		for (auto i = 0; i != count; ++i) {
			single(i);
		}
	} else {
		for (const auto &segment : _content.segments) {
			const auto from = std::clamp(segment.from, 0, count);
			const auto till = std::clamp(segment.till, from, count);
			if (!segment.album || till - from < 2) {
				for (auto i = from; i != till; ++i) {
					single(i);
				}
				continue;
			}
			auto sizes = std::vector<QSize>();
			for (auto i = from; i != till; ++i) {
				sizes.push_back(TileDimensions(_content.tiles[i]));
			}
			const auto layout = Ui::LayoutMediaGroup(
				sizes,
				st::sendMediaPreviewSize,
				st::historyGroupWidthMin / 2,
				st::historyGroupSkip / 2);
			auto full = QRect();
			for (const auto &item : layout) {
				full = full.united(item.geometry);
			}
			if (full.isEmpty() || int(layout.size()) != till - from) {
				for (auto i = from; i != till; ++i) {
					single(i);
				}
				continue;
			}
			const auto factor = std::min(1., _cap / double(full.height()));
			const auto scale = [&](int value) {
				return int(base::SafeRound(value * factor));
			};
			for (auto i = from; i != till; ++i) {
				const auto &item = layout[i - from];
				const auto &geometry = item.geometry;
				const auto left = scale(geometry.x());
				const auto top = scale(geometry.y());
				_rects[i] = QRect(
					x + left,
					top,
					scale(geometry.x() + geometry.width()) - left,
					scale(geometry.y() + geometry.height()) - top);
				_corners[i] = Ui::GetCornersFromSides(item.sides);
			}
			_rowHeight = std::max(_rowHeight, scale(full.height()));
			x += scale(full.width()) + Gap();
		}
	}
	_add = QRect(x, 0, ThumbSide(), ThumbSide());
	_contentWidth = x + ThumbSide() + Padding();
}

int DockedTray::rowTop() const {
	return HandleHeight() + HeaderHeight() + RowSkip();
}

int DockedTray::step() const {
	return ThumbSide() + Gap();
}

QRect DockedTray::tileRect(int index) const {
	return (index >= 0 && index < int(_rects.size()))
		? _rects[index].translated(-_scroll, rowTop())
		: QRect();
}

QRect DockedTray::stripRect(int slot) const {
	return QRect(
		Padding() + slot * step() - _scroll,
		rowTop(),
		ThumbSide(),
		ThumbSide());
}

QRect DockedTray::addRect() const {
	return _add.translated(-_scroll, rowTop());
}

bool DockedTray::hasControls(QRect tile) const {
	const auto min = Scaled(56);
	return (tile.width() >= min) && (tile.height() >= min);
}

QRect DockedTray::removeRect(QRect tile) const {
	const auto size = Scaled(20);
	const auto skip = Scaled(4);
	return QRect(
		tile.x() + tile.width() - skip - size,
		tile.y() + skip,
		size,
		size);
}

QRect DockedTray::spoilerRect(QRect tile) const {
	const auto size = Scaled(24);
	const auto skip = Scaled(4);
	return QRect(
		tile.x() + skip,
		tile.y() + tile.height() - skip - size,
		size,
		size);
}

QRect DockedTray::moreRect(QRect tile) const {
	const auto size = Scaled(24);
	const auto skip = Scaled(4);
	return QRect(
		tile.x() + tile.width() - skip - size,
		tile.y() + tile.height() - skip - size,
		size,
		size);
}

QRect DockedTray::captionRect(QRect tile) const {
	const auto size = Scaled(24);
	const auto skip = Scaled(4);
	return QRect(tile.x() + skip, tile.y() + skip, size, size);
}

int DockedTray::maxScroll() const {
	return std::max(_contentWidth - width(), 0);
}

void DockedTray::setScroll(int value) {
	const auto clamped = std::clamp(value, 0, maxScroll());
	if (_scroll != clamped) {
		_scroll = clamped;
		update();
	}
}

int DockedTray::fixedCount() const {
	return (!_content.tiles.empty() && _content.tiles.front().sticker)
		? 1
		: 0;
}

int DockedTray::dragIndex() const {
	if (!_dragId) {
		return -1;
	}
	const auto i = ranges::find(_content.tiles, _dragId, &DockedTile::id);
	return (i != end(_content.tiles)) ? int(i - begin(_content.tiles)) : -1;
}

int DockedTray::dragTarget() const {
	const auto count = int(_content.tiles.size());
	if (count < 1) {
		return 0;
	}
	const auto fixed = std::min(fixedCount(), count - 1);
	if (grid()) {
		for (auto i = fixed; i != count; ++i) {
			if (tileRect(i).contains(_dragPoint)) {
				return i;
			}
		}
		return dragIndex();
	}
	const auto left = _dragPoint.x() - _dragOffset.x();
	const auto position = left + _scroll - Padding() + step() / 2;
	const auto slot = (position < 0) ? 0 : (position / step());
	return std::clamp(slot, fixed, count - 1);
}

QRect DockedTray::dragRect(int index) const {
	auto result = tileRect(index);
	result.moveTopLeft(_dragPoint - _dragOffset);
	if (!grid()) {
		result.moveTop(rowTop());
	}
	return result;
}

DockedTray::Hit DockedTray::hitTest(QPoint point) const {
	if (point.y() < HandleHeight() || _titleRect.contains(point)) {
		return { Part::Handle };
	} else if (_gridRect.contains(point)) {
		return { Part::Grid };
	} else if (_groupRect.contains(point)) {
		return { Part::Group };
	} else if (_asFileRect.contains(point)) {
		return { Part::AsFile };
	} else if (_clearRect.contains(point)) {
		return { Part::Clear };
	} else if (_content.collapsed) {
		return {};
	}
	const auto count = int(_content.tiles.size());
	for (auto i = 0; i != count; ++i) {
		const auto rect = tileRect(i);
		if (!rect.contains(point)) {
			continue;
		} else if (removeRect(rect).contains(point)) {
			return { Part::Remove, i };
		} else if (!hasControls(rect)) {
			return { Part::Tile, i };
		} else if (!_content.tiles[i].caption.text.isEmpty()
			&& captionRect(rect).contains(point)) {
			return { Part::Caption, i };
		} else if (_content.tiles[i].spoilerAllowed
			&& spoilerRect(rect).contains(point)) {
			return { Part::Spoiler, i };
		} else if (!_content.tiles[i].loading
			&& !_content.tiles[i].sticker
			&& moreRect(rect).contains(point)) {
			return { Part::More, i };
		}
		return { Part::Tile, i };
	}
	if (addRect().contains(point)) {
		return { Part::Add };
	}
	return {};
}

void DockedTray::updateHover(QPoint point) {
	const auto hit = hitTest(point);
	if (_over != hit) {
		const auto tips = [](Part part) {
			return (part == Part::Grid) || (part == Part::Caption);
		};
		const auto wasTip = tips(_over.part);
		_over = hit;
		setCursor((hit.part == Part::None)
			? style::cur_default
			: style::cur_pointer);
		if (tips(hit.part)) {
			Ui::Tooltip::Show(1000, this);
		} else if (wasTip) {
			Ui::Tooltip::Hide();
		}
		update();
	}
}

void DockedTray::mouseMoveEvent(QMouseEvent *e) {
	const auto point = e->pos();
	if (!_dragId
		&& _pressed.part == Part::Tile
		&& _pressed.index < int(_content.tiles.size())
		&& !_content.tiles[_pressed.index].sticker
		&& ((point - _pressPoint).manhattanLength()
			>= QApplication::startDragDistance())) {
		_dragId = _content.tiles[_pressed.index].id;
	}
	if (_dragId) {
		_dragPoint = point;
		if (point.x() < Padding()) {
			setScroll(_scroll - Scaled(8));
		} else if (point.x() > width() - Padding()) {
			setScroll(_scroll + Scaled(8));
		}
		update();
		return;
	}
	updateHover(point);
}

void DockedTray::mousePressEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	_pressPoint = e->pos();
	_pressed = hitTest(_pressPoint);
	if (_pressed.part == Part::Tile) {
		const auto rect = tileRect(_pressed.index);
		_dragOffset = _pressPoint - rect.topLeft();
		_dragPoint = _pressPoint;
	}
}

void DockedTray::mouseReleaseEvent(QMouseEvent *e) {
	if (e->button() != Qt::LeftButton) {
		return;
	}
	const auto pressed = base::take(_pressed);
	if (_dragId) {
		const auto from = dragIndex();
		const auto to = dragTarget();
		_dragId = 0;
		update();
		updateHover(e->pos());
		if (from >= 0 && to >= 0 && from != to && _callbacks.move) {
			_callbacks.move(from, to);
		}
		return;
	}
	const auto hit = hitTest(e->pos());
	if (hit != pressed) {
		return;
	}
	const auto id = (hit.index >= 0 && hit.index < int(_content.tiles.size()))
		? _content.tiles[hit.index].id
		: uint64();
	switch (hit.part) {
	case Part::Handle: _callbacks.collapse(); break;
	case Part::Grid: _callbacks.grid(); break;
	case Part::Group: _callbacks.group(); break;
	case Part::AsFile: _callbacks.asFile(); break;
	case Part::Clear: _callbacks.clear(); break;
	case Part::Remove: _callbacks.remove(id); break;
	case Part::Spoiler: _callbacks.spoiler(id); break;
	case Part::Add: _callbacks.add(); break;
	case Part::More: _callbacks.menu(id, QCursor::pos()); break;
	case Part::Caption: _callbacks.caption(id); break;
	case Part::Tile:
		if (_content.tiles[hit.index].editable) {
			_callbacks.edit(id);
		}
		break;
	case Part::None: break;
	}
}

void DockedTray::contextMenuEvent(QContextMenuEvent *e) {
	const auto hit = hitTest(e->pos());
	if (_dragId
		|| hit.index < 0
		|| hit.index >= int(_content.tiles.size())
		|| _content.tiles[hit.index].sticker) {
		return;
	}
	_pressed = Hit();
	_callbacks.menu(_content.tiles[hit.index].id, e->globalPos());
	e->accept();
}

void DockedTray::wheelEvent(QWheelEvent *e) {
	if (_content.collapsed || !maxScroll()) {
		e->ignore();
		return;
	}
	const auto delta = e->angleDelta();
	const auto value = (std::abs(delta.x()) > std::abs(delta.y()))
		? delta.x()
		: delta.y();
	setScroll(_scroll - (value * step()) / 120);
	e->accept();
}

void DockedTray::leaveEventHook(QEvent *e) {
	if (_over.part == Part::Grid || _over.part == Part::Caption) {
		Ui::Tooltip::Hide();
	}
	if (!_dragId && _over != Hit()) {
		_over = Hit();
		update();
	}
}

const QImage &DockedTray::prepared(const DockedTile &tile, QSize size) {
	auto &cached = _cache[tile.id];
	const auto key = tile.image.cacheKey();
	if (cached.key != key || cached.size != size || cached.normal.isNull()) {
		const auto ratio = style::DevicePixelRatio();
		const auto target = size * ratio;
		auto scaled = tile.image.scaled(
			target,
			(tile.sticker
				? Qt::KeepAspectRatio
				: Qt::KeepAspectRatioByExpanding),
			Qt::SmoothTransformation);
		if (tile.sticker) {
			auto canvas = QImage(target, QImage::Format_ARGB32_Premultiplied);
			canvas.fill(Qt::transparent);
			{
				auto q = QPainter(&canvas);
				q.drawImage(
					(target.width() - scaled.width()) / 2,
					(target.height() - scaled.height()) / 2,
					scaled);
			}
			scaled = std::move(canvas);
		} else {
			scaled = scaled.copy(
				(scaled.width() - target.width()) / 2,
				(scaled.height() - target.height()) / 2,
				target.width(),
				target.height()
			).convertToFormat(QImage::Format_ARGB32_Premultiplied);
		}
		scaled.setDevicePixelRatio(ratio);
		cached = Cached{
			.key = key,
			.size = size,
			.normal = std::move(scaled),
		};
	}
	return cached.normal;
}

const QPixmap &DockedTray::blurred(const DockedTile &tile, QSize size) {
	const auto &normal = prepared(tile, size);
	auto &cached = _cache[tile.id];
	if (cached.blurred.isNull()) {
		cached.blurred = Ui::BlurredPreviewFromPixmap(
			Ui::PixmapFromImage(QImage(normal)),
			RectPart::None);
	}
	return cached.blurred;
}

void DockedTray::paintSpoiler(QPainter &p, QRect rect) {
	if (!_spoiler) {
		return;
	}
	const auto paused = On(PowerSaving::kChatSpoiler)
		|| !window()->isActiveWindow();
	Ui::FillSpoilerRect(
		p,
		rect,
		Ui::DefaultImageSpoiler().frame(
			_spoiler->index(crl::now(), paused)));
}

void DockedTray::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);
	p.fillRect(e->rect(), st::historyReplyBg);
	p.fillRect(0, 0, width(), st::lineWidth, st::shadowFg);
	{
		auto hq = PainterHighQualityEnabler(p);
		const auto w = Scaled(32);
		const auto h = Scaled(4);
		p.setPen(Qt::NoPen);
		p.setBrush((_over.part == Part::Handle)
			? st::historyComposeIconFgOver
			: st::historyComposeIconFg);
		p.setOpacity(0.5);
		p.drawRoundedRect(
			QRect((width() - w) / 2, Scaled(6), w, h),
			h / 2.,
			h / 2.);
		p.setOpacity(1.);
	}
	paintHeader(p);
	if (_content.collapsed) {
		return;
	}
	p.setClipRect(0, rowTop(), width(), _rowHeight + RowSkip());
	const auto count = int(_content.tiles.size());
	const auto dragging = dragIndex();
	const auto target = (dragging >= 0) ? dragTarget() : -1;
	for (auto i = 0; i != count; ++i) {
		if (i == dragging) {
			continue;
		}
		auto rect = tileRect(i);
		if (dragging >= 0 && !grid()) {
			auto slot = i;
			if (dragging < target && i > dragging && i <= target) {
				--slot;
			} else if (dragging > target && i >= target && i < dragging) {
				++slot;
			}
			rect = stripRect(slot);
		}
		paintTile(p, _content.tiles[i], i, rect, _corners[i]);
		if (dragging >= 0 && grid() && i == target) {
			auto hq = PainterHighQualityEnabler(p);
			auto pen = st::activeButtonBg->p;
			pen.setWidthF(Scaled(2));
			p.setPen(pen);
			p.setBrush(Qt::NoBrush);
			p.drawPath(TilePath(
				rect.marginsRemoved({ 1, 1, 1, 1 }),
				_corners[i]));
		}
	}
	paintAdd(p, addRect());
	if (dragging >= 0) {
		p.setOpacity(0.85);
		paintTile(
			p,
			_content.tiles[dragging],
			dragging,
			dragRect(dragging),
			RectPart::AllCorners);
		p.setOpacity(1.);
	}
}

void DockedTray::paintHeader(QPainter &p) {
	const auto &font = st::semiboldFont;
	const auto &sub = st::normalFont;
	const auto top = _titleRect.y() + (_titleRect.height() - font->height) / 2;
	const auto available = _titleRect.width();
	const auto title = font->elided(_content.title, available);
	p.setPen(st::windowFg);
	p.setFont(font);
	Ui::DrawTextLeft(p, _titleRect.x(), top, width(), title);
	auto used = font->width(title);
	auto parts = QStringList();
	if (!_content.size.isEmpty()) {
		parts.push_back(_content.size);
	}
	if (_content.price > 0) {
		parts.push_back(Lower(Plural(
			u"%1 star"_q,
			u"%1 stars"_q,
			_content.price)).arg(_content.price));
	}
	const auto size = parts.isEmpty()
		? QString()
		: (u" \u00B7 "_q + parts.join(u" \u00B7 "_q));
	if (!size.isEmpty() && used + sub->width(size) <= available) {
		p.setPen(st::windowSubTextFg);
		p.setFont(sub);
		Ui::DrawTextLeft(
			p,
			_titleRect.x() + used,
			top + font->ascent - sub->ascent,
			width(),
			size);
		used += sub->width(size);
	}
	if (_content.overflow > 0) {
		const auto over = u" \u2212"_q + QString::number(_content.overflow);
		if (used + sub->width(over) <= available) {
			p.setPen(st::boxTextFgError);
			p.setFont(sub);
			Ui::DrawTextLeft(
				p,
				_titleRect.x() + used,
				top + font->ascent - sub->ascent,
				width(),
				over);
		}
	}
	if (!_gridRect.isEmpty()) {
		paintGridToggle(p);
	}
	if (!_groupRect.isEmpty()) {
		paintPill(
			p,
			_groupRect,
			GroupIcon(),
			GroupText(),
			_content.group,
			_over.part == Part::Group);
	}
	if (!_asFileRect.isEmpty()) {
		paintPill(
			p,
			_asFileRect,
			AsFileIcon(),
			AsFileText(),
			_content.asFile,
			_over.part == Part::AsFile);
	}
	const auto &cancel = st::historyReplyCancel;
	const auto &icon = (_over.part == Part::Clear)
		? cancel.iconOver
		: cancel.icon;
	icon.paint(
		p,
		_clearRect.x() + (_clearRect.width() - icon.width()) / 2,
		_clearRect.y() + (_clearRect.height() - icon.height()) / 2,
		width());
}

void DockedTray::paintGridToggle(QPainter &p) {
	const auto hovered = (_over.part == Part::Grid);
	if (hovered) {
		auto hq = PainterHighQualityEnabler(p);
		const auto radius = _gridRect.height() / 2.;
		p.setPen(Qt::NoPen);
		p.setBrush(st::windowBgOver);
		p.drawRoundedRect(_gridRect, radius, radius);
	}
	const auto &icon = grid()
		? st::ivEditorMediaToSlideshowIcon
		: st::ivEditorMediaToCollageIcon;
	icon.paintInCenter(
		p,
		_gridRect,
		(hovered ? st::windowFg : st::windowSubTextFg)->c);
}

void DockedTray::paintPill(
		QPainter &p,
		QRect rect,
		const style::IconEmoji &icon,
		const QString &text,
		bool active,
		bool hovered) {
	auto hq = PainterHighQualityEnabler(p);
	const auto radius = rect.height() / 2.;
	if (active) {
		p.setPen(Qt::NoPen);
		p.setBrush(st::lightButtonBgOver);
	} else {
		auto pen = st::windowSubTextFg->p;
		pen.setWidthF(st::lineWidth);
		p.setPen(pen);
		p.setBrush(hovered ? st::windowBgOver : st::historyReplyBg);
	}
	const auto half = st::lineWidth / 2.;
	p.drawRoundedRect(
		QRectF(rect).marginsRemoved({ half, half, half, half }),
		radius,
		radius);
	const auto fg = active ? st::lightButtonFg : st::windowFg;
	const auto iconLeft = rect.x() + PillPaddingLeft();
	icon.icon.paint(
		p,
		iconLeft,
		rect.y() + (rect.height() - icon.icon.height()) / 2,
		width(),
		fg->c);
	p.setPen(fg);
	p.setFont(st::normalFont);
	Ui::DrawTextLeft(
		p,
		iconLeft + icon.icon.width() + PillIconSkip(),
		rect.y() + (rect.height() - st::normalFont->height) / 2,
		width(),
		text);
}

void DockedTray::paintTile(
		QPainter &p,
		const DockedTile &tile,
		int index,
		QRect rect,
		RectParts corners) {
	auto hq = PainterHighQualityEnabler(p);
	p.save();
	p.setClipPath(TilePath(rect, corners), Qt::IntersectClip);
	if (!tile.image.isNull() && tile.spoiler) {
		p.drawPixmap(rect, blurred(tile, rect.size()));
	} else if (!tile.image.isNull()) {
		p.drawImage(rect, prepared(tile, rect.size()));
	} else if (tile.sticker) {
		p.fillRect(rect, st::windowBgOver);
	} else {
		p.fillRect(rect, st::windowBgOver);
		const auto extension = QFileInfo(tile.name).suffix().toUpper();
		const auto skip = Scaled(6);
		const auto inner = rect.marginsRemoved({ skip, skip, skip, skip });
		p.setPen(st::windowSubTextFg);
		p.setFont(st::semiboldFont);
		p.drawText(
			inner,
			st::semiboldFont->elided(
				extension.isEmpty() ? Lower(u"File"_q) : extension,
				inner.width()),
			style::al_center);
		p.setFont(st::normalFont);
		p.drawText(
			inner,
			st::normalFont->elided(tile.name, inner.width()),
			style::al_bottom);
	}
	if (tile.spoiler) {
		paintSpoiler(p, rect);
	}
	if (tile.loading) {
		p.fillRect(rect, st::msgDateImgBg);
	} else if (hasControls(rect)) {
		if (tile.large && tile.caption.text.isEmpty()) {
			Ui::PaintHighQualityBadge(
				p,
				st::defaultComposeControls,
				rect,
				RectPart::TopLeft);
		}
		if (tile.ttl) {
			Ui::PaintMediaTtlBadge(p, rect, tile.ttl);
		}
		if (tile.quality) {
			Ui::PaintVideoQualityBadge(p, rect, tile.quality);
		}
	}
	p.restore();

	const auto overTile = (_over.index == index) && !_dragId;
	const auto remove = removeRect(rect);
	p.setPen(Qt::NoPen);
	p.setBrush((overTile && _over.part == Part::Remove)
		? st::msgDateImgBgOver
		: st::msgDateImgBg);
	p.drawEllipse(remove);
	auto pen = st::msgDateImgFg->p;
	pen.setWidthF(Scaled(2) * 0.75);
	pen.setCapStyle(Qt::RoundCap);
	p.setPen(pen);
	const auto cross = remove.width() / 4.;
	const auto center = QRectF(remove).center();
	p.drawLine(
		center + QPointF(-cross, -cross),
		center + QPointF(cross, cross));
	p.drawLine(
		center + QPointF(cross, -cross),
		center + QPointF(-cross, cross));

	if (!hasControls(rect)) {
		return;
	}
	if (!tile.caption.text.isEmpty()) {
		const auto badge = captionRect(rect);
		p.setPen(Qt::NoPen);
		p.setBrush((overTile && _over.part == Part::Caption)
			? st::msgDateImgBgOver
			: st::msgDateImgBg);
		p.drawEllipse(badge);
		st::menuIconCaptionShow.paintInCenter(
			p,
			badge,
			st::msgDateImgFg->c);
	}
	if (overTile && !tile.loading && !tile.sticker) {
		const auto more = moreRect(rect);
		p.setPen(Qt::NoPen);
		p.setBrush((_over.part == Part::More)
			? st::msgDateImgBgOver
			: st::msgDateImgBg);
		p.drawEllipse(more);
		st::sendBoxAlbumButtonMediaMore.paintInCenter(p, more);
	}

	if (tile.spoilerAllowed) {
		const auto spoiler = spoilerRect(rect);
		const auto over = overTile && (_over.part == Part::Spoiler);
		p.setPen(Qt::NoPen);
		p.setBrush(tile.spoiler
			? st::activeButtonBg
			: over
			? st::msgDateImgBgOver
			: st::msgDateImgBg);
		p.drawEllipse(spoiler);
		const auto &icon = st::menuIconSpoiler;
		icon.paint(
			p,
			spoiler.x() + (spoiler.width() - icon.width()) / 2,
			spoiler.y() + (spoiler.height() - icon.height()) / 2,
			width(),
			(tile.spoiler ? st::activeButtonFg : st::msgDateImgFg)->c);
	}
}

void DockedTray::paintAdd(QPainter &p, QRect rect) {
	auto hq = PainterHighQualityEnabler(p);
	const auto over = (_over.part == Part::Add);
	auto pen = st::windowSubTextFg->p;
	pen.setWidthF(st::lineWidth);
	pen.setStyle(Qt::DashLine);
	p.setPen(pen);
	p.setBrush(over ? st::windowBgOver : st::historyReplyBg);
	const auto half = st::lineWidth / 2.;
	p.drawRoundedRect(
		QRectF(rect).marginsRemoved({ half, half, half, half }),
		st::roundRadiusLarge,
		st::roundRadiusLarge);
	auto plus = st::windowSubTextFg->p;
	plus.setWidthF(Scaled(2) * 0.75);
	plus.setCapStyle(Qt::RoundCap);
	p.setPen(plus);
	const auto size = Scaled(7);
	const auto center = QPointF(
		rect.x() + rect.width() / 2.,
		rect.y() + rect.height() / 2. - Scaled(8));
	p.drawLine(center - QPointF(size, 0), center + QPointF(size, 0));
	p.drawLine(center - QPointF(0, size), center + QPointF(0, size));
	p.setPen(st::windowSubTextFg);
	p.setFont(st::normalFont);
	p.drawText(
		QRect(
			rect.x(),
			int(center.y()) + size + Scaled(4),
			rect.width(),
			st::normalFont->height),
		Lower(u"Add"_q),
		style::al_top);
}

ComposeDocked::ComposeDocked(ComposeDockedDescriptor &&descriptor)
: _session(&descriptor.show->session())
, _field(descriptor.field)
, _show(std::move(descriptor.show))
, _thread(std::move(descriptor.thread))
, _editing(std::move(descriptor.editing))
, _changed(std::move(descriptor.changed))
, _attach(std::move(descriptor.attach))
, _send(std::move(descriptor.send))
, _sendSticker(std::move(descriptor.sendSticker))
, _sendMenuDetails(std::move(descriptor.sendMenuDetails))
, _scheduled(descriptor.scheduled)
, _tray(base::make_unique_q<DockedTray>(
	descriptor.parent,
	DockedCallbacks{
		.remove = [=](uint64 id) {
			Docked(_session).remove(currentKey(), id);
		},
		.spoiler = [=](uint64 id) {
			Docked(_session).toggleSpoiler(currentKey(), id);
		},
		.move = [=](int from, int to) {
			const auto key = currentKey();
			auto &store = Docked(_session);
			const auto shift = store.sticker(key) ? 1 : 0;
			store.move(key, from - shift, std::max(to - shift, 0));
		},
		.add = [=] {
			if (_attach) {
				_attach();
			}
		},
		.clear = [=] {
			Docked(_session).discard(currentKey());
		},
		.collapse = [=] {
			Docked(_session).toggleCollapsed(currentKey());
		},
		.group = [=] {
			Docked(_session).toggleGroup(currentKey());
		},
		.asFile = [=] {
			Docked(_session).toggleAsFile(currentKey(), _show);
		},
		.grid = [] {
			SetDockedGrid(!DockedGrid());
		},
		.edit = [=](uint64 id) {
			edit(id);
		},
		.menu = [=](uint64 id, QPoint position) {
			showMenu(id, position);
		},
		.caption = [=](uint64 id) {
			editCaption(id);
		},
	})) {
	setupTray();
}

ComposeDocked::~ComposeDocked() = default;

void ComposeDocked::setupTray() {
	_tray->hide();
	Docked(_session).changes(
	) | rpl::filter([=](DockedKey key) {
		return (key == currentKey());
	}) | rpl::on_next([=] {
		_dirty = true;
		refreshAndNotify();
	}, _tray->lifetime());
	DockedAttachmentsChanges(
	) | rpl::on_next([=] {
		_dirty = true;
		refreshAndNotify();
	}, _tray->lifetime());
	DockedGridChanges(
	) | rpl::on_next([=] {
		_dirty = true;
		refreshAndNotify();
	}, _tray->lifetime());
	_field->shownValue(
	) | rpl::skip(1) | rpl::on_next([=] {
		refreshAndNotify();
	}, _tray->lifetime());
	_field->changes(
	) | rpl::on_next([=] {
		refreshOverflow();
	}, _tray->lifetime());
}

void ComposeDocked::refreshOverflow() {
	const auto limit = Data::PremiumLimits(_session).captionLengthCurrent();
	const auto field = int(_field->getLastText().size()) - limit;
	_tray->setOverflow(std::max({
		field,
		Docked(_session).captionOverflow(currentKey()),
		0,
	}));
}

DockedKey ComposeDocked::currentKey() const {
	const auto thread = _thread();
	return thread
		? DockedKey{ DraftsThread::From(thread), _scheduled }
		: DockedKey();
}

bool ComposeDocked::shown() const {
	if (!DockedAttachments() || _field->isHidden() || _editing()) {
		return false;
	}
	const auto key = currentKey();
	const auto tray = key ? Docked(_session).find(key) : nullptr;
	return tray && !Empty(*tray);
}

bool ComposeDocked::hasFiles() const {
	return shown();
}

bool ComposeDocked::refresh() {
	const auto visible = shown();
	const auto key = currentKey();
	const auto wasHeight = _tray->isHidden() ? 0 : _tray->height();
	if (visible && (_dirty || _contentKey != key)) {
		const auto tray = Docked(_session).find(key);
		const auto peer = _session->data().peerLoaded(key.thread.peer);
		const auto slowmode = peer
			&& bool(DefaultLimitsForPeer(peer) & SendFilesAllow::OnlyOne);
		const auto reset = (_contentKey != key);
		_dirty = false;
		_contentKey = key;
		_tray->setContent(BuildContent(*tray, slowmode), reset);
		refreshOverflow();
		Docked(_session).attachShow(key, _show);
		if (ranges::any_of(tray->items, [](const Item &item) {
			return (item.stage == Stage::Restored);
		})) {
			InvokeQueued(_tray.get(), [=] {
				Docked(_session).materialize(key);
			});
		}
	}
	if (visible) {
		const auto desired = _tray->desiredHeight();
		if (_tray->height() != desired) {
			_tray->resize(_tray->width(), desired);
		}
	}
	if (_tray->isHidden() == visible) {
		_tray->setVisible(visible);
	}
	const auto nowHeight = visible ? _tray->height() : 0;
	return (nowHeight != wasHeight);
}

void ComposeDocked::refreshAndNotify() {
	refresh();
	if (_changed) {
		_changed();
	}
}

int ComposeDocked::height() {
	if (refresh() && !_relayoutQueued) {
		_relayoutQueued = true;
		InvokeQueued(_tray.get(), [=] {
			_relayoutQueued = false;
			if (_changed) {
				_changed();
			}
		});
	}
	return _tray->isHidden() ? 0 : _tray->height();
}

void ComposeDocked::move(int width, int bottom) {
	const auto height = this->height();
	if (height > 0) {
		_tray->setGeometry(0, bottom - height, width, height);
	}
}

void ComposeDocked::edit(uint64 id) {
	const auto key = currentKey();
	auto &store = Docked(_session);
	const auto kind = store.editKind(key, id);
	auto copy = (kind != EditKind::None) ? store.copy(key, id) : nullptr;
	if (!copy) {
		return;
	}
	if (kind == EditKind::Photo) {
		const auto file = std::shared_ptr<Ui::PreparedFile>(std::move(copy));
		Editor::OpenWithPreparedFile(
			_tray.get(),
			_show,
			file.get(),
			st::sendMediaPreviewSize,
			crl::guard(_tray.get(), [=](bool ok) {
				if (ok) {
					Docked(_session).applyEdited(
						key,
						id,
						std::move(*file),
						true);
				}
			}),
			PhotoSideLimit(true),
			QSize(),
			true);
		return;
	}
	const auto list = std::make_shared<Ui::PreparedList>();
	list->files.push_back(std::move(*copy));
	Editor::OpenWithPreparedVideoFile(
		_tray.get(),
		_show,
		list.get(),
		0,
		st::sendMediaPreviewSize,
		crl::guard(_tray.get(), [=](bool ok) {
			if (ok && !list->files.empty()) {
				Docked(_session).applyEdited(
					key,
					id,
					std::move(list->files.front()),
					false);
			}
		}),
		PhotoSideLimit(true));
}

void ComposeDocked::editCover(uint64 id) {
	const auto key = currentKey();
	const auto show = _show;
	const auto session = _session;
	const auto guard = _tray.get();
	FileDialog::GetOpenPath(
		guard,
		tr::lng_choose_cover(tr::now),
		FileDialog::ImagesFilter(),
		crl::guard(guard, [=](FileDialog::OpenResult &&result) {
			const auto checkResult = [=](const Ui::PreparedList &list) {
				if (list.files.empty()) {
					return true;
				} else if (list.files.front().type != FileType::Photo) {
					ShowTeleToast(show, tr::lng_choose_cover_bad(tr::now));
					return false;
				}
				return true;
			};
			const auto showError = [=](tr::phrase<> text) {
				ShowTeleToast(show, text(tr::now));
			};
			auto list = Storage::PreparedFileFromFilesDialog(
				std::move(result),
				checkResult,
				showError,
				st::sendMediaPreviewSize,
				session->premium());
			const auto file = Docked(session).file(key, id);
			const auto video = file ? LookupVideo(*file) : nullptr;
			if (!list || list->files.empty() || !video) {
				return;
			}
			const auto size = video->thumbnail.size();
			const auto cover = std::make_shared<Ui::PreparedFile>(
				std::move(list->files.front()));
			Editor::OpenWithPreparedFile(
				guard,
				show,
				cover.get(),
				st::sendMediaPreviewSize,
				crl::guard(guard, [=](bool ok) {
					if (ok) {
						Docked(session).setCover(
							key,
							id,
							std::make_unique<Ui::PreparedFile>(
								std::move(*cover)));
					}
				}),
				PhotoSideLimit(true),
				size);
		}));
}

void ComposeDocked::showMenu(uint64 id, QPoint position) {
	const auto key = currentKey();
	auto &store = Docked(_session);
	_menu = base::make_unique_q<Ui::PopupMenu>(
		_tray.get(),
		st::popupMenuWithIcons);
	const auto menu = _menu.get();
	if (const auto file = store.file(key, id)) {
		const auto compress = store.compressed(key);
		const auto kind = store.editKind(key, id);
		if (kind != EditKind::None) {
			menu->addAction(
				((kind == EditKind::Photo)
					? tr::lng_context_draw(tr::now)
					: tr::lng_context_edit_video(tr::now)),
				[=] { edit(id); },
				&st::menuIconDraw);
		}
		if (CanSpoiler(*file, compress)) {
			Menu::AddCheckedAction(
				menu,
				tr::lng_context_spoiler_effect(tr::now),
				[=] { Docked(_session).toggleSpoiler(key, id); },
				&st::menuIconSpoiler,
				file->spoiler);
		}
		AddSendAsGifAction(menu, *file, compress, store.album(key), [=] {
			Docked(_session).toggleGif(key, id, _show);
		});
		const auto session = _session;
		AddDockedVoiceAction(menu, _show, _tray.get(), _thread, *file, [=] {
			Docked(session).remove(key, id);
		});
		if (store.canEditCover(key, id)) {
			menu->addAction(
				tr::lng_context_edit_cover(tr::now),
				[=] { editCover(id); },
				&st::menuIconEdit);
			if (file->videoCover) {
				menu->addAction(
					tr::lng_context_clear_cover(tr::now),
					[=] { Docked(_session).clearCover(key, id); },
					&st::menuIconCancel);
			}
		}
	}
	if (store.file(key, id)) {
		menu->addAction(tr::lng_attach_replace(tr::now), [=] {
			replace(id);
		}, &st::menuIconReplace);
	}
	if (store.canRename(key, id)) {
		menu->addAction(tr::lng_rename_file(tr::now), [=] {
			rename(id);
		}, &st::menuIconEdit);
	}
	if (store.canSetTtl(key, id)) {
		const auto current = store.file(key, id)
			? store.file(key, id)->ttlSeconds
			: crl::time();
		auto submenu = std::make_unique<Ui::PopupMenu>(menu, menu->st());
		const auto choose = [=](crl::time ttl) {
			Docked(_session).setTtl(key, id, ttl);
		};
		const auto add = [&](const QString &label, crl::time value) {
			submenu->addAction(
				label,
				[=] { choose(value); },
				(current == value) ? &st::mediaPlayerMenuCheck : nullptr);
		};
		add(tr::lng_ttl_period_once(tr::now), Data::kTimeToLiveSingleView);
		add(tr::lng_seconds(tr::now, lt_count, 3), 3);
		add(tr::lng_seconds(tr::now, lt_count, 10), 10);
		add(tr::lng_seconds(tr::now, lt_count, 30), 30);
		add(tr::lng_ttl_period_keep(tr::now), 0);
		const auto custom = (current > 0)
			&& (current != Data::kTimeToLiveSingleView)
			&& (current != 3)
			&& (current != 10)
			&& (current != 30);
		const auto show = _show;
		const auto chooseCustom = crl::guard(_tray.get(), [=] {
			auto values = std::vector<TimeId>();
			auto phrases = std::vector<QString>();
			for (auto i = 1; i != 61; ++i) {
				values.push_back(i);
				phrases.push_back(tr::lng_seconds(tr::now, lt_count, i));
			}
			const auto initial = custom ? int(current) : 10;
			show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
				box->setTitle(tr::lng_ttl_period_menu());
				const auto take = Ui::TimePickerBox(
					box,
					values,
					phrases,
					initial);
				box->addButton(tr::lng_settings_save(), [=] {
					const auto value = take();
					box->closeBox();
					choose(value);
				});
				box->addButton(tr::lng_cancel(), [=] {
					box->closeBox();
				});
			}));
		});
		submenu->addAction(
			(custom
				? tr::lng_ttl_period_custom_value(
					tr::now,
					lt_time,
					tr::lng_seconds_tiny(tr::now, lt_count, current))
				: tr::lng_ttl_period_custom(tr::now)),
			chooseCustom,
			custom ? &st::mediaPlayerMenuCheck : nullptr);
		submenu->addSeparator();
		submenu->addAction(base::make_unique_q<Ui::Menu::MultilineAction>(
			submenu->menu(),
			submenu->st().menu,
			st::historyHasCustomEmoji,
			st::historyHasCustomEmojiPosition,
			TextWithEntities{ tr::lng_ttl_period_hint(tr::now) }));
		menu->addAction(
			tr::lng_ttl_period_menu(tr::now),
			std::move(submenu),
			&st::menuIconTTL);
	}
	if (store.firstId(key) == id) {
		menu->addAction(Lower(u"Edit caption"_q), [=] {
			_field->setFocus();
		}, &st::menuIconCaptionShow);
	} else if (const auto caption = store.caption(key, id)) {
		menu->addAction(
			(caption->text.isEmpty()
				? Lower(u"Add caption"_q)
				: Lower(u"Edit caption"_q)),
			[=] { editCaption(id); },
			&st::menuIconCaptionShow);
	}
	menu->addAction(
		Lower(u"Remove"_q),
		[=] { Docked(_session).remove(key, id); },
		&st::menuIconDelete);
	menu->popup(position);
}

void ComposeDocked::replace(uint64 id) {
	const auto key = currentKey();
	const auto show = _show;
	const auto session = _session;
	const auto guard = _tray.get();
	FileDialog::GetOpenPath(
		guard,
		tr::lng_choose_file(tr::now),
		FileDialog::AllOrImagesFilter(),
		crl::guard(guard, [=](FileDialog::OpenResult &&result) {
			const auto showError = [=](tr::phrase<> text) {
				ShowTeleToast(show, text(tr::now));
			};
			auto list = Storage::PreparedFileFromFilesDialog(
				std::move(result),
				[](const Ui::PreparedList &) { return true; },
				showError,
				st::sendMediaPreviewSize,
				session->premium());
			if (list && list->error == Ui::PreparedList::Error::None) {
				Docked(session).replace(key, id, std::move(*list));
			}
		}));
}

void ComposeDocked::rename(uint64 id) {
	const auto key = currentKey();
	const auto file = Docked(_session).file(key, id);
	if (!file) {
		return;
	}
	const auto session = _session;
	_show->showBox(Box(
		RenameFileBox,
		file->displayName,
		file->path.isEmpty(),
		[=](QString name) {
			Docked(session).rename(key, id, std::move(name));
		}));
}

void ComposeDocked::changePrice() {
	const auto key = currentKey();
	const auto session = _session;
	const auto now = Docked(session).price(key);
	const auto limit = session->appConfig().get<int>(
		u"stars_paid_post_amount_max"_q,
		10'000);
	_show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::lng_paid_title());
		const auto wrap = box->addRow(object_ptr<Ui::FixedHeightWidget>(
			box,
			st::editTagField.heightMin));
		const auto field = Ui::CreateChild<Ui::NumberInput>(
			wrap,
			st::editTagField,
			tr::lng_paid_cost_placeholder(),
			now ? QString::number(now) : QString(),
			limit);
		wrap->widthValue() | rpl::on_next([=](int width) {
			field->move(0, 0);
			field->resize(width, field->height());
			wrap->resize(width, field->height());
		}, wrap->lifetime());
		field->paintRequest() | rpl::on_next([=] {
			auto p = QPainter(field);
			st::paidStarIcon.paint(p, 0, st::paidStarIconTop, field->width());
		}, field->lifetime());
		field->selectAll();
		box->setFocusCallback([=] {
			field->setFocusFast();
		});
		box->addRow(
			object_ptr<Ui::FlatLabel>(
				box,
				tr::lng_paid_about(
					lt_link,
					tr::lng_paid_about_link(tr::link),
					tr::marked),
				st::paidAmountAbout),
			st::boxRowPadding + QMargins(0, st::sendMediaRowSkip, 0, 0));
		const auto save = [=] {
			const auto value = field->getLastText().toULongLong();
			if (value > uint64(limit)) {
				field->showError();
				return;
			}
			Docked(session).setPrice(key, value);
			box->closeBox();
		};
		QObject::connect(field, &Ui::NumberInput::submitted, box, save);
		box->addButton(tr::lng_settings_save(), save);
		box->addButton(tr::lng_cancel(), [=] {
			box->closeBox();
		});
	}));
}

void ComposeDocked::fillMenuDetails(SendMenu::Details &details) const {
	if (!shown() || !Docked(_session).hasItems(currentKey())) {
		return;
	}
	using namespace SendMenu;
	const auto key = currentKey();
	const auto &store = Docked(_session);
	if (store.hasTtl(key)
		&& (details.type == Type::Scheduled
			|| details.type == Type::ScheduledToUser)) {
		details.type = Type::SilentOnly;
	}
	details.spoiler = !store.hasSpoilerMenu(key)
		? SpoilerState::None
		: store.allSpoilers(key)
		? SpoilerState::Enabled
		: SpoilerState::Possible;
	details.caption = !(store.canMoveCaption(key)
			&& !_field->getLastText().trimmed().isEmpty())
		? CaptionState::None
		: store.invert(key)
		? CaptionState::Above
		: CaptionState::Below;
	details.photoQuality = !store.hasLargePhotosOption(key)
		? PhotoQualityState::None
		: store.largePhotos(key)
		? PhotoQualityState::High
		: PhotoQualityState::Standard;
	details.price = store.canChangePrice(key)
		? std::make_optional(store.price(key))
		: std::nullopt;
}

bool ComposeDocked::menuAction(const SendMenu::Action &action) {
	if (!shown() || !Docked(_session).hasItems(currentKey())) {
		return false;
	}
	using Type = SendMenu::ActionType;
	const auto key = currentKey();
	auto &store = Docked(_session);
	switch (action.type) {
	case Type::SpoilerOn: store.setAllSpoilers(key, true); return true;
	case Type::SpoilerOff: store.setAllSpoilers(key, false); return true;
	case Type::CaptionUp: store.setInvert(key, true); return true;
	case Type::CaptionDown: store.setInvert(key, false); return true;
	case Type::PhotoQualityOn: store.setLargePhotos(key, true); return true;
	case Type::PhotoQualityOff: store.setLargePhotos(key, false); return true;
	case Type::ChangePrice:
		if (store.canChangePrice(key)) {
			changePrice();
			return true;
		}
		return false;
	default: return false;
	}
}

void ComposeDocked::editCaption(uint64 id) {
	const auto key = currentKey();
	if (Docked(_session).firstId(key) == id) {
		_field->setFocus();
		return;
	}
	const auto current = Docked(_session).caption(key, id);
	if (!current) {
		return;
	}
	const auto session = _session;
	const auto peer = session->data().peerLoaded(key.thread.peer);
	const auto window = _show->resolveWindow();
	const auto text = *current;
	_show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		DockedCaptionBox(box, window, session, peer, text, [=](
				TextWithTags caption) {
			Docked(session).setCaption(key, id, std::move(caption));
		});
	}));
}

bool ComposeDocked::add(Ui::PreparedList &list) {
	if (!DockedAttachments()
		|| _editing()
		|| _field->isHidden()
		|| list.error != Ui::PreparedList::Error::None
		|| (list.files.empty() && list.filesToProcess.empty())) {
		return false;
	}
	const auto key = currentKey();
	if (!key) {
		return false;
	}
	Docked(_session).add(key, _show, std::move(list));
	return true;
}

bool ComposeDocked::addSticker(not_null<DocumentData*> document) {
	if (!DockedAttachments()
		|| !_sendSticker
		|| _editing()
		|| _field->isHidden()
		|| !(document->sticker() || document->isGifv())) {
		return false;
	}
	const auto key = currentKey();
	if (!key) {
		return false;
	}
	Docked(_session).addSticker(key, _show, document);
	_field->setFocus();
	return true;
}

bool ComposeDocked::sendCommand(
		const QString &command,
		bool replying,
		Fn<void()> submit) {
	if (!hasFiles()) {
		const auto thread = (replying && DockedAttachments())
			? _thread()
			: nullptr;
		if (!thread || LocalCommand(thread->peer(), command)) {
			return false;
		}
	}
	if (!_field->textCursor().atEnd()) {
		_field->insertTag(command);
	} else {
		_field->setTextWithTags({ command });
		submit();
	}
	return true;
}

bool ComposeDocked::send(Api::SendOptions options) {
	if (!shown() || !_send) {
		return false;
	}
	const auto key = currentKey();
	auto &store = Docked(_session);
	if (!store.ready(key)) {
		store.whenReady(key, crl::guard(_tray.get(), [=] {
			if (currentKey() == key) {
				send(options);
			}
		}));
		return true;
	}
	if (_scheduled && !options.scheduled) {
		const auto details = _sendMenuDetails
			? _sendMenuDetails()
			: SendMenu::Details();
		const auto callback = crl::guard(_tray.get(), [=](
				Api::SendOptions options) {
			if (currentKey() == key) {
				send(options);
			}
		});
		_show->showBox(HistoryView::PrepareScheduleBox(
			_tray.get(),
			_show,
			details,
			callback));
		return true;
	}
	const auto sticker = _sendSticker ? store.sticker(key) : nullptr;
	const auto files = store.hasItems(key);
	if (!sticker && !files) {
		return true;
	}
	const auto peer = _session->data().peerLoaded(key.thread.peer);
	auto caption = _field->getTextWithAppliedMarkdown();
	const auto sentCaption = caption;
	if (sticker) {
		const auto remove = store.captionOverflow(key);
		if (StickerCaptionTooLong(_field, _show)) {
			return true;
		} else if (remove > 0) {
			_show->showBox(
				Box(CaptionLimitReachedBox, _session, remove, nullptr));
			return true;
		} else if (files && Slowmode(peer)) {
			Data::ShowSendErrorToast(
				_show,
				peer,
				tr::lng_slowmode_no_many(tr::now));
			return true;
		}
	} else {
		const auto limit = Data::PremiumLimits(
			_session).captionLengthCurrent();
		const auto remove = std::max(
			int(caption.text.size()) - limit,
			store.captionOverflow(key));
		if (remove > 0) {
			_show->showBox(
				Box(CaptionLimitReachedBox, _session, remove, nullptr));
			return true;
		}
	}
	const auto stickerOptions = options;
	auto bundle = std::shared_ptr<Ui::PreparedBundle>();
	if (files) {
		bundle = store.prepareBundle(
			key,
			_show,
			sticker ? TextWithTags() : std::move(caption));
		if (!bundle
			|| !peer
			|| Data::ShowSendError(
				_show,
				peer,
				*bundle,
				(options.scheduled != 0))) {
			return true;
		}
		if (options.scheduled && store.hasTtl(key)) {
			ShowTeleToast(_show, tr::lng_ttl_no_schedule(tr::now));
			return true;
		}
		options.invertCaption = store.canMoveCaption(key)
			&& store.invert(key);
		options.price = store.price(key);
		auto way = Core::App().settings().sendFilesWay();
		if (way.sendLargePhotos() != store.largePhotos(key)
			&& store.hasLargePhotosOption(key)) {
			way.setSendLargePhotos(store.largePhotos(key));
			Core::App().settings().setSendFilesWay(way);
			Core::App().saveSettingsDelayed();
		}
	}
	const auto ids = store.ids(key);
	const auto after = store.takeAfterSend(key);
	const auto weak = base::make_weak(&store);
	const auto clearField = crl::guard(_tray.get(), [=] {
		if (currentKey() == key
			&& _field->getTextWithAppliedMarkdown() == sentCaption) {
			_field->setTextWithTags({}, Ui::InputField::HistoryAction::Clear);
		}
	});
	if (sticker) {
		store.removeSticker(key);
		clearField();
		_sendSticker(sticker, stickerOptions, sentCaption);
		if (!files) {
			if (after) {
				after();
			}
			return true;
		}
	}
	const auto finished = [=](bool consumed) {
		if (!consumed) {
			return;
		} else if (const auto strong = weak.get()) {
			strong->sent(key, ids);
		}
		clearField();
		if (after) {
			after();
		}
	};
	struct State {
		bool inside = true;
		std::optional<bool> result;
	};
	const auto state = std::make_shared<State>();
	_send(WatchBundle(bundle, [=](bool consumed) {
		if (state->inside) {
			state->result = consumed;
		} else {
			crl::on_main([=] { finished(consumed); });
		}
	}), options);
	state->inside = false;
	if (state->result) {
		finished(*state->result);
	}
	return true;
}

QByteArray DockedVideoState(const Ui::PreparedFile &file) {
	return SerializeVideoModifications(file);
}

DockedVideoPreview DockedVideoView(
		const QString &path,
		const QString &coverPath,
		const QByteArray &state,
		int sideLimit) {
	auto file = Ui::PreparedFile(path);
	file.size = QFileInfo(path).size();
	Storage::PrepareDetails(file, st::sendMediaPreviewSize, sideLimit);
	const auto video = LookupVideo(file);
	if (!video) {
		return {};
	}
	ApplySavedVideo(file, state, sideLimit);
	if (video->thumbnail.isNull()) {
		return {};
	}
	const auto &mods = video->modifications;
	const auto source = Editor::ComposeVideoSource(path, mods, {}, false);
	const auto full = std::max(video->duration, crl::time());
	auto frame = Editor::ImageModified(
		base::duplicate(video->thumbnail),
		mods.geometry);
	auto size = Media::Encode::TranscodedSize(
		source,
		video->thumbnail.size());
	if (size.isEmpty()) {
		size = frame.size();
	}
	auto result = DockedVideoPreview{
		.dimensions = size,
		.duration = std::max(
			Media::Encode::TranscodedDuration(source, full),
			crl::time()),
	};
	if (!coverPath.isEmpty()) {
		if (auto cover = QImage(coverPath); !cover.isNull()) {
			frame = std::move(cover);
		}
	}
	const auto side = st::maxMediaSize * style::DevicePixelRatio();
	auto target = size;
	if (target.width() > side || target.height() > side) {
		target = target.scaled(side, side, Qt::KeepAspectRatio);
	}
	target = QSize(std::max(target.width(), 1), std::max(target.height(), 1));
	frame = frame.scaled(
		target,
		Qt::KeepAspectRatioByExpanding,
		Qt::SmoothTransformation);
	frame = frame.copy(
		(frame.width() - target.width()) / 2,
		(frame.height() - target.height()) / 2,
		target.width(),
		target.height()
	).convertToFormat(QImage::Format_RGB32);
	frame.setDevicePixelRatio(1.);
	result.preview = std::move(frame);
	return result;
}

void ApplyDraftFileState(
		std::shared_ptr<ChatHelpers::Show> show,
		Ui::PreparedFile &file) {
	if (file.path.isEmpty() || !file.information) {
		return;
	}
	const auto edits = Drafts(&show->session()).exportedEdits(file.path);
	if (!edits) {
		return;
	}
	const auto &[saved, coverPath] = *edits;
	if (saved.type == int32(FileType::Video)
		&& file.type != FileType::Video
		&& LookupImage(file)) {
		ToggleSendAsGif(file, show);
	}
	const auto sideLimit = PhotoSideLimit(true);
	ApplySavedVideo(file, saved.modifications, sideLimit);
	AttachSavedCover(file, coverPath, sideLimit);
}

void ApplyDraftFileState(
		std::shared_ptr<ChatHelpers::Show> show,
		Ui::PreparedList &list) {
	for (auto &file : list.files) {
		ApplyDraftFileState(show, file);
	}
}

void DockedApplyVideoState(
		Ui::PreparedFile &file,
		const QByteArray &state,
		const QString &coverPath,
		int sideLimit) {
	ApplySavedVideo(file, state, sideLimit);
	AttachSavedCover(file, coverPath, sideLimit);
}

const Data::Draft *DockedListDraft(not_null<Data::Thread*> thread) {
	if (!DockedAttachments()) {
		return nullptr;
	}
	return Docked(&thread->session()).listDraft({
		.thread = DraftsThread::From(thread),
	});
}

std::optional<DockedDraftMedia> DockedDraftFiles(
		not_null<Main::Session*> session,
		DraftsThread thread) {
	if (!DockedAttachments()) {
		return std::nullopt;
	}
	return Docked(session).draftMedia({ .thread = thread });
}

void DockedForgetFiles(
		not_null<Main::Session*> session,
		DraftsThread thread,
		const std::vector<uint64> &ids) {
	Docked(session).sent({ .thread = thread }, ids);
}

bool DockedLoadDraft(
		not_null<Main::Session*> session,
		const SavedDraft &draft) {
	return DockedAttachments() && Docked(session).loadDraft(draft);
}

bool DockedRestoreDraft(
		not_null<Main::Session*> session,
		const SavedDraft &draft) {
	return DockedAttachments() && Docked(session).restoreDraft(draft);
}

bool DockedKeepsDraftLocal(not_null<Data::Thread*> thread) {
	return DockedHasFiles(
		&thread->session(),
		DraftsThread::From(thread));
}

bool DockedHasFiles(
		not_null<Main::Session*> session,
		DraftsThread thread) {
	if (!DockedAttachments()) {
		return false;
	}
	const auto tray = Docked(session).find({ .thread = thread });
	return tray && !Empty(*tray);
}

void DockedAfterSend(
		not_null<Main::Session*> session,
		DraftsThread thread,
		Fn<void()> callback) {
	Docked(session).setAfterSend({ .thread = thread }, std::move(callback));
}

bool DockedAdd(
		not_null<Data::Thread*> thread,
		std::shared_ptr<ChatHelpers::Show> show,
		Ui::PreparedList &list) {
	if (!DockedAttachments()
		|| list.error != Ui::PreparedList::Error::None
		|| (list.files.empty() && list.filesToProcess.empty())) {
		return false;
	}
	Docked(&thread->session()).add(
		{ .thread = DraftsThread::From(thread) },
		std::move(show),
		std::move(list));
	return true;
}

bool ComposeDockedAdd(ComposeDocked *docked, Ui::PreparedList &list) {
	return docked && docked->add(list);
}

bool ComposeDockedAddSticker(
		ComposeDocked *docked,
		not_null<DocumentData*> document) {
	return docked && docked->addSticker(document);
}

SendMenu::Details DockedAttachMenu(
		SendMenu::Details details,
		Fn<void()> attach) {
	if (!DockedAttachments()
		|| (details.type == SendMenu::Type::Disabled)) {
		return details;
	}
	const auto previous = details.teleMenu;
	details.teleMenu = [=](not_null<Ui::PopupMenu*> menu) {
		if (previous) {
			previous(menu);
		}
		menu->addAction(Lower(u"Attach"_q), attach, &st::menuIconAdd);
	};
	return details;
}

bool ComposeDockedSend(ComposeDocked *docked, Api::SendOptions options) {
	return docked && docked->send(options);
}

bool ComposeDockedHasFiles(const ComposeDocked *docked) {
	return docked && docked->hasFiles();
}

int ComposeDockedHeight(ComposeDocked *docked) {
	return docked ? docked->height() : 0;
}

void ComposeDockedMenu(
		const ComposeDocked *docked,
		SendMenu::Details &details) {
	if (docked) {
		docked->fillMenuDetails(details);
	}
}

bool ComposeDockedMenuAction(
		ComposeDocked *docked,
		const SendMenu::Action &action) {
	return docked && docked->menuAction(action);
}

void ComposeDockedMove(ComposeDocked *docked, int width, int bottom) {
	if (docked) {
		docked->move(width, bottom);
	}
}

} // namespace Tele

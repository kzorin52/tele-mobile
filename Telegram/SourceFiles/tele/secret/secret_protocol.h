#pragma once

#include "base/basic_types.h"

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include <vector>

namespace Tele::Secret {

enum class EntityType : int {
	Unknown = 0,
	Mention = 1,
	Hashtag = 2,
	BotCommand = 3,
	Url = 4,
	Email = 5,
	Bold = 6,
	Italic = 7,
	Code = 8,
	Pre = 9,
	TextUrl = 10,
	MentionName = 11,
	Phone = 12,
	Cashtag = 13,
	BankCard = 14,
	Underline = 15,
	Strike = 16,
	Blockquote = 17,
	Spoiler = 18,
	CustomEmoji = 19,
};

struct Entity {
	EntityType type = EntityType::Unknown;
	int offset = 0;
	int length = 0;
	QString extra;
	int64 id = 0;
};

enum class ActionKind {
	None,
	NotifyLayer,
	Resend,
	ReadMessages,
	DeleteMessages,
	ScreenshotMessages,
	FlushHistory,
	SetTtl,
	Typing,
	RequestKey,
	AcceptKey,
	AbortKey,
	CommitKey,
	Noop,
	Other,
};

enum class MediaType : int {
	None = 0,
	Photo = 1,
	Video = 2,
	Round = 3,
	Animation = 4,
	Voice = 5,
	Audio = 6,
	Document = 7,
	Sticker = 8,
	Geo = 9,
	Venue = 10,
	Contact = 11,
	Unsupported = 12,
};

struct Media {
	MediaType type = MediaType::None;
	bool external = false;
	QByteArray thumb;
	int thumbWidth = 0;
	int thumbHeight = 0;
	int width = 0;
	int height = 0;
	int duration = 0;
	int64 size = 0;
	QString mime;
	QString fileName;
	QString title;
	QString performer;
	QByteArray waveform;
	QByteArray key;
	QByteArray iv;
	QString caption;
	QString emoji;
	QString stickerSet;
	uint64 documentId = 0;
	uint64 documentAccessHash = 0;
	int documentDate = 0;
	int documentDc = 0;
	float64 latitude = 0.;
	float64 longitude = 0.;
	QString venueTitle;
	QString venueAddress;
	QString venueProvider;
	QString venueId;
	QString phone;
	QString firstName;
	QString lastName;
	int64 userId = 0;
	uint64 fileId = 0;
	uint64 fileAccessHash = 0;
	int fileDc = 0;
	int64 fileSize = 0;
	int32 fileFingerprint = 0;
	bool stored = false;
};

[[nodiscard]] bool HasFile(const Media &media);

struct Inbound {
	int layer = 0;
	int inSeqNo = 0;
	int outSeqNo = 0;
	bool service = false;
	bool unsupported = false;
	int64 randomId = 0;
	QString text;
	std::vector<Entity> entities;
	int64 replyTo = 0;
	int ttl = 0;
	Media media;
	ActionKind action = ActionKind::None;
	int actionValue = 0;
	int resendStart = 0;
	int resendEnd = 0;
	std::vector<int64> ids;
	int64 exchangeId = 0;
	QByteArray value;
	int64 fingerprint = 0;
};

struct OutboundText {
	int64 randomId = 0;
	QString text;
	std::vector<Entity> entities;
	int64 replyTo = 0;
	int ttl = 0;
	const Media *media = nullptr;
};

[[nodiscard]] bool ParseLayerObject(const QByteArray &object, Inbound &result);

[[nodiscard]] QByteArray BuildLayerObject(
	const QByteArray &message,
	int layer,
	int inSeqNo,
	int outSeqNo);

[[nodiscard]] QByteArray BuildMessage(const OutboundText &data);
[[nodiscard]] QByteArray BuildNotifyLayer(int64 randomId, int layer);
[[nodiscard]] QByteArray BuildResend(int64 randomId, int start, int end);
[[nodiscard]] QByteArray BuildNoop(int64 randomId);
[[nodiscard]] QByteArray BuildReadMessages(
	int64 randomId,
	const std::vector<int64> &ids);
[[nodiscard]] QByteArray BuildDeleteMessages(
	int64 randomId,
	const std::vector<int64> &ids);
[[nodiscard]] QByteArray BuildSetTtl(int64 randomId, int ttl);
[[nodiscard]] QByteArray BuildAcceptKey(
	int64 randomId,
	int64 exchangeId,
	const QByteArray &gB,
	int64 fingerprint);
[[nodiscard]] QByteArray BuildAbortKey(int64 randomId, int64 exchangeId);

} // namespace Tele::Secret

#pragma once

class DocumentData;
class History;
class HistoryItem;
class PhotoData;
struct FullReplyTo;
struct HistoryItemCommonFields;
struct TextWithTags;

namespace Api {
struct MessageToSend;
struct SendAction;
} // namespace Api

namespace Ui {
struct PreparedList;
} // namespace Ui

namespace Tele {

[[nodiscard]] bool SkipReplyTo(not_null<const HistoryItem*> item);

void StripDeletedReply(not_null<History*> history, FullReplyTo &replyTo);
void StripDeletedReply(
	not_null<History*> history,
	HistoryItemCommonFields &fields);

void QuoteDeletedReply(Api::MessageToSend &message);
void QuoteDeletedCaption(Api::MessageToSend &message);
void QuoteDeletedCaption(
	Api::MessageToSend &message,
	not_null<DocumentData*> document);
void QuoteDeletedCaption(
	Api::MessageToSend &message,
	not_null<PhotoData*> photo);
void QuoteDeletedFiles(Ui::PreparedList &list, Api::SendAction &action);
[[nodiscard]] Api::SendAction QuoteDeletedVoice(
	Api::SendAction action,
	TextWithTags &caption,
	bool video);

} // namespace Tele

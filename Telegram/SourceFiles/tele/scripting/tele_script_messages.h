#pragma once

#include <quickjs.h>

class HistoryItem;
class ReplyKeyboard;

namespace Main {
class Session;
} // namespace Main

namespace Tele::Scripting {

class Instance;
struct DecorationCallback;

enum class DecorationButtonStyle : uchar {
	Default,
	Primary,
	Danger,
};

struct DecorationButton {
	QString text;
	DecorationButtonStyle style = DecorationButtonStyle::Default;
	std::shared_ptr<DecorationCallback> callback;
};

struct MessageDecoration {
	std::optional<TextWithEntities> text;
	std::optional<TextWithEntities> footer;
	std::optional<double> opacity;
	std::optional<bool> hidden;
	std::optional<QString> badge;
	std::optional<std::vector<std::vector<DecorationButton>>> buttons;
};

struct CachedEntry {
	FullMsgId id;
	std::string bytes;
};

void MessageArrived(
	not_null<HistoryItem*> item,
	const MTPMessage &message,
	bool fresh);
void MessageApplied(
	not_null<Main::Session*> session,
	const MTPMessage &message);
void ShortSentArrived(
	not_null<HistoryItem*> item,
	const MTPDupdateShortSentMessage &data);
[[nodiscard]] std::optional<std::string> CachedMessage(
	not_null<Main::Session*> session,
	PeerId peer,
	MsgId id);
[[nodiscard]] std::vector<CachedEntry> LoadedCachedMessages(
	not_null<Main::Session*> session);
void ForgetMessages(not_null<Main::Session*> session);

void SetMessageDecoration(
	not_null<Main::Session*> session,
	FullMsgId id,
	const void *owner,
	int layer,
	std::optional<MessageDecoration> value);
void RemoveMessageDecorations(const void *owner, std::optional<int> layer);
void ReadDecorationButtons(
	not_null<Instance*> instance,
	JSValueConst value,
	MessageDecoration &decoration,
	QString &error);

[[nodiscard]] TextWithEntities DecoratedText(
	not_null<const HistoryItem*> item,
	TextWithEntities text);
[[nodiscard]] bool DecoratedHidden(not_null<const HistoryItem*> item);
[[nodiscard]] double DecoratedOpacity(not_null<const HistoryItem*> item);
[[nodiscard]] QString DecoratedBadge(
	not_null<const HistoryItem*> item,
	QString author);
[[nodiscard]] bool HasDecorationButtons(not_null<const HistoryItem*> item);
void AppendDecorationButtons(
	not_null<const HistoryItem*> item,
	not_null<ReplyKeyboard*> keyboard);

} // namespace Tele::Scripting

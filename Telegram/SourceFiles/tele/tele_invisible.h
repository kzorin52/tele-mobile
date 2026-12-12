#pragma once

#include "base/object_ptr.h"

class ClickHandler;
class PeerData;
class UserData;
struct EntityLinkData;
struct TextParseOptions;

namespace Main {
class Session;
} // namespace Main

namespace style {
struct TextStyle;
} // namespace style

namespace Iv::Markdown {
struct PreparedBlock;
} // namespace Iv::Markdown

namespace Ui {
class RpWidget;
} // namespace Ui

namespace Ui::Text {
class String;
class CustomEmoji;
struct MarkedContext;
} // namespace Ui::Text

namespace Tele {

[[nodiscard]] bool IsInvisibleChar(char32_t ch);
[[nodiscard]] bool IsInvisibleText(const QString &text);
[[nodiscard]] QString InvisibleCharName(char32_t ch);

[[nodiscard]] QString ApplyInvisibleName(
	not_null<PeerData*> peer,
	const QString &name,
	const QString &username);
[[nodiscard]] bool InvisibleShortName(not_null<const UserData*> user);
[[nodiscard]] QString NormalizeInvisibleNamesPhrase(const QString &value);
[[nodiscard]] QString DefaultInvisibleNamesPhrase();

[[nodiscard]] TextWithEntities InvisibleNameMarked(const QString &name);
[[nodiscard]] std::unique_ptr<Ui::Text::CustomEmoji> MakeNameObject(
	QStringView data,
	const style::TextStyle &st);
void SetNameText(
	Ui::Text::String &text,
	const style::TextStyle &st,
	const QString &name,
	const TextParseOptions &options);
void SetProfileNameText(
	Ui::Text::String &text,
	const style::TextStyle &st,
	const QString &name,
	const TextParseOptions &options);

[[nodiscard]] TextWithEntities WithHiddenChars(
	TextWithEntities text,
	bool wholeOnly = false);
void MarkHiddenChars(std::vector<Iv::Markdown::PreparedBlock> &blocks);
[[nodiscard]] rpl::producer<TextWithEntities> WithHiddenCharsValue(
	rpl::producer<TextWithEntities> text);
[[nodiscard]] Ui::Text::MarkedContext HiddenCharsContext();
[[nodiscard]] std::unique_ptr<Ui::Text::CustomEmoji> MakeHiddenCharObject(
	QStringView data);
[[nodiscard]] std::shared_ptr<ClickHandler> HiddenCharLink(
	const EntityLinkData &data);

[[nodiscard]] object_ptr<Ui::RpWidget> CreateInvisibleNamesPreview(
	not_null<QWidget*> parent,
	not_null<Main::Session*> session,
	rpl::producer<QString> phrase);
[[nodiscard]] object_ptr<Ui::RpWidget> CreateHiddenCharsPreview(
	not_null<QWidget*> parent,
	const style::margins &padding);

} // namespace Tele

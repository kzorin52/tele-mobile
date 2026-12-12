#pragma once

namespace Iv {
struct RichPage;
} // namespace Iv

namespace Main {
class Session;
} // namespace Main

namespace Tele {

[[nodiscard]] QByteArray SerializeRichDraft(
	not_null<Main::Session*> session,
	const Iv::RichPage &page);
[[nodiscard]] std::shared_ptr<const Iv::RichPage> ParseRichDraft(
	not_null<Main::Session*> session,
	const QByteArray &serialized);

} // namespace Tele

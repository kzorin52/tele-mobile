#pragma once

class PeerData;

namespace Ui {
class InputField;
} // namespace Ui

namespace Tele::Scripting {

struct ComposeField {
	not_null<Ui::InputField*> field;
	not_null<PeerData*> peer;
};

void TrackComposeField(
	not_null<Ui::InputField*> field,
	Fn<PeerData*()> peer);
[[nodiscard]] std::optional<ComposeField> FindComposeField(
	not_null<PeerData*> peer);
[[nodiscard]] rpl::producer<ComposeField> ComposeChanges();

} // namespace Tele::Scripting

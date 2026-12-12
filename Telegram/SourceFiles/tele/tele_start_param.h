#pragma once

class PeerData;

namespace Ui {
class FlatButton;
} // namespace Ui

namespace Tele {

void RefreshBotStartParam(not_null<Ui::FlatButton*> button, PeerData *peer);
void RefreshBotRestartParam(not_null<Ui::FlatButton*> button, PeerData *peer);

} // namespace Tele

#pragma once

#include "ui/text/text_entity.h"

namespace Ui {
class FlatLabel;
} // namespace Ui

namespace Tele {

[[nodiscard]] TextWithEntities WalletAddressText(const QString &address);
[[nodiscard]] TextWithEntities WalletAddressLines(const QStringList &lines);
void SetupWalletAddressColors(not_null<Ui::FlatLabel*> label);

} // namespace Tele

#pragma once

class QImage;

namespace MTP {
class Instance;
} // namespace MTP

namespace Main {
class Account;
} // namespace Main

namespace Tele::Demo {

void SetScenario(const QString &path);
[[nodiscard]] bool Active();
[[nodiscard]] bool Online();

void Prepare();
void StartAccount(not_null<Main::Account*> account);

void Intercept(
	not_null<MTP::Instance*> instance,
	int32 requestId,
	const int32 *data,
	int size);

[[nodiscard]] QImage ReactionImage(
	const QString &emoji,
	int size,
	int inner);

} // namespace Tele::Demo

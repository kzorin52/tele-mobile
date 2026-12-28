#pragma once

#include <atomic>

namespace Tele::Scripting {

void StartScriptsPause(rpl::lifetime &lifetime);

[[nodiscard]] bool ScriptsPaused();
[[nodiscard]] rpl::producer<> ScriptsResumed();

void WaitWhilePaused(const std::atomic<bool> &interrupted);
void WakeInterrupted();

} // namespace Tele::Scripting

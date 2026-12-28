#pragma once

namespace Tele::Scripting {

enum class ScriptBlame : uchar {
	None,
	Running,
	Starting,
	Repeated,
};

[[nodiscard]] uint64 ScriptGuardKey(uint64 owner, const QString &id);
[[nodiscard]] ScriptBlame TakeScriptBlame(uint64 key);

void GuardScriptsHidden(bool hidden);
void FinishScriptGuard();

void GuardScriptStart(uint64 key);
void ForgetScriptStart(uint64 key);

[[nodiscard]] uint64 EnterGuardedScript(uint64 key);
void LeaveGuardedScript(uint64 previous);

void NoteScriptTime(crl::time duration);
void NoteScriptOverrun();
[[nodiscard]] crl::time ScriptTimeWait();

} // namespace Tele::Scripting

#pragma once

namespace Tele::Demo {

class Responder;

void InstallInputHooks(bool hideCaretWhileTyping);
void KeepWindowInactive();
void ShowWindowBehind();
void StartRectsDump(not_null<Responder*> responder, const QString &path);

} // namespace Tele::Demo

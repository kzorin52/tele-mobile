#include "tele/scripting/tele_script_pause.h"

#include "base/platform/base_platform_info.h"
#include "platform/platform_specific.h"
#include "tele/scripting/tele_script_guard.h"

#include <condition_variable>
#include <mutex>

namespace Tele::Scripting {
namespace {

struct State {
	std::atomic<bool> paused = false;
	std::mutex mutex;
	std::condition_variable changed;
	rpl::event_stream<> resumed;
};

[[nodiscard]] State &Current() {
	static auto result = State();
	return result;
}

void SetPaused(bool paused) {
	auto &state = Current();
	{
		const auto lock = std::lock_guard(state.mutex);
		if (state.paused.exchange(paused) == paused) {
			return;
		}
	}
	LOG(("Scripts: %1.").arg(paused ? "paused" : "resumed"));
	if (paused) {
		return;
	}
	state.changed.notify_all();
	crl::on_main([] {
		if (!ScriptsPaused()) {
			Current().resumed.fire({});
		}
	});
}

} // namespace

void StartScriptsPause(rpl::lifetime &lifetime) {
	if constexpr (::Platform::IsMobile()) {
		::Platform::ApplicationHiddenValue(
		) | rpl::on_next([](bool hidden) {
			GuardScriptsHidden(hidden);
			SetPaused(hidden);
		}, lifetime);
	}
}

bool ScriptsPaused() {
	return Current().paused.load(std::memory_order_relaxed);
}

rpl::producer<> ScriptsResumed() {
	return Current().resumed.events();
}

void WaitWhilePaused(const std::atomic<bool> &interrupted) {
	if (!ScriptsPaused()) {
		return;
	}
	auto &state = Current();
	auto lock = std::unique_lock(state.mutex);
	state.changed.wait(lock, [&] {
		return !state.paused || interrupted;
	});
}

void WakeInterrupted() {
	auto &state = Current();
	{
		const auto lock = std::lock_guard(state.mutex);
	}
	state.changed.notify_all();
}

} // namespace Tele::Scripting

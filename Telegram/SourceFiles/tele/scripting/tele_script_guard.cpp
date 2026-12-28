#include "tele/scripting/tele_script_guard.h"

#include "base/call_delayed.h"
#include "base/platform/base_platform_info.h"
#include "settings.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QFile>

#include <atomic>

namespace Tele::Scripting {
namespace {

constexpr auto kMagic = uint32(0x7E1E6A01);
constexpr auto kSlots = 128;
constexpr auto kStartingTime = crl::time(15000);
constexpr auto kSettledTime = crl::time(60000);
constexpr auto kMaxEarlyDeaths = uint32(2);
constexpr auto kTimePool = 1000.;
constexpr auto kTimeRefill = 0.2;
constexpr auto kTimeReserve = 50.;

enum class SlotState : uint32 {
	Free,
	Starting,
	BlamedRunning,
	BlamedStarting,
};

struct Slot {
	std::atomic<uint64> key;
	std::atomic<SlotState> state;
	std::atomic<uint32> start;
};

struct Page {
	std::atomic<uint32> magic;
	std::atomic<uint32> alive;
	std::atomic<uint32> hidden;
	std::atomic<uint32> settled;
	std::atomic<uint32> deaths;
	std::atomic<uint32> starts;
	std::atomic<uint64> active;
	std::array<Slot, kSlots> slots;
};
static_assert(std::is_standard_layout_v<Page>);
static_assert(std::atomic<uint64>::is_always_lock_free);

class Guard final {
public:
	Guard();

	[[nodiscard]] Page *page() const {
		return _page;
	}
	[[nodiscard]] bool repeated() const {
		return _repeated;
	}

	[[nodiscard]] Slot *find(uint64 key) const;
	[[nodiscard]] Slot *acquire(uint64 key) const;

private:
	void judge();

	QFile _file;
	Page *_page = nullptr;
	bool _repeated = false;

};

Guard::Guard()
: _file(cWorkingDir() + u"tdata/tele_scripts_guard"_q) {
	if (!_file.open(QIODevice::ReadWrite)
		|| (_file.size() != sizeof(Page) && !_file.resize(sizeof(Page)))) {
		LOG(("Scripts: can't open the guard file."));
		return;
	}
	_page = reinterpret_cast<Page*>(_file.map(0, sizeof(Page)));
	if (!_page) {
		LOG(("Scripts: can't map the guard file."));
		return;
	}
	if (_page->magic != kMagic) {
		memset(static_cast<void*>(_page), 0, sizeof(Page));
		_page->magic = kMagic;
	}
	judge();
	_page->active = 0;
	_page->settled = 0;
	_page->hidden = 0;
	_page->alive = 1;
	const auto page = _page;
	base::call_delayed(kSettledTime, [=] {
		page->settled = 1;
	});
}

void Guard::judge() {
	const auto died = _page->alive && !_page->hidden;
	const auto active = died ? _page->active.load() : uint64();
	_page->deaths = (died && !_page->settled) ? (_page->deaths + 1) : 0;
	_repeated = (_page->deaths >= kMaxEarlyDeaths);
	for (auto &slot : _page->slots) {
		if (slot.state == SlotState::Starting) {
			slot.state = (died && !active)
				? SlotState::BlamedStarting
				: SlotState::Free;
		}
	}
	if (active) {
		if (const auto slot = acquire(active)) {
			slot->state = SlotState::BlamedRunning;
		}
	}
	if (died) {
		LOG(("Scripts: tele died last time, %1, early deaths: %2."
			).arg(active ? "a script was running" : "no script was running"
			).arg(_page->deaths.load()));
	}
}

Slot *Guard::find(uint64 key) const {
	if (_page && key) {
		for (auto &slot : _page->slots) {
			if (slot.state != SlotState::Free && slot.key == key) {
				return &slot;
			}
		}
	}
	return nullptr;
}

Slot *Guard::acquire(uint64 key) const {
	if (!_page || !key) {
		return nullptr;
	} else if (const auto slot = find(key)) {
		return slot;
	}
	auto stale = (Slot*)nullptr;
	for (auto &slot : _page->slots) {
		if (slot.state == SlotState::Free) {
			slot.key = key;
			return &slot;
		} else if (slot.state != SlotState::Starting) {
			stale = &slot;
		}
	}
	if (stale) {
		stale->key = key;
	}
	return stale;
}

[[nodiscard]] Guard &Current() {
	static auto result = Guard();
	return result;
}

struct Pool {
	crl::time updated = 0;
	float64 left = kTimePool;
};

[[nodiscard]] Pool &RefilledPool() {
	static auto result = Pool();
	const auto now = crl::now();
	result.left = std::min(
		result.left + (now - result.updated) * kTimeRefill,
		kTimePool);
	result.updated = now;
	return result;
}

} // namespace

uint64 ScriptGuardKey(uint64 owner, const QString &id) {
	const auto hash = QCryptographicHash::hash(
		QByteArray::number(qulonglong(owner)) + ':' + id.toUtf8(),
		QCryptographicHash::Sha256);
	auto result = uint64();
	memcpy(&result, hash.constData(), sizeof(result));
	return result ? result : 1;
}

ScriptBlame TakeScriptBlame(uint64 key) {
	if constexpr (!::Platform::IsMobile()) {
		return ScriptBlame::None;
	}
	const auto &guard = Current();
	const auto slot = guard.find(key);
	const auto state = slot ? slot->state.load() : SlotState::Free;
	const auto blamed = (state == SlotState::BlamedRunning)
		|| (state == SlotState::BlamedStarting);
	if (blamed) {
		slot->state = SlotState::Free;
	}
	return (state == SlotState::BlamedRunning)
		? ScriptBlame::Running
		: guard.repeated()
		? ScriptBlame::Repeated
		: blamed
		? ScriptBlame::Starting
		: ScriptBlame::None;
}

void GuardScriptsHidden(bool hidden) {
	if constexpr (::Platform::IsMobile()) {
		if (const auto page = Current().page()) {
			page->hidden = hidden ? 1 : 0;
		}
	}
}

void FinishScriptGuard() {
	if constexpr (::Platform::IsMobile()) {
		if (const auto page = Current().page()) {
			page->alive = 0;
		}
	}
}

void GuardScriptStart(uint64 key) {
	if constexpr (::Platform::IsMobile()) {
		const auto &guard = Current();
		const auto slot = guard.acquire(key);
		if (!slot) {
			return;
		}
		const auto start = ++guard.page()->starts;
		slot->start = start;
		slot->state = SlotState::Starting;
		base::call_delayed(kStartingTime, [=] {
			if (slot->key == key && slot->start == start) {
				ForgetScriptStart(key);
			}
		});
	}
}

void ForgetScriptStart(uint64 key) {
	if constexpr (::Platform::IsMobile()) {
		const auto slot = Current().find(key);
		if (slot && slot->state == SlotState::Starting) {
			slot->state = SlotState::Free;
		}
	}
}

uint64 EnterGuardedScript(uint64 key) {
	if constexpr (::Platform::IsMobile()) {
		if (const auto page = Current().page()) {
			return page->active.exchange(key);
		}
	}
	return 0;
}

void LeaveGuardedScript(uint64 previous) {
	if constexpr (::Platform::IsMobile()) {
		if (const auto page = Current().page()) {
			page->active = previous;
		}
	}
}

void NoteScriptTime(crl::time duration) {
	if constexpr (::Platform::IsMobile()) {
		RefilledPool().left -= duration;
	}
}

void NoteScriptOverrun() {
	if constexpr (::Platform::IsMobile()) {
		auto &pool = RefilledPool();
		pool.left = std::min(pool.left, 0.);
	}
}

crl::time ScriptTimeWait() {
	if constexpr (::Platform::IsMobile()) {
		const auto left = RefilledPool().left;
		return (left > 0.)
			? 0
			: crl::time(std::ceil((kTimeReserve - left) / kTimeRefill));
	}
	return 0;
}

} // namespace Tele::Scripting

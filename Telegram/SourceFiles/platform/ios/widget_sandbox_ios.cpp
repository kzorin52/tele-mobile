#include "platform/ios/widget_sandbox_ios.h"

#include "platform/ios/widget_guard_ios.h"
#include "platform/ios/widget_machine_ios.h"
#include "twidget/engine_platform.h"
#include "twidget/remote_stream.h"
#include "twidget_helper.h"

#include <algorithm>
#include <cerrno>
#include <csetjmp>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <span>
#include <system_error>
#include <thread>

namespace Platform::WidgetHelper {
namespace {

constexpr auto kMemoryLimit = size_t(160) << 20;
constexpr auto kStackSize = size_t(8) << 20;
constexpr auto kStackReserve = uintptr_t(64) << 10;
constexpr auto kSignalStackSize = size_t(64) << 10;
constexpr auto kMaxReportBytes = size_t(2048);
constexpr auto kInterruptSignal = SIGURG;
constexpr auto kInterruptEach = std::chrono::milliseconds(1);
constexpr auto kMaxWait = std::chrono::hours(1);
constexpr auto kKilledJump = 600.;

struct sigaction OldSegmentation = {};
struct sigaction OldBus = {};
std::span<const char> MemoryLibrary;
thread_local volatile char StorageTouched = 0;

[[nodiscard]] pthread_key_t ThreadKey() {
	static const auto result = [] {
		auto key = pthread_key_t();
		if (pthread_key_create(&key, nullptr)) {
			std::abort();
		}
		return key;
	}();
	return result;
}

void RestoreStatics() {
	static const auto initial = [] {
		auto result = std::vector<std::vector<char>>();
		for (const auto part : Machine::Statics()) {
			result.emplace_back(part.begin(), part.end());
		}
		return result;
	}();
	auto from = initial.begin();
	for (const auto part : Machine::Statics()) {
		std::memcpy(part.data(), from->data(), from->size());
		++from;
	}
}

} // namespace

struct Sandbox::Thread {
	std::shared_ptr<Sandbox> sandbox;
	void *(*routine)(void*) = nullptr;
	void *argument = nullptr;
	pthread_t id = {};
	uintptr_t stackBottom = 0;
	std::atomic<int> outside = 1;
	bool inside = false;
	sigjmp_buf exit = {};
	std::vector<std::pair<void(*)(void*), void*>> atExit;
	std::condition_variable woken;
	const uint32_t *waitsFor = nullptr;
	uint32_t done = 0;

	[[nodiscard]] static Thread *Current() {
		return static_cast<Thread*>(pthread_getspecific(ThreadKey()));
	}

	[[noreturn]] void leave() {
		outside = 1;
		siglongjmp(exit, 1);
	}

	[[noreturn]] void fail(const char *reason) {
		sandbox->fail(reason);
		leave();
	}
};

struct Sandbox::Hooks {
	template <typename Callback>
	static auto Outside(Callback &&callback) {
		const auto thread = Thread::Current();
		if (!thread) {
			std::abort();
		}
		const auto here = uintptr_t(__builtin_frame_address(0));
		if (here < thread->stackBottom + kStackReserve) {
			thread->fail("stack overflow");
		}
		++thread->outside;
		const auto result = callback(thread);
		if (!--thread->outside && thread->sandbox->_stopping) {
			thread->leave();
		}
		return result;
	}

	static void *Counted(Sandbox &sandbox, void *block, size_t reserved) {
		sandbox._bytes -= reserved;
		if (block) {
			const auto now = (sandbox._bytes += malloc_size(block));
			auto peak = sandbox._peak.load();
			while (now > peak
				&& !sandbox._peak.compare_exchange_weak(peak, now)) {
			}
		}
		return block;
	}

	static void *Allocate(size_t size) {
		return Outside([&](Thread *thread) -> void* {
			auto &sandbox = *thread->sandbox;
			return sandbox.reserve(size)
				? Counted(
					sandbox,
					malloc_zone_malloc(sandbox._zone, size),
					size)
				: nullptr;
		});
	}

	static void *AllocateZeroed(size_t count, size_t size) {
		return Outside([&](Thread *thread) -> void* {
			auto &sandbox = *thread->sandbox;
			auto bytes = size_t();
			return (!__builtin_mul_overflow(count, size, &bytes)
				&& sandbox.reserve(bytes))
				? Counted(
					sandbox,
					malloc_zone_calloc(sandbox._zone, count, size),
					bytes)
				: nullptr;
		});
	}

	static void *AllocateAligned(size_t alignment, size_t size) {
		return Outside([&](Thread *thread) -> void* {
			auto &sandbox = *thread->sandbox;
			return sandbox.reserve(size)
				? Counted(
					sandbox,
					malloc_zone_memalign(sandbox._zone, alignment, size),
					size)
				: nullptr;
		});
	}

	static void *Reallocate(void *block, size_t size) {
		return Outside([&](Thread *thread) -> void* {
			auto &sandbox = *thread->sandbox;
			const auto was = block ? malloc_size(block) : 0;
			const auto more = (size > was) ? (size - was) : 0;
			if (!sandbox.reserve(more)) {
				return nullptr;
			}
			const auto result = Counted(
				sandbox,
				malloc_zone_realloc(sandbox._zone, block, size),
				more);
			if (result) {
				sandbox._bytes -= was;
			}
			return result;
		});
	}

	static void Release(void *block) {
		if (!block) {
			return;
		}
		Outside([&](Thread *thread) {
			auto &sandbox = *thread->sandbox;
			sandbox._bytes -= malloc_size(block);
			malloc_zone_free(sandbox._zone, block);
			return true;
		});
	}

	static int StartThread(
			pthread_t *id,
			const pthread_attr_t *attributes,
			void *(*routine)(void*),
			void *argument) {
		return Outside([&](Thread *thread) {
			return StartFor(
				thread->sandbox,
				id,
				attributes,
				routine,
				argument);
		});
	}

	static int StartFor(
			const std::shared_ptr<Sandbox> &sandbox,
			pthread_t *id,
			const pthread_attr_t *attributes,
			void *(*routine)(void*),
			void *argument) {
		auto owned = std::make_unique<Thread>();
		const auto thread = owned.get();
		thread->sandbox = sandbox;
		thread->routine = routine;
		thread->argument = argument;
		{
			const auto lock = std::lock_guard(sandbox->_mutex);
			sandbox->_threads.push_back(std::move(owned));
			++sandbox->_running;
		}
		auto real = pthread_t();
		const auto error = pthread_create(
			&real,
			attributes,
			RunThread,
			thread);
		if (error) {
			const auto lock = std::lock_guard(sandbox->_mutex);
			--sandbox->_running;
			sandbox->_threads.erase(std::find_if(
				begin(sandbox->_threads),
				end(sandbox->_threads),
				[&](const auto &entry) { return entry.get() == thread; }));
			return error;
		}
		pthread_detach(real);
		*id = pthread_t(thread);
		return 0;
	}

	static void *RunThread(void *raw) {
		const auto thread = static_cast<Thread*>(raw);
		const auto sandbox = thread->sandbox;
		const auto self = pthread_self();
		thread->id = self;
		thread->stackBottom = uintptr_t(pthread_get_stackaddr_np(self))
			- pthread_get_stacksize_np(self);
		const auto signalStack = std::make_unique<char[]>(kSignalStackSize);
		auto stack = stack_t();
		stack.ss_sp = signalStack.get();
		stack.ss_size = kSignalStackSize;
		sigaltstack(&stack, nullptr);
		pthread_setspecific(ThreadKey(), thread);
		StorageTouched = 1;

		const auto left = Run(thread);

		{
			auto lock = std::unique_lock(sandbox->_mutex);
			thread->inside = false;
			--sandbox->_running;
			sandbox->_left.notify_all();
			if (left) {
				sandbox->_left.wait(lock, [&] {
					return !sandbox->_running;
				});
			}
		}
		if (!left) {
			__atomic_store_n(&thread->done, 1, __ATOMIC_SEQ_CST);
			WakeWaiting(*sandbox, &thread->done, INT32_MAX);
		}
		pthread_setspecific(ThreadKey(), nullptr);
		thread->sandbox = nullptr;
		stack.ss_flags = SS_DISABLE;
		sigaltstack(&stack, nullptr);
		return nullptr;
	}

	__attribute__((noinline)) static bool Run(Thread *thread) {
		if (sigsetjmp(thread->exit, 1)) {
			return true;
		}
		{
			const auto lock = std::lock_guard(thread->sandbox->_mutex);
			thread->inside = true;
		}
		thread->outside = 0;
		if (thread->sandbox->_stopping) {
			thread->leave();
		}
		thread->routine(thread->argument);
		while (!thread->atExit.empty()) {
			const auto [callback, argument] = thread->atExit.back();
			thread->atExit.pop_back();
			callback(argument);
		}
		thread->outside = 1;
		return false;
	}

	static int JoinThread(pthread_t id) {
		const auto done = &reinterpret_cast<Thread*>(id)->done;
		while (!__atomic_load_n(done, __ATOMIC_SEQ_CST)) {
			Wait(done, 0, -1);
		}
		return 0;
	}

	static void AtThreadExit(void (*callback)(void*), void *argument) {
		Outside([&](Thread *thread) {
			thread->atExit.emplace_back(callback, argument);
			return true;
		});
	}

	static int Wait(
			const uint32_t *address,
			uint32_t value,
			int64_t nanoseconds) {
		return Outside([&](Thread *thread) {
			auto &sandbox = *thread->sandbox;
			auto lock = std::unique_lock(sandbox._waitMutex);
			if (__atomic_load_n(address, __ATOMIC_SEQ_CST) != value) {
				return 0;
			}
			thread->waitsFor = address;
			sandbox._waiting.push_back(thread);
			const auto woken = [&] {
				return !thread->waitsFor || sandbox._stopping;
			};
			const auto limited = (nanoseconds >= 0)
				&& (std::chrono::nanoseconds(nanoseconds) < kMaxWait);
			auto result = 0;
			if (!limited) {
				thread->woken.wait_for(lock, kMaxWait, woken);
			} else if (!thread->woken.wait_for(
					lock,
					std::chrono::nanoseconds(nanoseconds),
					woken)) {
				result = ETIMEDOUT;
			}
			thread->waitsFor = nullptr;
			std::erase(sandbox._waiting, thread);
			return result;
		});
	}

	static void Wake(const uint32_t *address, int count) {
		Outside([&](Thread *thread) {
			WakeWaiting(*thread->sandbox, address, count);
			return true;
		});
	}

	static void WakeWaiting(
			Sandbox &sandbox,
			const uint32_t *address,
			int count) {
		const auto lock = std::lock_guard(sandbox._waitMutex);
		for (const auto thread : sandbox._waiting) {
			if (thread->waitsFor == address) {
				thread->waitsFor = nullptr;
				thread->woken.notify_one();
				if (!--count) {
					break;
				}
			}
		}
	}

	static int Random(void *bytes, size_t size) {
		return Outside([&](Thread *) {
			twidget::platform::randomBytes(
				static_cast<uint8_t*>(bytes),
				size);
			return 0;
		});
	}

	static void Report(const void *bytes, size_t size) {
		Outside([&](Thread *thread) {
			auto &sandbox = *thread->sandbox;
			const auto lock = std::lock_guard(sandbox._mutex);
			const auto text = std::string_view(
				static_cast<const char*>(bytes),
				std::min(size, kMaxReportBytes - sandbox._report.size()));
			for (const auto ch : text) {
				sandbox._report += (ch >= 0x20 && ch <= 0x7e) ? ch : ' ';
			}
			return true;
		});
	}

	static void Stop() {
		if (const auto thread = Thread::Current()) {
			thread->fail("aborted");
		}
		std::abort();
	}

	static void HandleFault(int number, siginfo_t *info, void *context) {
		const auto thread = Thread::Current();
		const auto address = uintptr_t(info->si_addr);
		if (thread
			&& !thread->outside
			&& (address + kStackReserve >= thread->stackBottom)
			&& (address < thread->stackBottom + kStackReserve)
			&& Machine::RunsSandboxCode(context, MemoryLibrary)) {
			thread->fail("stack overflow");
		}
		const auto &old = (number == SIGBUS) ? OldBus : OldSegmentation;
		if (old.sa_flags & SA_SIGINFO) {
			old.sa_sigaction(number, info, context);
		} else if (old.sa_handler == SIG_DFL || old.sa_handler == SIG_IGN) {
			sigaction(number, &old, nullptr);
		} else {
			old.sa_handler(number);
		}
	}

	static void HandleInterrupt(int, siginfo_t *, void *context) {
		const auto thread = Thread::Current();
		if (thread
			&& !thread->outside
			&& thread->sandbox->_stopping
			&& Machine::RunsSandboxCode(context, MemoryLibrary)) {
			thread->leave();
		}
	}

	static void Install() {
		static const auto guard = tele_widget_guard{
			.allocate = Allocate,
			.allocate_zeroed = AllocateZeroed,
			.allocate_aligned = AllocateAligned,
			.reallocate = Reallocate,
			.release = Release,
			.start_thread = StartThread,
			.join_thread = JoinThread,
			.at_thread_exit = AtThreadExit,
			.wait = Wait,
			.wake = Wake,
			.random = Random,
			.report = Report,
			.stop = Stop,
		};
		static const auto handled = [] {
			static_cast<void>(ThreadKey());
			MemoryLibrary = Machine::FindMemoryLibrary();
			auto action = (struct sigaction){};
			sigemptyset(&action.sa_mask);
			action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESTART;
			action.sa_sigaction = HandleFault;
			sigaction(SIGSEGV, &action, &OldSegmentation);
			sigaction(SIGBUS, &action, &OldBus);
			action.sa_sigaction = HandleInterrupt;
			sigaction(kInterruptSignal, &action, nullptr);
			return true;
		}();
		static_cast<void>(handled);
		RestoreStatics();
		tele_widget_guard_install(&guard);
	}

	static double Jump(void *context) {
		return static_cast<Sandbox*>(context)->_killed ? kKilledJump : 0.;
	}

	static size_t Read(void *context, uint8_t *out, size_t size) noexcept {
		return Outside([&](Thread *thread) {
			return thread->sandbox->_stream->read(
				reinterpret_cast<char*>(out),
				size);
		});
	}

	static bool Write(
			void *context,
			const uint8_t *bytes,
			size_t size) noexcept {
		return Outside([&](Thread *thread) {
			return thread->sandbox->_stream->write(std::string_view(
				reinterpret_cast<const char*>(bytes),
				size));
		});
	}

	static void Shutdown(void *context) noexcept {
		Outside([&](Thread *thread) {
			thread->sandbox->_stream->shutdown();
			return true;
		});
	}

	static double ThreadCpuSeconds(void *context) noexcept {
		return twidget::platform::threadCpuSeconds() + Jump(context);
	}

	static double SteadySeconds(void *context) noexcept {
		return twidget::platform::steadySeconds() + Jump(context);
	}

	static int64_t SteadyMicros(void *context) noexcept {
		return int64_t(SteadySeconds(context) * 1e6);
	}

	static int32_t TimeZoneOffset(void *, int64_t epochSeconds) noexcept {
		return Outside([&](Thread *) {
			return twidget::platform::timeZoneOffset(epochSeconds);
		});
	}

	static void RandomBytes(void *, uint8_t *out, size_t size) noexcept {
		Random(out, size);
	}
};

Sandbox::Sandbox(
	std::unique_ptr<twidget::SandboxRemoteStream> stream,
	std::string build,
	Serving serving)
: _stream(std::move(stream))
, _build(std::move(build))
, _serving(serving) {
}

Sandbox::~Sandbox() = default;

std::string Sandbox::start() {
	Hooks::Install();
	_zone = malloc_create_zone(0, 0);
	if (!_zone) {
		return "malloc_create_zone failed";
	}
	malloc_set_zone_name(_zone, "widgets");
	auto attributes = pthread_attr_t();
	pthread_attr_init(&attributes);
	pthread_attr_setstacksize(&attributes, kStackSize);
	auto id = pthread_t();
	const auto error = Hooks::StartFor(
		shared_from_this(),
		&id,
		&attributes,
		[](void *raw) -> void* {
			static_cast<Sandbox*>(raw)->serve();
			return nullptr;
		},
		this);
	pthread_attr_destroy(&attributes);
	if (error) {
		malloc_destroy_zone(std::exchange(_zone, nullptr));
		return "pthread_create failed: "
			+ std::generic_category().message(error);
	}
	return std::string();
}

void Sandbox::serve() {
	const auto stream = tw_helper_stream{
		.context = this,
		.read = Hooks::Read,
		.write = Hooks::Write,
		.shutdown = Hooks::Shutdown,
	};
	const auto platform = tw_helper_platform{
		.context = this,
		.thread_cpu_seconds = Hooks::ThreadCpuSeconds,
		.steady_seconds = Hooks::SteadySeconds,
		.steady_micros = Hooks::SteadyMicros,
		.time_zone_offset = Hooks::TimeZoneOffset,
		.random = Hooks::RandomBytes,
	};
	const auto guarded = tw_helper_lockdown{
		.context = this,
		.lockdown = [](void*, size_t *size) noexcept -> const uint8_t* {
			*size = 0;
			return nullptr;
		},
	};
	const auto highlighting = (_serving == Serving::Highlighting);
	auto size = size_t();
	const auto reason = tw_helper_serve(
		&stream,
		&platform,
		reinterpret_cast<const uint8_t*>(_build.data()),
		_build.size(),
		highlighting ? &guarded : nullptr,
		false,
		highlighting,
		&size);
	Hooks::Outside([&](Thread *) {
		const auto lock = std::lock_guard(_mutex);
		_reason = reason
			? std::string(reinterpret_cast<const char*>(reason), size)
			: "finished";
		_finished = true;
		return true;
	});
	tw_helper_free(reason, size);
	Hooks::Shutdown(nullptr);
}

void Sandbox::fail(const char *reason) {
	auto expected = (const char*)nullptr;
	_failure.compare_exchange_strong(expected, reason);
	_stream->shutdown();
}

bool Sandbox::reserve(size_t bytes) {
	auto now = _bytes.load();
	do {
		if (now > kMemoryLimit || bytes > kMemoryLimit - now) {
			return false;
		}
	} while (!_bytes.compare_exchange_weak(now, now + bytes));
	return true;
}

bool Sandbox::waitLeft(std::chrono::milliseconds timeout) {
	auto lock = std::unique_lock(_mutex);
	_left.wait_for(lock, timeout, [&] { return !_running; });
	return !_running;
}

void Sandbox::interrupt() {
	{
		const auto lock = std::lock_guard(_waitMutex);
		for (const auto thread : _waiting) {
			thread->woken.notify_one();
		}
	}
	const auto lock = std::lock_guard(_mutex);
	for (const auto &thread : _threads) {
		if (thread->inside) {
			pthread_kill(thread->id, kInterruptSignal);
		}
	}
}

bool Sandbox::stop(
		std::chrono::milliseconds exitWait,
		std::chrono::milliseconds killWait) {
	_killed = true;
	_stream->shutdown();
	if (_failure || !waitLeft(exitWait)) {
		const auto till = std::chrono::steady_clock::now() + killWait;
		_stopping = true;
		do {
			interrupt();
		} while (!waitLeft(kInterruptEach)
			&& std::chrono::steady_clock::now() < till);
	}
	if (!waitLeft({})) {
		return false;
	}
	malloc_destroy_zone(std::exchange(_zone, nullptr));
	return true;
}

std::string Sandbox::detail() const {
	const auto lock = std::lock_guard(_mutex);
	const auto failure = _failure.load();
	auto result = _finished
		? _reason
		: std::string(failure ? failure : "interrupted");
	if (!_report.empty()) {
		result += ": " + _report;
	}
	return result + ", at most " + std::to_string(_peak >> 20) + " MB";
}

} // namespace Platform::WidgetHelper

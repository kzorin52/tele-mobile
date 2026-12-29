#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

struct _malloc_zone_t;

namespace twidget {
class SandboxRemoteStream;
} // namespace twidget

namespace Platform::WidgetHelper {

class Sandbox final : public std::enable_shared_from_this<Sandbox> {
public:
	enum class Serving {
		Widgets,
		Highlighting,
	};

	Sandbox(
		std::unique_ptr<twidget::SandboxRemoteStream> stream,
		std::string build,
		Serving serving);
	Sandbox(const Sandbox &other) = delete;
	Sandbox &operator=(const Sandbox &other) = delete;
	~Sandbox();

	[[nodiscard]] std::string start();
	[[nodiscard]] bool stop(
		std::chrono::milliseconds exitWait,
		std::chrono::milliseconds killWait);
	[[nodiscard]] std::string detail() const;

private:
	struct Thread;
	struct Hooks;

	void serve();
	void fail(const char *reason);
	void interrupt();
	[[nodiscard]] bool waitLeft(std::chrono::milliseconds timeout);
	[[nodiscard]] bool reserve(size_t bytes);

	const std::unique_ptr<twidget::SandboxRemoteStream> _stream;
	const std::string _build;
	const Serving _serving = Serving::Widgets;
	_malloc_zone_t *_zone = nullptr;
	std::atomic<size_t> _bytes = 0;
	std::atomic<size_t> _peak = 0;

	mutable std::mutex _mutex;
	std::condition_variable _left;
	std::vector<std::unique_ptr<Thread>> _threads;
	std::string _reason;
	std::string _report;
	int _running = 0;
	bool _finished = false;

	std::mutex _waitMutex;
	std::vector<Thread*> _waiting;

	std::atomic<const char*> _failure = nullptr;
	std::atomic<bool> _killed = false;
	std::atomic<bool> _stopping = false;

};

} // namespace Platform::WidgetHelper

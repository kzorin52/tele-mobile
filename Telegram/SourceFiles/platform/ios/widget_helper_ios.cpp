#include "platform/platform_widget_helper.h"

#include "core/version.h"
#include "platform/ios/widget_sandbox_ios.h"
#include "platform/posix/widget_channel_posix.h"

namespace Platform::WidgetHelper {
namespace {

constexpr auto kExitWait = std::chrono::milliseconds(250);
constexpr auto kKillWait = std::chrono::milliseconds(2000);

std::atomic<int64> Started = 0;

} // namespace

bool Enabled() {
	return true;
}

QString UnsupportedReason() {
	return QString();
}

Launched Launch(const QStringList &arguments) {
	auto channel = CreatePosixChannel();
	if (!channel.error.empty()) {
		return { .error = QString::fromStdString(channel.error) };
	}
	const auto sandbox = std::make_shared<Sandbox>(
		std::move(channel.child),
		std::to_string(AppVersion),
		(arguments.contains(QString::fromLatin1(kHighlightArgument))
			? Sandbox::Serving::Highlighting
			: Sandbox::Serving::Widgets));
	const auto error = sandbox->start();
	if (!error.empty()) {
		return { .error = QString::fromStdString(error) };
	}
	return {
		.stream = std::move(channel.parent),
		.complete = [=](crl::time, crl::time) {
			const auto stopped = sandbox->stop(kExitWait, kKillWait);
			return Completion{
				.detail = QString::fromStdString(sandbox->detail()),
				.reaped = stopped,
			};
		},
		.pid = ++Started,
	};
}

} // namespace Platform::WidgetHelper

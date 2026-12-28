#include "tele/mobile/calls_mobile.h"

#include "base/qt_signal_producer.h"
#include "base/random.h"
#include "calls/calls_call.h"
#include "calls/calls_instance.h"
#include "calls/group/calls_group_call.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_user.h"
#include "platform/platform_call_audio.h"
#include "platform/platform_system_calls.h"
#include "tele/tele_lowercase.h"
#include "ui/widgets/popup_menu.h"
#include "webrtc/platform/webrtc_platform_call_audio.h"
#include "webrtc/webrtc_environment.h"
#include "webrtc/webrtc_video_track.h"
#include "styles/style_calls.h"

#include <QtGui/QGuiApplication>

namespace Tele::Mobile {
namespace {

namespace CallAudio = ::Platform::CallAudio;
namespace SystemCalls = ::Platform::SystemCalls;
using Route = CallAudio::CallRoute;

using CallAudio::kEarpieceRouteId;
using CallAudio::kSpeakerRouteId;

const auto kFrontCamera = QString::fromLatin1(
	Webrtc::Platform::kPhoneFrontCameraId);
const auto kBackCamera = QString::fromLatin1(
	Webrtc::Platform::kPhoneBackCameraId);

struct AudioUse {
	int id = 0;
	CallAudio::CallOptions options;
};

std::vector<AudioUse> AudioUses;
std::optional<AudioUse> AudioActive;
int AudioLastId = 0;

base::flat_map<uint64, base::weak_ptr<Calls::Call>> SystemIds;

[[nodiscard]] bool Same(const AudioUse &a, const AudioUse &b) {
	return (a.id == b.id)
		&& (a.options.video == b.options.video)
		&& (a.options.microphone == b.options.microphone)
		&& (a.options.systemActivates == b.options.systemActivates);
}

void RefreshAudio() {
	auto chosen = (const AudioUse*)nullptr;
	for (const auto &use : AudioUses) {
		if (!chosen
			|| use.options.microphone
			|| !chosen->options.microphone) {
			chosen = &use;
		}
	}
	if (!chosen) {
		if (base::take(AudioActive)) {
			CallAudio::StopCall();
		}
		return;
	} else if (AudioActive && Same(*AudioActive, *chosen)) {
		return;
	}
	const auto &was = AudioActive;
	const auto onlyVideo = was
		&& (was->id == chosen->id)
		&& (was->options.microphone == chosen->options.microphone)
		&& (was->options.systemActivates == chosen->options.systemActivates);
	if (onlyVideo) {
		CallAudio::SetCallVideo(chosen->options.video);
	} else if (!CallAudio::StartCall(chosen->options)) {
		LOG(("Calls Error: Could not start the audio session."));
		AudioActive = std::nullopt;
		return;
	}
	AudioActive = *chosen;
}

void SetAudioUse(int id, std::optional<CallAudio::CallOptions> options) {
	const auto i = ranges::find(AudioUses, id, &AudioUse::id);
	if (!options) {
		if (i == end(AudioUses)) {
			return;
		}
		AudioUses.erase(i);
	} else if (i != end(AudioUses)) {
		i->options = *options;
	} else {
		AudioUses.push_back({ .id = id, .options = *options });
	}
	RefreshAudio();
}

[[nodiscard]] int CreateAudioUse(rpl::lifetime &lifetime) {
	const auto result = ++AudioLastId;
	lifetime.add([=] { SetAudioUse(result, std::nullopt); });
	return result;
}

class CallLink final {
public:
	explicit CallLink(not_null<Calls::Call*> call);
	~CallLink();

private:
	using State = Calls::Call::State;

	void stateChanged(State state);
	void videoChanged();
	void report(bool outgoing);
	void reported(uint64 id, bool accepted);
	void end(State state);
	void refreshAudio();
	void refreshCapture(State state);

	rpl::lifetime _lifetime;
	const not_null<Calls::Call*> _call;
	const int _audio = 0;
	uint64 _id = 0;
	State _state = State::Starting;
	bool _waiting = false;
	bool _deciding = false;
	bool _managed = false;
	bool _migrated = false;
	bool _resumeCamera = false;

};

[[nodiscard]] bool Finished(Calls::Call::State state) {
	using State = Calls::Call::State;
	switch (state) {
	case State::FailedHangingUp:
	case State::Failed:
	case State::HangingUp:
	case State::MigrationHangingUp:
	case State::Ended:
	case State::EndedByOtherDevice:
	case State::Busy: return true;
	default: return false;
	}
}

CallLink::CallLink(not_null<Calls::Call*> call)
: _call(call)
, _audio(CreateAudioUse(_lifetime))
, _waiting(call->isIncomingWaiting()) {
	if (_waiting) {
		_deciding = SystemCalls::Supported();
		crl::on_main(call, [=] {
			if (_waiting && !Finished(_state)) {
				report(false);
			}
		});
	}
	call->stateValue() | rpl::on_next([=](State state) {
		stateChanged(state);
	}, _lifetime);

	rpl::merge(
		call->videoOutgoing()->stateValue() | rpl::to_empty,
		call->videoIncoming()->stateValue() | rpl::to_empty
	) | rpl::on_next([=] {
		videoChanged();
	}, _lifetime);

	call->mutedValue() | rpl::on_next([=](bool muted) {
		if (_managed) {
			SystemCalls::ReportMuted(_id, muted);
		}
	}, _lifetime);
}

CallLink::~CallLink() {
	end(State::HangingUp);
}

void CallLink::stateChanged(State state) {
	_state = state;
	refreshCapture(state);
	if (Finished(state)) {
		end(state);
	} else if (state == State::Requesting && !_id) {
		_waiting = false;
		report(true);
	} else if (_waiting && !_call->isIncomingWaiting()) {
		_waiting = false;
		if (_managed) {
			SystemCalls::RequestAnswer(_id);
			crl::on_main(_call, [call = _call] {
				Core::App().calls().showInfoPanel(call);
			});
		}
	} else if (state == State::Established && _managed) {
		SystemCalls::ReportConnected(_id);
	}
	refreshAudio();
}

void CallLink::refreshCapture(State state) {
	switch (state) {
	case State::MigrationHangingUp:
		_migrated = true;
		break;
	case State::Requesting:
		if (base::take(_resumeCamera)) {
			_call->toggleCameraSharing(true);
		}
		break;
	case State::Busy:
	case State::Ended:
	case State::EndedByOtherDevice:
	case State::Failed:
		if (!_migrated && Core::App().calls().currentCall() == _call) {
			_resumeCamera = (state == State::Busy)
				&& _call->isSharingCamera();
			_call->toggleScreenSharing(std::nullopt);
			_call->toggleCameraSharing(false);
		}
		break;
	default: break;
	}
}

void CallLink::videoChanged() {
	if (_managed) {
		SystemCalls::ReportVideo(
			_id,
			(_call->isSharingVideo()
				|| (_call->videoIncoming()->state()
					!= Webrtc::VideoState::Inactive)));
	}
	refreshAudio();
}

void CallLink::report(bool outgoing) {
	const auto user = _call->user();
	const auto id = (outgoing || !_call->id())
		? base::RandomValue<uint64>()
		: _call->id();
	_id = id;
	_deciding = true;
	SystemIds[id] = base::make_weak(_call);
	const auto info = SystemCalls::CallInfo{
		.id = id,
		.peerId = user->id.value,
		.name = user->name(),
		.video = _call->isSharingVideo(),
	};
	const auto done = crl::guard(_call, [=](bool accepted) {
		reported(id, accepted);
	});
	if (outgoing) {
		SystemCalls::ReportOutgoing(info, done);
	} else {
		SystemCalls::ReportIncoming(info, done);
	}
}

void CallLink::reported(uint64 id, bool accepted) {
	if (_id != id) {
		return;
	}
	_deciding = false;
	_managed = accepted;
	const auto answered = !_waiting
		&& (_call->type() == Calls::Call::Type::Incoming);
	if (!accepted) {
		SystemIds.remove(id);
		if (_waiting && SystemCalls::Supported()) {
			_call->ringInApp();
			Core::App().calls().showInfoPanel(_call);
		}
	} else {
		if (_call->muted()) {
			SystemCalls::ReportMuted(id, true);
		}
		if (answered) {
			SystemCalls::RequestAnswer(id);
		}
	}
	if (answered) {
		Core::App().calls().showInfoPanel(_call);
	}
	refreshAudio();
}

void CallLink::end(State state) {
	const auto id = base::take(_id);
	_deciding = false;
	_managed = false;
	if (!id) {
		return;
	}
	SystemIds.remove(id);
	using Reason = SystemCalls::EndReason;
	switch (state) {
	case State::EndedByOtherDevice:
		SystemCalls::ReportEnded(id, Reason::AnsweredElsewhere);
		break;
	case State::Ended:
	case State::Busy:
		SystemCalls::ReportEnded(id, _waiting
			? Reason::Unanswered
			: Reason::RemoteEnded);
		break;
	case State::Failed:
	case State::FailedHangingUp:
		SystemCalls::ReportEnded(id, Reason::Failed);
		break;
	default:
		SystemCalls::RequestEnd(id);
		break;
	}
}

void CallLink::refreshAudio() {
	const auto inactive = Finished(_state)
		|| _waiting
		|| _deciding
		|| (_state == State::Starting)
		|| (_state == State::WaitingUserConfirmation);
	if (inactive) {
		SetAudioUse(_audio, std::nullopt);
		return;
	}
	SetAudioUse(_audio, CallAudio::CallOptions{
		.video = (_call->isSharingCamera()
			|| (_call->videoIncoming()->state()
				== Webrtc::VideoState::Active)),
		.microphone = true,
		.systemActivates = _managed,
	});
}

[[nodiscard]] Calls::Call *FindCall(uint64 id) {
	const auto i = SystemIds.find(id);
	return (i != end(SystemIds)) ? i->second.get() : nullptr;
}

[[nodiscard]] QString RouteName(const Route &route) {
	switch (route.kind) {
	case Route::Kind::Speaker: return Lower(u"Speaker"_q);
	case Route::Kind::Earpiece: return Lower(u"Phone"_q);
	default: return route.name;
	}
}

[[nodiscard]] std::vector<Route> CurrentRoutes() {
	auto result = std::vector<Route>();
	auto lifetime = rpl::lifetime();
	CallAudio::CallRoutesValue(
	) | rpl::on_next([&](const std::vector<Route> &list) {
		result = list;
	}, lifetime);
	return result;
}

[[nodiscard]] QString CurrentCamera() {
	const auto id = Core::App().settings().cameraDeviceId();
	return id.startsWith(kBackCamera) ? kBackCamera : kFrontCamera;
}

} // namespace

void SetupCalls(not_null<Calls::Instance*> calls) {
	const auto audioUsed = std::make_shared<bool>();
	static auto Lifetime = rpl::lifetime();
	Lifetime.destroy();

	CallAudio::CallReadyValue() | rpl::on_next([=](bool ready) {
		if (ready || *audioUsed) {
			*audioUsed = true;
			Webrtc::Platform::SetCallAudioReady(ready);
		}
	}, Lifetime);

	calls->currentCallValue() | rpl::on_next([=](Calls::Call *call) {
		if (call) {
			call->lifetime().make_state<CallLink>(call);
		}
	}, Lifetime);
	calls->currentGroupCallValue(
	) | rpl::on_next([=](Calls::GroupCall *call) {
		if (call) {
			SetupGroupCallAudio(call);
		}
	}, Lifetime);

	base::qt_signal_producer(
		qGuiApp,
		&QGuiApplication::applicationStateChanged
	) | rpl::filter(
		rpl::mappers::_1 == Qt::ApplicationActive
	) | rpl::on_next([] {
		RefreshAudio();
	}, Lifetime);

	SystemCalls::SetHandlers({
		.answer = [](uint64 id) {
			if (const auto call = FindCall(id)) {
				call->answer();
			}
		},
		.end = [](uint64 id) {
			if (const auto call = FindCall(id)) {
				call->hangup();
			}
		},
		.mute = [](uint64 id, bool muted) {
			if (const auto call = FindCall(id)) {
				call->setMuted(muted);
			}
		},
	});
}

void SetupGroupCallAudio(not_null<Calls::GroupCall*> call) {
	const auto id = CreateAudioUse(call->lifetime());
	call->stateValue(
	) | rpl::on_next([=](Calls::GroupCall::State state) {
		using State = Calls::GroupCall::State;
		if (state != State::Joining
			&& state != State::Connecting
			&& state != State::Joined) {
			SetAudioUse(id, std::nullopt);
			return;
		}
		const auto listening = call->rtmp() || call->videoStream();
		SetAudioUse(id, CallAudio::CallOptions{
			.video = true,
			.microphone = !listening,
		});
	}, call->lifetime());
}

void CallUpdateSkipped(uint64 callId) {
	if (!FindCall(callId)) {
		SystemCalls::ReportEnded(
			callId,
			SystemCalls::EndReason::Unanswered);
	}
}

bool RingsInSystem(not_null<Calls::Call*> call) {
	return SystemCalls::Supported() && call->isIncomingWaiting();
}

rpl::producer<bool> CallSpeakerValue() {
	return CallAudio::CallRoutesValue(
	) | rpl::map([](const std::vector<Route> &list) {
		const auto i = ranges::find(list, true, &Route::current);
		return (i != end(list)) && (i->kind != Route::Kind::Earpiece);
	}) | rpl::distinct_until_changed();
}

rpl::producer<QString> CallRouteNameValue() {
	return CallAudio::CallRoutesValue(
	) | rpl::map([](const std::vector<Route> &list) {
		const auto i = ranges::find(list, true, &Route::current);
		return (i != end(list)) ? RouteName(*i) : Lower(u"Speaker"_q);
	}) | rpl::distinct_until_changed();
}

void ChooseCallRoute(not_null<Ui::RpWidget*> button) {
	const auto list = CurrentRoutes();
	const auto simple = ranges::none_of(list, [](const Route &route) {
		return (route.kind != Route::Kind::Speaker)
			&& (route.kind != Route::Kind::Earpiece);
	});
	if (!simple) {
		ShowCallRoutes(button, st::callDeviceSelectionMenu);
		return;
	}
	const auto i = ranges::find(list, true, &Route::current);
	const auto speaker = (i != end(list))
		&& (i->kind == Route::Kind::Speaker);
	CallAudio::SelectCallRoute(speaker ? kEarpieceRouteId : kSpeakerRouteId);
}

void ShowCallRoutes(
		not_null<Ui::RpWidget*> button,
		const style::PopupMenu &st) {
	const auto menu = Ui::CreateChild<Ui::PopupMenu>(button.get(), st);
	for (const auto &route : CurrentRoutes()) {
		const auto action = menu->addAction(RouteName(route), [=] {
			CallAudio::SelectCallRoute(route.id);
		});
		action->setCheckable(true);
		action->setChecked(route.current);
	}
	if (menu->empty()) {
		delete menu;
		return;
	}
	menu->setForcedVerticalOrigin(Ui::PopupMenu::VerticalOrigin::Bottom);
	menu->popup(button->mapToGlobal(QPoint()));
}

void SwitchCallCamera() {
	const auto back = (CurrentCamera() == kBackCamera);
	Core::App().settings().setCameraDeviceId(
		back ? kFrontCamera : kBackCamera);
}

bool CallCameraMirrored() {
	return (CurrentCamera() == kFrontCamera);
}

} // namespace Tele::Mobile

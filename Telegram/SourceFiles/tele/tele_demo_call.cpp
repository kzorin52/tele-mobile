#include "tele/tele_demo_call.h"

#include "base/call_delayed.h"
#include "base/openssl_help.h"
#include "base/platform/base_platform_info.h"
#include "base/random.h"
#include "base/unixtime.h"
#include "calls/calls_call.h"
#include "calls/calls_instance.h"
#include "core/application.h"
#include "mtproto/mtproto_auth_key.h"
#include "mtproto/mtproto_dh_utils.h"
#include "webrtc/webrtc_audio_output.h"
#include "webrtc/webrtc_video_track.h"
#ifdef DESKTOP_APP_MOBILE
#include "platform/platform_call_audio.h"
#include "platform/platform_system_calls.h"
#endif // DESKTOP_APP_MOBILE

#include <tgcalls/FakeAudioDeviceModule.h>
#include <tgcalls/Instance.h>
#include <tgcalls/StaticThreads.h>
#include <tgcalls/VideoCaptureInterface.h>

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

namespace Tele::Demo {
namespace {

constexpr auto kGenerator = 3;
constexpr auto kRate = 48000;
constexpr auto kPart = kRate / 100;
constexpr auto kToneAmplitude = 700.;
constexpr auto kToneFrequency = 523.;
constexpr auto kAnswerDelay = crl::time(2000);
#ifdef DESKTOP_APP_MOBILE
constexpr auto kPushedDelay = crl::time(3000);
#endif // DESKTOP_APP_MOBILE
constexpr auto kRoomId = uint64(7001);

constexpr auto kPrime = ""
	"c71caeb9c6b1c9048e6c522f70f13f73980d40238e3e21c14934d037563d930f"
	"48198a0aa7c14058229493d22530f4dbfa336f6e0ac925139543aed44cce7c37"
	"20fd51f69458705ac68cd4fe6b6b13abdc9746512969328454f18faf8c595f64"
	"2477fe96bb2a941d5bcd1d4ac8cc49880708fa9b378e3c4f3a9060bee67cf9a4"
	"a4a695811051907e162753b56b0f6b410dba74d8a84b2a14b3144e0ef1284754"
	"fd17ed950d5965b4b9dd46582db1178d169c6bc465b0d6ff9ca3928fef5b9ae4"
	"e418fc15e83ebea0f87fa9ff5eed70050ded2849f47bf959d956850ce929851f"
	"0d8115f635b105ee2e4e15d04b2454bf6f4fadf034b10403119cd8e3b92fcc5b";

[[nodiscard]] bytes::vector Prime() {
	return bytes::make_vector(QByteArray::fromHex(kPrime));
}

template <typename Type>
[[nodiscard]] mtpBuffer Pack(const Type &value) {
	auto result = mtpBuffer();
	value.write(result);
	return result;
}

[[nodiscard]] mtpBuffer PackUpdates(QVector<MTPUpdate> list) {
	return Pack(MTPUpdates(MTP_updates(
		MTP_vector<MTPUpdate>(std::move(list)),
		MTP_vector<MTPUser>(),
		MTP_vector<MTPChat>(),
		MTP_int(base::unixtime::now()),
		MTP_int(0))));
}

[[nodiscard]] QByteArray ToByteArray(bytes::const_span data) {
	return QByteArray(
		reinterpret_cast<const char*>(data.data()),
		int(data.size()));
}

class Tone final : public tgcalls::FakeAudioDeviceModule::Recorder {
public:
	tgcalls::AudioFrame Record() override;

private:
	std::array<int16_t, kPart> _samples = {};
	int64 _position = 0;

};

tgcalls::AudioFrame Tone::Record() {
	for (auto &sample : _samples) {
		const auto phase = 2. * M_PI * kToneFrequency * _position / kRate;
		sample = int16_t(kToneAmplitude * std::sin(phase));
		++_position;
	}
	return {
		.audio_samples = _samples.data(),
		.num_samples = kPart,
		.bytes_per_sample = sizeof(int16_t),
		.num_channels = 1,
		.samples_per_sec = kRate,
		.elapsed_time_ms = 0,
		.ntp_time_ms = 0,
	};
}

class Ear final : public tgcalls::FakeAudioDeviceModule::Renderer {
public:
	bool Render(const tgcalls::AudioFrame &frame) override;

private:
	float64 _sum = 0.;
	int64 _count = 0;

};

bool Ear::Render(const tgcalls::AudioFrame &frame) {
	const auto count = frame.num_samples * frame.num_channels;
	for (auto i = size_t(); i != count; ++i) {
		_sum += float64(frame.audio_samples[i]) * frame.audio_samples[i];
	}
	_count += count;
	if (_count >= int64(kRate) * int64(frame.num_channels) * 2) {
		LOG(("Tele Demo: call partner hears level %1."
			).arg(int(std::sqrt(_sum / _count))));
		_sum = 0.;
		_count = 0;
	}
	return true;
}

} // namespace

struct CallResponder::Remote {
	~Remote() {
		if (instance) {
			instance->stop([](tgcalls::FinalState) {});
		}
	}

	Webrtc::VideoTrack eye{ Webrtc::VideoState::Active };
	int seen = 0;
	std::shared_ptr<tgcalls::VideoCaptureInterface> capture;
	std::unique_ptr<tgcalls::Instance> instance;
	rpl::lifetime lifetime;
};

struct CallResponder::Talk {
	uint64 id = 0;
	uint64 accessHash = 0;
	uint64 userId = 0;
	bool incoming = false;
	bool video = false;
	TimeId date = 0;
	QString version;
	MTP::ModExpFirst half;
	MTP::AuthKey::Data key;
	uint64 fingerprint = 0;
	std::vector<QByteArray> early;
	std::unique_ptr<Remote> remote;
};

CallResponder::CallResponder(uint64 selfId, Fn<void(MTPUpdate)> push)
: _selfId(selfId)
, _push(std::move(push)) {
}

CallResponder::~CallResponder() = default;

MTPPhoneCallProtocol CallResponder::protocol() const {
	auto versions = QVector<MTPstring>();
	if (_talk && !_talk->version.isEmpty()) {
		versions.push_back(MTP_string(_talk->version));
	} else {
		for (const auto &version : tgcalls::Meta::Versions()) {
			versions.push_front(MTP_string(version));
		}
	}
	return MTP_phoneCallProtocol(
		MTP_flags(MTPDphoneCallProtocol::Flag::f_udp_p2p
			| MTPDphoneCallProtocol::Flag::f_udp_reflector),
		MTP_int(65),
		MTP_int(tgcalls::Meta::MaxLayer()),
		MTP_vector<MTPstring>(std::move(versions)));
}

MTPPhoneCall CallResponder::waiting() const {
	using Flag = MTPDphoneCallWaiting::Flag;
	return MTP_phoneCallWaiting(
		MTP_flags(Flag::f_receive_date
			| (_talk->video ? Flag::f_video : Flag())),
		MTP_long(_talk->id),
		MTP_long(_talk->accessHash),
		MTP_int(_talk->date),
		MTP_long(_talk->incoming ? _talk->userId : _selfId),
		MTP_long(_talk->incoming ? _selfId : _talk->userId),
		protocol(),
		MTP_int(_talk->date));
}

MTPPhoneCall CallResponder::confirmed(const QByteArray &half) const {
	using Flag = MTPDphoneCall::Flag;
	return MTP_phoneCall(
		MTP_flags(Flag::f_p2p_allowed
			| (_talk->video ? Flag::f_video : Flag())),
		MTP_long(_talk->id),
		MTP_long(_talk->accessHash),
		MTP_int(_talk->date),
		MTP_long(_talk->incoming ? _talk->userId : _selfId),
		MTP_long(_talk->incoming ? _selfId : _talk->userId),
		MTP_bytes(half),
		MTP_long(_talk->fingerprint),
		protocol(),
		MTP_vector<MTPPhoneConnection>(),
		MTP_int(base::unixtime::now()),
		MTPDataJSON());
}

void CallResponder::ring(uint64 userId, bool video, bool pushed) {
	auto random = bytes::vector(MTP::ModExpFirst::kRandomPowerSize);
	base::RandomFill(random.data(), random.size());
	_talk = std::make_unique<Talk>();
	_talk->id = base::RandomValue<uint64>();
	_talk->accessHash = base::RandomValue<uint64>();
	_talk->userId = userId;
	_talk->incoming = true;
	_talk->video = video;
	_talk->date = base::unixtime::now();
	_talk->half = MTP::CreateModExp(kGenerator, Prime(), random);
	using Flag = MTPDphoneCallRequested::Flag;
	const auto update = MTP_updatePhoneCall(MTP_phoneCallRequested(
		MTP_flags(video ? Flag::f_video : Flag()),
		MTP_long(_talk->id),
		MTP_long(_talk->accessHash),
		MTP_int(_talk->date),
		MTP_long(userId),
		MTP_long(_selfId),
		MTP_bytes(ToByteArray(openssl::Sha256(_talk->half.modexp))),
		protocol()));
#ifdef DESKTOP_APP_MOBILE
	if (pushed) {
		::Platform::SystemCalls::ReportPushedCall({
			.callId = _talk->id,
			.peerId = userId,
			.selfId = _selfId,
			.name = u"Demo"_q,
			.video = video,
		}, [] { LOG(("Tele Demo: the pushed call is reported.")); });
		base::call_delayed(kPushedDelay, crl::guard(this, [=, id = _talk->id] {
			if (_talk && _talk->id == id) {
				_push(update);
			}
		}));
		return;
	}
#endif // DESKTOP_APP_MOBILE
	_push(update);
}

void CallResponder::playBusy() {
	_busy = true;
}

void CallResponder::playStream() {
#ifdef DESKTOP_APP_MOBILE
	namespace Audio = ::Platform::CallAudio;
	const auto start = [] {
		LOG(("Tele Demo: stream audio on: %1.").arg(
			Logs::b(Audio::StartCall({ .microphone = false }))));
	};
	start();
	const auto pulled = std::make_shared<std::atomic<int64>>();
	_stream = std::make_unique<Webrtc::AudioOutput>(
		rpl::single(Webrtc::DeviceResolvedId{
			.type = Webrtc::DeviceType::Playback,
		}),
		[=, position = int64()](
				int16 *samples,
				int frames,
				int channels) mutable {
			for (auto i = 0; i != frames; ++i) {
				const auto value = int16(kToneAmplitude
					* std::sin(2. * M_PI * kToneFrequency
						* position++ / kRate));
				std::fill_n(samples + i * channels, channels, value);
			}
			*pulled += frames;
		});
	const auto at = [&](crl::time delay, Fn<void()> callback) {
		base::call_delayed(delay, crl::guard(this, callback));
	};
	for (auto i = 1; i != 7; ++i) {
		at(i * crl::time(2000), [=] {
			LOG(("Tele Demo: stream played %1 frames.").arg(pulled->load()));
		});
	}
	at(5000, [] {
		LOG(("Tele Demo: stream audio off."));
		Audio::StopCall();
	});
	at(7500, start);
	at(13000, [=] {
		_stream = nullptr;
		Audio::StopCall();
		LOG(("Tele Demo: stream closed."));
	});
#endif // DESKTOP_APP_MOBILE
}

void CallResponder::answer(bool system) {
	if (!system) {
		if (const auto call = Core::App().calls().currentCall()) {
			call->answer();
		}
#ifdef DESKTOP_APP_MOBILE
	} else if (_talk) {
		::Platform::SystemCalls::RequestAnswer(_talk->id);
#endif // DESKTOP_APP_MOBILE
	}
}

void CallResponder::endCurrent(bool rate) {
	if (!_talk) {
		return;
	}
	const auto talk = base::take(_talk);
	using Flag = MTPDphoneCallDiscarded::Flag;
	_push(MTP_updatePhoneCall(MTP_phoneCallDiscarded(
		MTP_flags(Flag::f_reason | (rate ? Flag::f_need_rating : Flag())),
		MTP_long(talk->id),
		MTP_phoneCallDiscardReasonHangup(),
		MTPint())));
}

void CallResponder::accepted() {
	using Flag = MTPDphoneCallAccepted::Flag;
	_push(MTP_updatePhoneCall(MTP_phoneCallAccepted(
		MTP_flags(_talk->video ? Flag::f_video : Flag()),
		MTP_long(_talk->id),
		MTP_long(_talk->accessHash),
		MTP_int(_talk->date),
		MTP_long(_selfId),
		MTP_long(_talk->userId),
		MTP_bytes(ToByteArray(_talk->half.modexp)),
		protocol())));
}

void CallResponder::startRemote(bool outgoing) {
	auto key = std::make_shared<std::array<
		uint8_t,
		tgcalls::EncryptionKey::kSize>>();
	memcpy(key->data(), _talk->key.data(), key->size());
	const auto id = _talk->id;
	_talk->remote = std::make_unique<Remote>();
	const auto remote = _talk->remote.get();
	if (_talk->video && Platform::IsMobile()) {
		remote->capture = std::shared_ptr<tgcalls::VideoCaptureInterface>(
			tgcalls::VideoCaptureInterface::Create(
				tgcalls::StaticThreads::getThreads(),
				"back"));
		remote->capture->setState(tgcalls::VideoState::Active);
	}
	auto descriptor = tgcalls::Descriptor{
		.version = _talk->version.toStdString(),
		.config = tgcalls::Config{
			.initializationTimeout = 30.,
			.receiveTimeout = 20.,
			.enableP2P = true,
			.enableNS = false,
			.enableAGC = false,
			.maxApiLayer = tgcalls::Meta::MaxLayer(),
		},
		.encryptionKey = tgcalls::EncryptionKey(std::move(key), outgoing),
		.videoCapture = remote->capture,
		.stateUpdated = [](tgcalls::State state) {
			LOG(("Tele Demo: call partner state %1.").arg(int(state)));
		},
		.signalBarsUpdated = [](int) {},
		.remoteBatteryLevelIsLowUpdated = [](bool) {},
		.remoteMediaStateUpdated = [](
				tgcalls::AudioState,
				tgcalls::VideoState) {
		},
		.remotePrefferedAspectRatioUpdated = [](float) {},
		.createAudioDeviceModule = tgcalls::FakeAudioDeviceModule::Creator(
			std::make_shared<Ear>(),
			std::make_shared<Tone>(),
			{ .samples_per_sec = kRate, .num_channels = 1 }),
	};
	descriptor.signalingDataEmitted = [=, push = _push](
			const std::vector<uint8_t> &data) {
		const auto bytes = QByteArray(
			reinterpret_cast<const char*>(data.data()),
			int(data.size()));
		crl::on_main([=] {
			push(MTP_updatePhoneCallSignalingData(
				MTP_long(id),
				MTP_bytes(bytes)));
		});
	};
	const auto version = descriptor.version;
	remote->instance = tgcalls::Meta::Create(version, std::move(descriptor));
	if (!remote->instance) {
		LOG(("Tele Demo: no call library %1.").arg(_talk->version));
		return;
	}
	remote->instance->setIncomingVideoOutput(remote->eye.sink());
	remote->eye.renderNextFrame() | rpl::on_next([=] {
		if (!(remote->seen++ % 40)) {
			const auto size = remote->eye.frameSize();
			LOG(("Tele Demo: call partner sees frame %1, %2x%3."
				).arg(remote->seen
				).arg(size.width()
				).arg(size.height()));
		}
		remote->eye.markFrameShown();
	}, remote->lifetime);
	for (const auto &data : base::take(_talk->early)) {
		remote->instance->receiveSignalingData(
			std::vector<uint8_t>(data.begin(), data.end()));
	}
}

MTPInputGroupCall CallResponder::openRoom(Room room) {
	_room = std::move(room);
	return roomInput();
}

MTPGroupCall CallResponder::roomCall() const {
	using Flag = MTPDgroupCall::Flag;
	return MTP_groupCall(
		MTP_flags(Flag::f_title
			| Flag::f_can_start_video
			| Flag::f_messages_enabled),
		MTP_long(kRoomId),
		MTP_long(kRoomId),
		MTP_int(int(_room->people.size()) + (_roomSelfSource ? 1 : 0)),
		MTP_string(_room->title),
		MTPint(),
		MTPint(),
		MTPint(),
		MTPint(),
		MTP_int(30),
		MTP_int(_roomVersion),
		MTPstring(),
		MTPlong(),
		MTPPeer());
}

MTPInputGroupCall CallResponder::roomInput() const {
	return MTP_inputGroupCall(MTP_long(kRoomId), MTP_long(kRoomId));
}

MTPVector<MTPGroupCallParticipant> CallResponder::roomPeople() const {
	auto result = QVector<MTPGroupCallParticipant>();
	const auto now = base::unixtime::now();
	const auto add = [&](uint64 id, int source, bool self, bool muted) {
		using Flag = MTPDgroupCallParticipant::Flag;
		result.push_back(MTP_groupCallParticipant(
			MTP_flags(Flag::f_can_self_unmute
				| (self ? (Flag::f_self | Flag::f_just_joined) : Flag())
				| (muted ? Flag::f_muted : Flag::f_active_date)),
			MTP_peerUser(MTP_long(id)),
			MTP_int(now),
			MTP_int(now),
			MTP_int(source),
			MTPint(),
			MTPstring(),
			MTPlong(),
			MTPGroupCallParticipantVideo(),
			MTPGroupCallParticipantVideo(),
			MTPlong()));
	};
	if (_roomSelfSource) {
		add(_selfId, _roomSelfSource, true, true);
	}
	auto source = 100;
	for (const auto &person : _room->people) {
		add(person.id, source, false, (source % 2) != 0);
		++source;
	}
	return MTP_vector<MTPGroupCallParticipant>(std::move(result));
}

std::optional<mtpBuffer> CallResponder::answer(
		mtpTypeId type,
		const mtpPrime *from,
		const mtpPrime *end,
		crl::time &delay) {
	auto bad = false;
	const auto read = [&]<typename Type>(Type value) {
		bad = bad || !value.read(from, end);
		return value;
	};
	const auto boolTrue = [] {
		return Pack(MTPBool(MTP_boolTrue()));
	};
	const auto reply = [&](const MTPPhoneCall &call) {
		return Pack(MTPphone_PhoneCall(MTP_phone_phoneCall(
			call,
			MTP_vector<MTPUser>())));
	};
	const auto derive = [&](bytes::const_span other) {
		const auto key = MTP::CreateAuthKey(
			other,
			_talk->half.randomPower,
			Prime());
		MTP::AuthKey::FillData(_talk->key, key);
		const auto hash = openssl::Sha1(_talk->key);
		auto fingerprint = uint64();
		memcpy(&fingerprint, hash.data() + 12, sizeof(fingerprint));
		_talk->fingerprint = fingerprint;
	};
	const auto choose = [&](const MTPPhoneCallProtocol &protocol) {
		_talk->version = qs(
			protocol.data().vlibrary_versions().v.front());
		LOG(("Tele Demo: call library %1.").arg(_talk->version));
	};
	switch (type) {
	case mtpc_messages_getDhConfig: {
		auto random = bytes::vector(MTP::ModExpFirst::kRandomPowerSize);
		base::RandomFill(random.data(), random.size());
		return Pack(MTPmessages_DhConfig(MTP_messages_dhConfig(
			MTP_int(kGenerator),
			MTP_bytes(ToByteArray(Prime())),
			MTP_int(1),
			MTP_bytes(ToByteArray(random)))));
	}
	case mtpc_phone_getCallConfig:
		return Pack(MTPDataJSON(MTP_dataJSON(MTP_string("{}"))));
	case mtpc_phone_requestCall: {
		const auto flags = read(MTPint()).v;
		const auto user = read(MTPInputUser());
		read(MTPint());
		read(MTPbytes());
		const auto protocol = read(MTPPhoneCallProtocol());
		if (bad || user.type() != mtpc_inputUser) {
			return std::nullopt;
		}
		auto random = bytes::vector(MTP::ModExpFirst::kRandomPowerSize);
		base::RandomFill(random.data(), random.size());
		_talk = std::make_unique<Talk>();
		_talk->id = base::RandomValue<uint64>();
		_talk->accessHash = base::RandomValue<uint64>();
		_talk->userId = user.c_inputUser().vuser_id().v;
		_talk->video = (flags & 1);
		_talk->date = base::unixtime::now();
		_talk->half = MTP::CreateModExp(kGenerator, Prime(), random);
		choose(protocol);
		base::call_delayed(kAnswerDelay, crl::guard(this, [
				=,
				id = _talk->id] {
			if (!_talk || _talk->id != id) {
				return;
			} else if (base::take(_busy)) {
				_talk = nullptr;
				_push(MTP_updatePhoneCall(MTP_phoneCallDiscarded(
					MTP_flags(MTPDphoneCallDiscarded::Flag::f_reason),
					MTP_long(id),
					MTP_phoneCallDiscardReasonBusy(),
					MTPint())));
			} else {
				accepted();
			}
		}));
		return reply(waiting());
	}
	case mtpc_phone_receivedCall:
	case mtpc_phone_saveCallDebug: return boolTrue();
	case mtpc_phone_acceptCall: {
		read(MTPInputPhoneCall());
		const auto other = read(MTPbytes());
		const auto protocol = read(MTPPhoneCallProtocol());
		if (bad || !_talk) {
			return std::nullopt;
		}
		choose(protocol);
		derive(bytes::make_span(other.v));
		const auto result = reply(waiting());
		base::call_delayed(300, crl::guard(this, [
				=,
				id = _talk->id] {
			if (_talk && _talk->id == id) {
				startRemote(true);
				_push(MTP_updatePhoneCall(
					confirmed(ToByteArray(_talk->half.modexp))));
			}
		}));
		return result;
	}
	case mtpc_phone_confirmCall: {
		read(MTPInputPhoneCall());
		const auto other = read(MTPbytes());
		if (bad || !_talk) {
			return std::nullopt;
		}
		derive(bytes::make_span(other.v));
		startRemote(false);
		return reply(confirmed(ToByteArray(_talk->half.modexp)));
	}
	case mtpc_phone_sendSignalingData: {
		read(MTPInputPhoneCall());
		const auto data = read(MTPbytes());
		if (bad || !_talk) {
			return std::nullopt;
		} else if (_talk->remote && _talk->remote->instance) {
			_talk->remote->instance->receiveSignalingData(
				std::vector<uint8_t>(data.v.begin(), data.v.end()));
		} else {
			_talk->early.push_back(data.v);
		}
		delay = 1;
		return boolTrue();
	}
	case mtpc_phone_discardCall: {
		read(MTPint());
		const auto call = read(MTPInputPhoneCall());
		if (bad) {
			return std::nullopt;
		}
		_talk = nullptr;
		return PackUpdates({ MTP_updatePhoneCall(MTP_phoneCallDiscarded(
			MTP_flags(MTPDphoneCallDiscarded::Flag::f_reason),
			call.data().vid(),
			MTP_phoneCallDiscardReasonHangup(),
			MTPint())) });
	}
	case mtpc_phone_setCallRating: return PackUpdates({});
	}
	if (!_room) {
		return std::nullopt;
	}
	switch (type) {
	case mtpc_phone_getGroupCall:
		return Pack(MTPphone_GroupCall(MTP_phone_groupCall(
			roomCall(),
			roomPeople(),
			MTP_string(),
			MTP_vector<MTPChat>(),
			MTP_vector<MTPUser>())));
	case mtpc_phone_getGroupParticipants:
		return Pack(MTPphone_GroupParticipants(MTP_phone_groupParticipants(
			MTP_int(int(_room->people.size()) + 1),
			roomPeople(),
			MTP_string(),
			MTP_vector<MTPChat>(),
			MTP_vector<MTPUser>(),
			MTP_int(_roomVersion))));
	case mtpc_phone_getGroupCallJoinAs:
		return Pack(MTPphone_JoinAsPeers(MTP_phone_joinAsPeers(
			MTP_vector<MTPPeer>(1, MTP_peerUser(MTP_long(_selfId))),
			MTP_vector<MTPChat>(),
			MTP_vector<MTPUser>())));
	case mtpc_phone_joinGroupCall: {
		const auto flags = read(MTPint()).v;
		read(MTPInputGroupCall());
		read(MTPInputPeer());
		if (flags & (1 << 1)) {
			read(MTPstring());
		}
		const auto params = read(MTPDataJSON());
		if (bad) {
			return std::nullopt;
		}
		const auto parsed = QJsonDocument::fromJson(
			params.data().vdata().v).object();
		_roomSelfSource = int(int64(parsed.value(u"ssrc"_q).toDouble()));
		++_roomVersion;
		const auto connection = R"({"transport":{"candidates":[],)"
			R"("fingerprints":[{"hash":"sha-256","setup":"passive",)"
			R"("fingerprint":")" + QByteArray("00:").repeated(31) + "00\"}],"
			R"("pwd":"demodemodemodemodemodemo","ufrag":"demo"}})";
		return PackUpdates({
			MTP_updateGroupCall(
				MTP_flags(MTPDupdateGroupCall::Flag::f_peer),
				peerToMTP(_room->peer),
				roomCall()),
			MTP_updateGroupCallParticipants(
				roomInput(),
				roomPeople(),
				MTP_int(_roomVersion)),
			MTP_updateGroupCallConnection(
				MTP_flags(0),
				MTP_dataJSON(MTP_bytes(connection))),
		});
	}
	case mtpc_phone_checkGroupCall:
		return Pack(MTP_vector<MTPint>(1, MTP_int(_roomSelfSource)));
	case mtpc_phone_leaveGroupCall:
		_roomSelfSource = 0;
		++_roomVersion;
		return PackUpdates({});
	}
	return std::nullopt;
}

} // namespace Tele::Demo

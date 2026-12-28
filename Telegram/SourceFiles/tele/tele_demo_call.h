#pragma once

#include "base/weak_ptr.h"

namespace Webrtc {
class AudioOutput;
} // namespace Webrtc

namespace Tele::Demo {

class CallResponder final : public base::has_weak_ptr {
public:
	struct Person {
		uint64 id = 0;
		QString name;
	};
	struct Room {
		PeerId peer = 0;
		QString title;
		std::vector<Person> people;
	};

	CallResponder(uint64 selfId, Fn<void(MTPUpdate)> push);
	~CallResponder();

	void ring(uint64 userId, bool video, bool pushed = false);
	void playBusy();
	void playStream();
	MTPInputGroupCall openRoom(Room room);
	void answer(bool system);
	void endCurrent(bool rate = false);

	[[nodiscard]] std::optional<mtpBuffer> answer(
		mtpTypeId type,
		const mtpPrime *from,
		const mtpPrime *end,
		crl::time &delay);

private:
	struct Remote;
	struct Talk;

	[[nodiscard]] MTPPhoneCallProtocol protocol() const;
	[[nodiscard]] MTPPhoneCall confirmed(const QByteArray &half) const;
	[[nodiscard]] MTPPhoneCall waiting() const;
	void startRemote(bool outgoing);
	void accepted();
	[[nodiscard]] MTPGroupCall roomCall() const;
	[[nodiscard]] MTPInputGroupCall roomInput() const;
	[[nodiscard]] MTPVector<MTPGroupCallParticipant> roomPeople() const;

	const uint64 _selfId = 0;
	const Fn<void(MTPUpdate)> _push;
	std::unique_ptr<Talk> _talk;
	std::optional<Room> _room;
	int _roomVersion = 1;
	int _roomSelfSource = 0;
	bool _busy = false;
	std::unique_ptr<Webrtc::AudioOutput> _stream;

};

} // namespace Tele::Demo

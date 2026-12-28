/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/weak_ptr.h"

namespace Main {
class Session;
} // namespace Main

namespace Platform {

class UnsentDrafts final {
public:
	void keep();
	void forget();

private:
	struct Entry {
		base::weak_ptr<Main::Session> session;
		uint64 id = 0;
	};
	std::vector<Entry> _list;

};

} // namespace Platform

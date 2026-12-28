/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "calls/group/calls_group_engine.h"

#include <tgcalls/group/GroupInstanceImpl.h>

namespace Calls::Group {

std::unique_ptr<tgcalls::GroupInstanceInterface> CreateInstance(
		not_null<Main::Session*> session,
		tgcalls::GroupInstanceDescriptor &&descriptor) {
	return nullptr;
}

bool KeepsTransportOnRejoin(
		not_null<const tgcalls::GroupInstanceInterface*> instance) {
	return false;
}

} // namespace Calls::Group

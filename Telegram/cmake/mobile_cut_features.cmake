# This file is part of Telegram Desktop,
# the official desktop application for the Telegram messaging service.
#
# For license and copyright information please follow this link:
# https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL

remove_target_sources(Telegram ${src_loc}
    webauthn/cable_box.cpp
    webauthn/cable_ceremony.cpp
    webauthn/webauthn_common.cpp
)

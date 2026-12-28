# This file is part of Telegram Desktop,
# the official desktop application for the Telegram messaging service.
#
# For license and copyright information please follow this link:
# https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL

# Features the iPhone build leaves out. tele/scripting/tele_script_none_ios.cpp
# and platform/ios/webauthn_ios.cpp answer for the sources removed here.

file(GLOB ios_scripting_sources CONFIGURE_DEPENDS
    RELATIVE ${src_loc}
    ${src_loc}/tele/scripting/*.cpp)
list(REMOVE_ITEM ios_scripting_sources
    tele/scripting/tele_script_icons.cpp
    tele/scripting/tele_script_none_ios.cpp)

remove_target_sources(Telegram ${src_loc}
    ${ios_scripting_sources}
    platform/posix/widget_channel_posix.cpp
    platform/posix/widget_reaping_posix.cpp
    platform/posix/widget_stderr_posix.cpp
    webauthn/cable_box.cpp
    webauthn/cable_ceremony.cpp
    webauthn/webauthn_common.cpp
)

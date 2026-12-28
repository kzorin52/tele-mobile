# This file is part of Telegram Desktop,
# the official desktop application for the Telegram messaging service.
#
# For license and copyright information please follow this link:
# https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL

set(TELE_IOS_BUNDLE_ID "dev.tele.ios" CACHE STRING "Bundle identifier of the iPhone app.")
set(TELE_IOS_HEAVY_JOBS 10 CACHE STRING "How many files of the largest targets are compiled at once.")

if (CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
    set(ios_platform_name iphonesimulator)
    set(ios_supported_platform iPhoneSimulator)
else()
    set(ios_platform_name iphoneos)
    set(ios_supported_platform iPhoneOS)
endif()

target_link_libraries(Telegram PRIVATE desktop-app::external_iconv)
target_link_options(Telegram
PRIVATE
    -Wl,-dead_strip
    -Wl,-stack_size,0x1000000
)

set_property(GLOBAL APPEND PROPERTY JOB_POOLS tele_heavy=${TELE_IOS_HEAVY_JOBS})
set_target_properties(Telegram td_ui PROPERTIES JOB_POOL_COMPILE tele_heavy)

set(ios_api_args ${CMAKE_CURRENT_BINARY_DIR}/api_credentials.rsp)
file(CONFIGURE
    OUTPUT ${ios_api_args}
    CONTENT "-DTDESKTOP_API_ID=@TDESKTOP_API_ID@ -DTDESKTOP_API_HASH=@TDESKTOP_API_HASH@\n"
    @ONLY
)
target_compile_options(Telegram PRIVATE @${ios_api_args})

set(ios_assets ${CMAKE_CURRENT_SOURCE_DIR}/Telegram/ios/Images.xcassets)
set(ios_assets_dst ${CMAKE_CURRENT_BINARY_DIR}/ios_assets)
set(ios_assets_outputs
    ${ios_assets_dst}/Assets.car
    ${ios_assets_dst}/AppIcon60x60@2x.png
)
file(GLOB_RECURSE ios_assets_sources CONFIGURE_DEPENDS ${ios_assets}/*)
file(MAKE_DIRECTORY ${ios_assets_dst})
add_custom_command(
OUTPUT
    ${ios_assets_outputs}
COMMAND
    xcrun actool
    --compile ${ios_assets_dst}
    --platform ${ios_platform_name}
    --minimum-deployment-target ${CMAKE_OSX_DEPLOYMENT_TARGET}
    --target-device iphone
    --app-icon AppIcon
    --output-partial-info-plist ${ios_assets_dst}/partial.plist
    --output-format human-readable-text
    ${ios_assets}
COMMENT "Compiling the iPhone asset catalog"
DEPENDS
    ${ios_assets_sources}
VERBATIM
)

set(ios_resources
    ${ios_assets_outputs}
    ${CMAKE_BINARY_DIR}/lib_ui.rcc
    ${CMAKE_BINARY_DIR}/lib_spellcheck.rcc
    ${CMAKE_BINARY_DIR}/external_tmath.rcc
)
set_source_files_properties(${ios_resources} PROPERTIES GENERATED TRUE)
target_add_resource(Telegram ${ios_resources})

# This file is part of Telegram Desktop,
# the official desktop application for the Telegram messaging service.
#
# For license and copyright information please follow this link:
# https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL

# iOS allows no helper process: there the widget helper's Rust serving runs on
# threads of Telegram. Its library is linked into one object together with
# platform/ios/widget_guard_ios.c, which answers the memory, thread, lock,
# file and environment calls of the Rust code, and only the entry points stay
# visible (cmake/build_widget_helper_ios.cmake).

add_library(lib_widget_guard OBJECT
    ${src_loc}/platform/ios/widget_guard_ios.c
)
target_include_directories(lib_widget_guard PRIVATE ${src_loc})
target_compile_options(lib_widget_guard
PRIVATE
    -fno-builtin
    -Wno-incompatible-library-redeclaration
)

set(widget_helper_rust_extra
    ${CMAKE_CURRENT_LIST_DIR}/build_widget_helper_ios.cmake
    ${third_party_loc}/widget-sandbox/packages/rust/crates/engine/src/validator.rs
    $<TARGET_OBJECTS:lib_widget_guard>
)
set(widget_helper_rust_library ${widget_helper_rust_out}/libtwidget_helper_ffi.a)
if (CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
    set(widget_helper_ios_target aarch64-apple-ios-sim)
else()
    set(widget_helper_ios_target aarch64-apple-ios)
endif()
set(widget_helper_ios_flags
    -arch ${CMAKE_OSX_ARCHITECTURES}
    -isysroot ${CMAKE_OSX_SYSROOT}
    ${CMAKE_C_OSX_DEPLOYMENT_TARGET_FLAG}${CMAKE_OSX_DEPLOYMENT_TARGET}
)
list(JOIN widget_helper_ios_flags "," widget_helper_ios_flags)
find_package(Python3 REQUIRED)

set(widget_helper_rust_platform
    -DHELPER_IOS_TARGET=${widget_helper_ios_target}
    -DHELPER_DEPLOYMENT=${CMAKE_OSX_DEPLOYMENT_TARGET}
    -DHELPER_THIRD_PARTY=${third_party_loc}
    -DHELPER_GUARD=$<TARGET_OBJECTS:lib_widget_guard>
    -DHELPER_COMPILER=${CMAKE_C_COMPILER}
    -DHELPER_FLAGS=${widget_helper_ios_flags}
    -DHELPER_AR=${CMAKE_AR}
    -DHELPER_NM=${CMAKE_NM}
    -DHELPER_PYTHON=${Python3_EXECUTABLE}
    -DHELPER_LTO=ON
)

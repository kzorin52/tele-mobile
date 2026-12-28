cmake_minimum_required(VERSION 3.25)
project(qtprobe LANGUAGES C CXX OBJCXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui GuiPrivate OpenGL Widgets OpenGLWidgets Network Svg)
qt_standard_project_setup()

if (NOT IOS)
    qt_add_executable(qtprobe host.cpp)
    target_link_libraries(qtprobe PRIVATE Qt6::Core Qt6::Gui Qt6::GuiPrivate Qt6::OpenGL Qt6::Widgets Qt6::OpenGLWidgets Qt6::Network Qt6::Svg)
    return()
endif()

qt_add_executable(qtprobe MANUAL_FINALIZATION main.cpp platform.h platform.mm)
target_link_libraries(qtprobe PRIVATE
    Qt6::Core Qt6::Gui Qt6::GuiPrivate Qt6::OpenGL Qt6::Widgets Qt6::OpenGLWidgets Qt6::Network Qt6::Svg
    "-framework UIKit")
target_link_options(qtprobe PRIVATE -Wl,-stack_size,0x1000000)
set_target_properties(qtprobe PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in)
qt_import_plugins(qtprobe INCLUDE Qt6::QWebpPlugin Qt6::QGifPlugin Qt6::QJpegPlugin)
qt_finalize_executable(qtprobe)

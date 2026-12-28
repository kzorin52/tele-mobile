cmake_minimum_required(VERSION 3.25...3.31)

project(TeleHostTools LANGUAGES C CXX)

get_filename_component(tree_loc ../../../.. REALPATH)
get_filename_component(submodules_loc ${tree_loc}/Telegram REALPATH)
get_filename_component(third_party_loc ${submodules_loc}/ThirdParty REALPATH)
get_filename_component(res_loc ${submodules_loc}/Resources REALPATH)

set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

find_package(Qt6 COMPONENTS Core Gui Svg REQUIRED)

include(${tree_loc}/cmake/nice_target_sources.cmake)
include(${tree_loc}/cmake/init_target.cmake)

add_library(common_options INTERFACE)
add_library(desktop-app::common_options ALIAS common_options)
target_compile_definitions(common_options
INTERFACE
    QT_NO_KEYWORDS
    QT_NO_CAST_FROM_BYTEARRAY
    QT_DEPRECATED_WARNINGS_SINCE=0x051500
)

add_library(external_qt INTERFACE)
add_library(desktop-app::external_qt ALIAS external_qt)
target_link_libraries(external_qt INTERFACE Qt6::Core Qt6::Gui Qt6::Svg)

add_library(external_qt_static_plugins INTERFACE)
add_library(desktop-app::external_qt_static_plugins ALIAS external_qt_static_plugins)

add_library(lib_crl INTERFACE)
add_library(desktop-app::lib_crl ALIAS lib_crl)

add_library(lib_base STATIC ${submodules_loc}/lib_base/base/crc32hash.cpp)
add_library(desktop-app::lib_base ALIAS lib_base)
init_target(lib_base)
target_include_directories(lib_base PUBLIC ${submodules_loc}/lib_base)
target_link_libraries(lib_base PUBLIC desktop-app::external_qt)

add_subdirectory(${submodules_loc}/codegen ${CMAKE_BINARY_DIR}/codegen)

get_filename_component(src_loc ${submodules_loc}/SourceFiles REALPATH)
include(${submodules_loc}/cmake/lib_zxcvbn.cmake)
set_target_properties(lib_zxcvbn PROPERTIES EXCLUDE_FROM_ALL TRUE)

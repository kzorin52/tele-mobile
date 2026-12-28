if (MSVC)
    set(CMAKE_C_FLAGS_DEBUG "/O2 /Ob2")
else()
    set(CMAKE_C_FLAGS_DEBUG "-g -O2")
endif()

include(${CMAKE_CURRENT_LIST_DIR}/../lib_quickjs.cmake)
target_compile_definitions(lib_quickjs PRIVATE NDEBUG)

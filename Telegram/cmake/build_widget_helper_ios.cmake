# This file is part of Telegram Desktop,
# the official desktop application for the Telegram messaging service.
#
# For license and copyright information please follow this link:
# https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL

# The iOS part of build_widget_helper_rust.cmake: links the Rust library and
# the guard into one object with sections of its own, hides everything but the
# entry points and fails when a crate gained unsafe code or when the object
# asks the system for anything outside the list below.

set(entries
    _tele_widget_guard_install
    _tw_helper_free
    _tw_helper_serve
)
set(allowed
    # Runtime.
    __Unwind_Backtrace __Unwind_DeleteException __Unwind_GetDataRelBase
    __Unwind_GetIP __Unwind_GetIPInfo __Unwind_GetLanguageSpecificData
    __Unwind_GetRegionStart __Unwind_GetTextRelBase __Unwind_RaiseException
    __Unwind_Resume __Unwind_SetGR __Unwind_SetIP ___error
    ___stack_chk_fail ___stack_chk_guard __tlv_bootstrap _strerror_r
    # Threads and clocks.
    _clock_gettime _pthread_attr_destroy _pthread_attr_init
    _pthread_attr_setstacksize _pthread_setname_np _pthread_threadid_np
    _sched_yield _sysconf
    # Memory and strings.
    _bcmp _bzero _memchr _memcmp _memcpy _memmove _memset _memset_pattern16
    _strcmp _strlen
    # Mathematics.
    ___exp10 ___sincos_stret ___sincosf_stret _acos _acosh _asin _asinh _atan
    _atan2 _atan2f _cbrt _cos _cosf _cosh _exp _expm1 _fmod _fmodf _hypot
    _hypotf _log _log10 _log1p _log2 _pow _sin _sinh _tan _tanf _tanh
)

# On desktop a validator may take 256 MB of the helper process. Here all of
# them share the memory of Telegram, so the engine is built from a tree of
# links with the limit of its validator lowered.
set(source "${HELPER_OUT}/source")
set(sandbox widget-sandbox/packages/rust)
set(engine ${sandbox}/crates/engine)
set(validator ${engine}/src/validator.rs)
function(link_source path)
    if (NOT EXISTS "${source}/${path}")
        file(CREATE_LINK "${HELPER_THIRD_PARTY}/${path}" "${source}/${path}" SYMBOLIC)
    endif()
endfunction()
file(MAKE_DIRECTORY "${source}/${sandbox}/crates")
link_source(twidget)
link_source(nova-safe)
link_source(libprisma)
file(GLOB parts RELATIVE "${HELPER_THIRD_PARTY}"
    "${HELPER_THIRD_PARTY}/${sandbox}/*"
    "${HELPER_THIRD_PARTY}/${sandbox}/crates/*")
list(REMOVE_ITEM parts ${sandbox}/crates ${engine})
foreach (part IN LISTS parts)
    link_source(${part})
endforeach()
file(COPY "${HELPER_THIRD_PARTY}/${engine}"
    DESTINATION "${source}/${sandbox}/crates"
    PATTERN validator.rs EXCLUDE)
file(READ "${HELPER_THIRD_PARTY}/${validator}" original)
string(REPLACE "NovaContext::new(256 << 20," "NovaContext::new(48 << 20," lowered "${original}")
if (lowered STREQUAL original)
    message(FATAL_ERROR "The memory limit of the widget validator was not found in ${validator}.")
endif()
set(current)
if (EXISTS "${source}/${validator}")
    file(READ "${source}/${validator}" current)
endif()
if (NOT lowered STREQUAL current)
    file(WRITE "${source}/${validator}" "${lowered}")
endif()
set(HELPER_ROOT "${source}/twidget/rust")

get_filename_component(cargo "${HELPER_CARGO}" DIRECTORY)
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env ${environment} "PATH=${cargo}:$ENV{PATH}"
        "${HELPER_PYTHON}" -I "${HELPER_ROOT}/tools/unsafe_report.py"
    OUTPUT_VARIABLE report
    ERROR_VARIABLE report
    RESULT_VARIABLE result)
if (NOT result EQUAL 0)
    message(FATAL_ERROR "The widget helper's crates have unexpected unsafe code:\n${report}")
endif()

build(${HELPER_IOS_TARGET}/release/libtwidget_helper_ffi.d
    --target ${HELPER_IOS_TARGET}
    --config profile.release.build-override.strip=false)

# Apple's linker takes three personality routines at most, so the object
# shares the one of Telegram's other Rust library.
set(shared _rust_eh_personality)
set(object "${HELPER_OUT}/twidget_helper_ffi.o")
set(visible "${HELPER_OUT}/twidget_helper_ffi.entries")
list(JOIN entries "\n" names)
file(WRITE "${visible}" "${names}\n${shared}\n")
string(REPLACE "," ";" flags "${HELPER_FLAGS}")
set(link "${HELPER_COMPILER}" ${flags} -r -nostdlib -o "${object}"
    -Wl,-exported_symbols_list,${visible}
    -Wl,-rename_section,__TEXT,__text,__TEXT,__widget_text
    -Wl,-rename_section,__DATA,__data,__DATA,__widget_data
    -Wl,-rename_section,__DATA,__bss,__DATA,__widget_bss)
foreach (entry IN LISTS entries)
    list(APPEND link "-Wl,-u,${entry}")
endforeach()
run(${link}
    "${HELPER_GUARD}"
    "${HELPER_OUT}/target/${HELPER_IOS_TARGET}/release/libtwidget_helper_ffi.a")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env ${environment} "${cargo}/rustc" --print sysroot
    OUTPUT_VARIABLE sysroot
    OUTPUT_STRIP_TRAILING_WHITESPACE)
file(GLOB objcopy "${sysroot}/lib/rustlib/*/bin/rust-objcopy")
if (NOT objcopy)
    message(FATAL_ERROR "rust-objcopy was not found in '${sysroot}'.")
endif()
run("${objcopy}" "--weaken-symbol=${shared}" "${object}")

execute_process(COMMAND "${HELPER_NM}" -u "${object}"
    OUTPUT_VARIABLE imports
    RESULT_VARIABLE result)
string(REGEX MATCHALL "[A-Za-z_][^ \n]*" imports "${imports}")
if (NOT result EQUAL 0 OR NOT imports)
    message(FATAL_ERROR "The widget sandbox's imports could not be read.")
endif()
list(REMOVE_ITEM imports ${allowed})
if (imports)
    list(JOIN imports ", " imports)
    message(FATAL_ERROR "The widget sandbox may not use: ${imports}. Answer them in widget_guard_ios.c.")
endif()

file(REMOVE "${HELPER_OUT}/libtwidget_helper_ffi.a.new")
run("${HELPER_AR}" rcs "${HELPER_OUT}/libtwidget_helper_ffi.a.new" "${object}")
publish("${HELPER_OUT}/libtwidget_helper_ffi.a.new" "${HELPER_OUT}/libtwidget_helper_ffi.a")
file(REMOVE "${HELPER_OUT}/libtwidget_helper_ffi.a.new" "${object}")

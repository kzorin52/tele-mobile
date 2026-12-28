# This file is part of Telegram Desktop,
# the official desktop application for the Telegram messaging service.
#
# For license and copyright information please follow this link:
# https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL

set(DESKTOP_APP_HOST_TOOLS "" CACHE PATH "Folder with the generators built for this machine from build/mobile/host_tools.")

foreach (tool
    codegen_emoji
    codegen_lang
    codegen_style
    zxcvbn_dictgen
    zxcvbn_translit)
    if (NOT EXISTS ${DESKTOP_APP_HOST_TOOLS}/${tool})
        message(FATAL_ERROR "DESKTOP_APP_HOST_TOOLS has no '${tool}', run 'cmake -S ${CMAKE_CURRENT_SOURCE_DIR}/build/mobile/host_tools -B <folder> -DCMAKE_BUILD_TYPE=Release', then 'cmake --build <folder>' and pass -DDESKTOP_APP_HOST_TOOLS=<folder>/bin.")
    endif()
    add_executable(${tool} IMPORTED GLOBAL)
    set_target_properties(${tool} PROPERTIES IMPORTED_LOCATION ${DESKTOP_APP_HOST_TOOLS}/${tool})
endforeach()

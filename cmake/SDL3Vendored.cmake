set(SDL3_INCLUDE_DIR "${CMAKE_CURRENT_LIST_DIR}/../lib/SDL3/include")
set(SDL3_LINUX_DIR "${CMAKE_CURRENT_LIST_DIR}/../lib/linux-x64")
set(SDL3_WINDOWS_DIR "${CMAKE_CURRENT_LIST_DIR}/../lib/windows-x64")

function(_sdl3_import module target)
    if(WIN32)
        set(_runtime "${SDL3_WINDOWS_DIR}/${module}.dll")
        if(MSVC)
            set(_implib "${SDL3_WINDOWS_DIR}/${module}.lib")
        else()
            set(_implib "${SDL3_WINDOWS_DIR}/lib${module}.dll.a")
        endif()
    else()
        set(_runtime "${SDL3_LINUX_DIR}/lib${module}.so.0")
        if(NOT EXISTS "${_runtime}")
            message(FATAL_ERROR "Missing vendored runtime library: ${_runtime}")
        endif()
    endif()

    add_library(${target} SHARED IMPORTED)
    set_target_properties(${target} PROPERTIES
        IMPORTED_LOCATION "${_runtime}"
        INTERFACE_INCLUDE_DIRECTORIES "${SDL3_INCLUDE_DIR}"
    )

    if(WIN32)
        if(NOT EXISTS "${_runtime}")
            message(FATAL_ERROR "Missing vendored runtime library: ${_runtime}")
        endif()
        if(NOT EXISTS "${_implib}")
            message(FATAL_ERROR "Missing vendored import library: ${_implib}")
        endif()
        set_target_properties(${target} PROPERTIES IMPORTED_IMPLIB "${_implib}")
    endif()
endfunction()

function(sdl3_setup_vendored)
    _sdl3_import(SDL3 SDL3::SDL3)
    _sdl3_import(SDL3_image SDL3_image::SDL3_image)
    _sdl3_import(SDL3_ttf SDL3_ttf::SDL3_ttf)
    _sdl3_import(SDL3_mixer SDL3_mixer::SDL3_mixer)
    _sdl3_import(SDL3_net SDL3_net::SDL3_net)

    foreach(_target SDL3_image::SDL3_image SDL3_ttf::SDL3_ttf SDL3_mixer::SDL3_mixer SDL3_net::SDL3_net)
        set_target_properties(${_target} PROPERTIES INTERFACE_LINK_LIBRARIES SDL3::SDL3)
    endforeach()
endfunction()

function(sdl3_copy_runtime_libs target)
    if(WIN32)
        file(GLOB _runtime_libs "${SDL3_WINDOWS_DIR}/*.dll")
        file(GLOB _optional_libs "${SDL3_WINDOWS_DIR}/optional/*.dll")
    else()
        file(GLOB _runtime_libs "${SDL3_LINUX_DIR}/*.so*")
        set(_optional_libs "")
    endif()

    add_custom_target(${target} ALL
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${_runtime_libs}
            ${_optional_libs}
            "${CMAKE_BINARY_DIR}"
        COMMENT "Copying SDL3 runtime libraries next to the executables"
        VERBATIM
    )
endfunction()

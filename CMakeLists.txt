cmake_minimum_required(VERSION 3.28)

project(hackathon2026 VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(SDL3Vendored)
sdl3_setup_vendored()

file(GLOB_RECURSE PROJECT_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h"
)

file(GLOB_RECURSE PROJECT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cxx"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cc"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c++"
)

add_executable(hackathon2026 ${PROJECT_SOURCES} ${PROJECT_HEADERS})
target_include_directories(hackathon2026 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hackathon2026 PRIVATE
    SDL3::SDL3
    SDL3_image::SDL3_image
    SDL3_ttf::SDL3_ttf
    SDL3_mixer::SDL3_mixer
    SDL3_net::SDL3_net
)

if(MSVC)
    target_compile_options(hackathon2026 PRIVATE /W4 /permissive-)
else()
    target_compile_options(hackathon2026 PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(MINGW)
    target_link_options(hackathon2026 PRIVATE -static)
endif()

sdl3_copy_runtime_libs(copy_sdl3_runtime)
add_dependencies(hackathon2026 copy_sdl3_runtime)

add_custom_target(copy_assets ALL
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:hackathon2026>/assets"
    COMMENT "Copying assets"
)
add_dependencies(hackathon2026 copy_assets)

enable_testing()

add_executable(sdl_smoke tests/sdl_smoke.cpp)
target_link_libraries(sdl_smoke PRIVATE
    SDL3::SDL3
    SDL3_image::SDL3_image
    SDL3_ttf::SDL3_ttf
    SDL3_mixer::SDL3_mixer
    SDL3_net::SDL3_net
)
add_dependencies(sdl_smoke copy_sdl3_runtime)
add_test(NAME sdl_smoke COMMAND sdl_smoke)

if(MSVC)
    target_compile_options(sdl_smoke PRIVATE /W4 /permissive-)
else()
    target_compile_options(sdl_smoke PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(MINGW)
    target_link_options(sdl_smoke PRIVATE -static)
endif()

if(UNIX AND NOT APPLE)
    set_target_properties(hackathon2026 sdl_smoke PROPERTIES
        BUILD_RPATH "$ORIGIN"
        INSTALL_RPATH "$ORIGIN"
    )
endif()

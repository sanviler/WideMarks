cmake_minimum_required(VERSION 3.20)
# WideMarks: one application with the native ports of two Acid Software games, Skidmarks (SkidMarks Recomp,
# games/skidmarks) and Ultimate Super Skidmarks (Ultimate SuperSkidMarks Recomp, games/ussm). WideMarks version: set only here
# (window title, Windows file properties); each game has its own version in its CMakeLists.txt. History in CHANGELOG.md.
project(WideMarks VERSION 0.4.7 LANGUAGES C CXX)
set(WM_VERSION_SHORT "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}.${PROJECT_VERSION_PATCH}")
configure_file(app/version.h.in ${CMAKE_BINARY_DIR}/generated/version.h @ONLY)

if(VCPKG_TARGET_TRIPLET MATCHES "static")
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
  add_compile_options(/utf-8)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

option(WM_APP "Build the application, widemarks (needs SDL2)" ON)
option(WM_LINUX_PORTABLE "Linux: build executables for other distributions" OFF)
# developer tools of each game (never released): SK_BUILD_TOOLS in games/skidmarks/CMakeLists.txt

# The application is built WITHOUT any file of the original games: the executables contain only the code of this
# project. At the first start of a game WideMarks asks for the player's own copy, translates the 68000 program to C
# on the player's computer (common/recomp, a C++ port of common/recomp/m68krecomp.py) and compiles it into a module
# (skidcode.dll / .so / .dylib for Skidmarks) with the compiler shipped with WideMarks or the one of the system.

set(AMIGACORE_TESTS OFF CACHE BOOL "" FORCE)
set(AMIGACORE_SDL ${WM_APP} CACHE BOOL "" FORCE)
set(AMIGACORE_STATIC ON CACHE BOOL "" FORCE)
if(WM_APP)
  find_package(SDL2 CONFIG REQUIRED)
endif()
add_subdirectory(common/core)

# CD images of the players' games (CHD through libchdr, BSD-3-Clause, with LZMA SDK, miniz and zstd: THIRD_PARTY.md)
set(CHDR_WANT_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_FUZZER OFF CACHE BOOL "" FORCE)
set(WITH_LZMA_ASM OFF CACHE BOOL "" FORCE)            # plain C everywhere: no MASM / assembler needed by the CI
add_subdirectory(common/ext/libchdr EXCLUDE_FROM_ALL)
add_library(wmdisc STATIC common/disc/disc.cpp)
target_include_directories(wmdisc PUBLIC common)
target_link_libraries(wmdisc PUBLIC chdr-static)

# the runtime of the generated code, carried inside the executable: the first start writes it next to the C files
file(READ common/core/src/amiga/recomp_rt.h WM_RECOMP_RT_TEXT)
configure_file(common/build/recomp_rt_text.h.in ${CMAKE_BINARY_DIR}/generated/recomp_rt_text.h @ONLY)

# shared code (common/): nothing of a game inside, used by every game of the project
add_library(wmcommon STATIC common/ui/pixart.cpp common/ui/vecart.cpp common/build/trackcrisp.cpp
    common/build/toolchain.cpp common/build/trackpool.cpp common/build/module.cpp common/os/settings.cpp common/os/machine_game.cpp common/core/src/platform/png_read.cpp)
target_include_directories(wmcommon PUBLIC common common/core/src ${CMAKE_BINARY_DIR}/generated)
find_package(Threads REQUIRED)
target_link_libraries(wmcommon PUBLIC Threads::Threads ${CMAKE_DL_LIBS})

# the C++ recompiler (no data of any game inside: it works on the player's program at the first start)
add_library(wmrecomp STATIC common/recomp/m68krecomp.cpp)
target_include_directories(wmrecomp PUBLIC common)

# the games
add_subdirectory(games/skidmarks)
add_subdirectory(games/ussm)

# the first start without a window (tests, CI self test)
add_executable(wmbuild tools/wmbuild.cpp)
target_link_libraries(wmbuild PRIVATE skgame usgame)
if(WM_LINUX_PORTABLE AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(wmbuild PRIVATE common/core/src/platform/glibc_compat.cpp)
  target_link_options(wmbuild PRIVATE -static-libstdc++)
endif()

if(WM_APP)
  # the menu of WideMarks and the command line; each game is a library with an entry (common/os/game_entry.h)
  set(WM_APP_SOURCES app/main.cpp app/prepare.cpp)
  if(WIN32)
    set(WM_ICON_FILE "${CMAKE_CURRENT_SOURCE_DIR}/app/widemarks.ico")
    configure_file(app/widemarks.rc.in ${CMAKE_BINARY_DIR}/generated/widemarks.rc @ONLY)
    set_property(SOURCE ${CMAKE_BINARY_DIR}/generated/widemarks.rc APPEND PROPERTY OBJECT_DEPENDS ${WM_ICON_FILE})
    list(APPEND WM_APP_SOURCES ${CMAKE_BINARY_DIR}/generated/widemarks.rc)
  endif()
  add_executable(widemarks WIN32 ${WM_APP_SOURCES})
  target_link_libraries(widemarks PRIVATE skapp usapp amigacore_sdl_static $<TARGET_NAME_IF_EXISTS:SDL2::SDL2main>)
  target_include_directories(widemarks PRIVATE common common/core/src ${CMAKE_BINARY_DIR}/generated)
  # local builds work like the release package: our assets next to the executable, and the upscaler of the
  # remastered tracks when the Framework has it (the release takes both from scripts/package.py)
  add_custom_command(TARGET widemarks POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/games/skidmarks/assets $<TARGET_FILE_DIR:widemarks>/assets/skidmarks)
  add_custom_command(TARGET widemarks POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/games/ussm/assets $<TARGET_FILE_DIR:widemarks>/assets/ussm)
  set(WM_LOCAL_UPSCALER "${CMAKE_CURRENT_SOURCE_DIR}/../../Framework/tools/realesrgan" CACHE PATH "Real-ESRGAN (ncnn-vulkan) copied next to local builds, if it exists")
  if(EXISTS "${WM_LOCAL_UPSCALER}")
    add_custom_command(TARGET widemarks POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory ${WM_LOCAL_UPSCALER} $<TARGET_FILE_DIR:widemarks>/tools/realesrgan)
  endif()
  if(WM_LINUX_PORTABLE AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_sources(widemarks PRIVATE common/core/src/platform/glibc_compat.cpp)
    target_link_options(widemarks PRIVATE -static-libstdc++)
    set_target_properties(widemarks PROPERTIES SKIP_BUILD_RPATH ON)
  endif()
endif()

# developer tool: the C++ recompiler on files (checks that it writes what the Python version writes)
if(SK_BUILD_TOOLS)
  add_executable(wmrecompile tools/wmrecompile.cpp)
  target_link_libraries(wmrecompile PRIVATE wmrecomp)
endif()

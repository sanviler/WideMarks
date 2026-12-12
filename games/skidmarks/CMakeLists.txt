# Skidmarks (Acid Software, 1993, AGA 1.06): SkidMarks Recomp, the game of WideMarks for it (formerly Gripmarks).
# Version of SkidMarks Recomp: set only here (install.ini, window title); history in CHANGELOG.md.
set(SK_VERSION 0.9.5)
configure_file(src/sk/version.h.in ${CMAKE_BINARY_DIR}/generated/sk_version.h @ONLY)

option(SK_BUILD_TOOLS "Build the developer tools of Skidmarks (skrun, skstatic, skverify): they need your own Skidmarks files and Python 3" OFF)

set(SK_SOURCES src/sk/files.cpp src/sk/amios.cpp src/sk/loader.cpp src/sk/mainmenu.cpp src/sk/render.cpp src/sk/remaster.cpp src/sk/carmodels.cpp src/sk/menuart.cpp src/sk/trackart.cpp src/sk/menugfx.cpp src/sk/sound.cpp
    src/sk/music.cpp)

# the port: static CPU, the generated code loaded at runtime; the first start (build of the game code)
add_library(skgame STATIC ${SK_SOURCES} src/sk/build.cpp)
target_include_directories(skgame PUBLIC src)
target_link_libraries(skgame PUBLIC wmcommon amigacore_static wmrecomp ${CMAKE_DL_LIBS})

# the game in WideMarks (window, main loop, first start, sk::gameEntry): needs SDL2
if(WM_APP)
  add_library(skapp STATIC src/sk/game_main.cpp)
  target_link_libraries(skapp PUBLIC skgame amigacore_sdl_static)
endif()

if(SK_BUILD_TOOLS)
  # Developer tools only (never released): the generated code is made at build time from your own files and
  # linked in, next to the 68000 interpreter that serves as reference.
  set(SK_GAME_DATA "" CACHE PATH "Folder with your Skidmarks files: the WHDLoad data folder or the five ADF images")
  if(NOT SK_GAME_DATA)
    # the usual layout: <project>/originali/skidmarks next to <project>/port (or the old Gripmarks folder)
    foreach(d "${PROJECT_SOURCE_DIR}/../originali/skidmarks/SkidmarksAGA/data" "${PROJECT_SOURCE_DIR}/../originali/skidmarks"
              "${PROJECT_SOURCE_DIR}/../../Gripmarks/originali/SkidmarksAGA/data" "${PROJECT_SOURCE_DIR}/../../Gripmarks/originali")
      if(EXISTS "${d}" AND NOT SK_GAME_DATA)
        get_filename_component(SK_GAME_DATA "${d}" ABSOLUTE)
      endif()
    endforeach()
  endif()
  if(NOT SK_GAME_DATA)
    message(FATAL_ERROR "SK_BUILD_TOOLS: set SK_GAME_DATA to the folder with your Skidmarks AGA files")
  endif()
  message(STATUS "Skidmarks files (developer tools): ${SK_GAME_DATA}")
  find_package(Python3 COMPONENTS Interpreter REQUIRED)

  # 1. the reference machine (68000 interpreter): prepares the program image, runs the original code
  add_library(skgame_ref STATIC ${SK_SOURCES})
  target_include_directories(skgame_ref PUBLIC src)
  target_link_libraries(skgame_ref PUBLIC wmcommon amigacore ${CMAKE_DL_LIBS})
  add_executable(skimage tools/src/skimage.cpp)
  target_link_libraries(skimage PRIVATE skgame_ref)

  # 2. static recompilation at build time (Python reference version), C files in build/gen
  set(SK_GEN_DIR ${CMAKE_BINARY_DIR}/gen)
  set(SK_GEN_FILES 8)
  set(SK_GEN_SOURCES ${SK_GEN_DIR}/skid_table.c)
  math(EXPR SK_GEN_LAST "${SK_GEN_FILES} - 1")
  foreach(n RANGE ${SK_GEN_LAST})
    list(APPEND SK_GEN_SOURCES ${SK_GEN_DIR}/skid_${n}.c)
  endforeach()
  set(SK_RECOMP ${PROJECT_SOURCE_DIR}/common/recomp/m68krecomp.py)
  set(SK_SEEDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/recomp/skid_seeds.txt)
  add_custom_command(
    OUTPUT ${SK_GEN_SOURCES}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${SK_GEN_DIR}
    COMMAND skimage "${SK_GAME_DATA}" ${SK_GEN_DIR}/prog.bin ${SK_GEN_DIR}/relocs.txt
    COMMAND Python3::Interpreter ${SK_RECOMP} --image ${SK_GEN_DIR}/prog.bin --base 0x200000 --code-end 0x22B65E
            --relocs ${SK_GEN_DIR}/relocs.txt --seeds ${SK_SEEDS} --files ${SK_GEN_FILES} --name skid --out ${SK_GEN_DIR}
    DEPENDS skimage ${SK_RECOMP} ${SK_SEEDS}
    COMMENT "Recompiling Skidmarks (68000 -> C)"
    VERBATIM)
  add_library(skcode STATIC ${SK_GEN_SOURCES})
  target_include_directories(skcode PRIVATE ${PROJECT_SOURCE_DIR}/common/core/src)
  add_library(skcode_shadow STATIC ${SK_GEN_SOURCES})
  target_include_directories(skcode_shadow PRIVATE ${PROJECT_SOURCE_DIR}/common/core/src)
  target_compile_definitions(skcode_shadow PRIVATE RC_SHADOW)
  foreach(t skcode skcode_shadow)
    if(MSVC)
      target_compile_options(${t} PRIVATE /W0 /bigobj)
    else()
      target_compile_options(${t} PRIVATE -w -O1)
    endif()
  endforeach()

  # the original code on the interpreter (reference), the recompiled code without a window, and the comparison
  add_executable(skrun tools/src/skrun.cpp)
  target_link_libraries(skrun PRIVATE skgame_ref)
  add_executable(skstatic tools/src/skrun.cpp)
  target_link_libraries(skstatic PRIVATE skgame skcode)
  add_executable(skverify tools/src/skverify.cpp)
  target_compile_definitions(skverify PRIVATE RC_SHADOW)
  target_link_libraries(skverify PRIVATE skgame_ref skcode_shadow)
endif()

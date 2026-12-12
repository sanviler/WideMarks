# Ultimate Super Skidmarks (Acid Software / Guildhall, CD, "Super Skidmarks+"): Ultimate SuperSkidMarks Recomp, the
# second game of WideMarks. Version of the game: set only here (install.ini, window title); history in CHANGELOG.md.
set(US_VERSION 0.7.9)
configure_file(src/us/version.h.in ${CMAKE_BINARY_DIR}/generated/us_version.h @ONLY)

option(US_BUILD_TOOLS "Build the developer tools of Ultimate Super Skidmarks (usrun, usstatic, usverify): they need your own files and Python 3" OFF)

set(US_SOURCES src/us/files.cpp src/us/amios.cpp src/us/loader.cpp src/us/render.cpp src/us/trackart.cpp src/us/remaster.cpp src/us/hires.cpp src/us/carart.cpp src/us/menucars.cpp src/us/menuskin.cpp src/us/music.cpp src/us/sound.cpp)

# the port: static CPU, the generated code loaded at runtime; the first start (build of the game code)
add_library(usgame STATIC ${US_SOURCES} src/us/build.cpp)
target_include_directories(usgame PUBLIC src)
target_link_libraries(usgame PUBLIC wmcommon wmdisc amigacore_static wmrecomp ${CMAKE_DL_LIBS})

# the game in WideMarks (window, main loop, first start, us::gameEntry): needs SDL2
if(WM_APP)
  add_library(usapp STATIC src/us/game_main.cpp src/us/gpurace.cpp)
  target_link_libraries(usapp PUBLIC usgame amigacore_sdl_static)
endif()

if(US_BUILD_TOOLS)
  set(US_GAME_DATA "" CACHE PATH "Folder with your Ultimate Super Skidmarks files: the SuperSkidmarks+ folder of the CD")
  if(NOT US_GAME_DATA)
    foreach(d "${PROJECT_SOURCE_DIR}/../analisi/cd/fs/SuperSkidmarks+" "${PROJECT_SOURCE_DIR}/../originali/ussm/SuperSkidmarks+CD/data")
      if(EXISTS "${d}" AND NOT US_GAME_DATA)
        get_filename_component(US_GAME_DATA "${d}" ABSOLUTE)
      endif()
    endforeach()
  endif()
  if(NOT US_GAME_DATA)
    message(FATAL_ERROR "US_BUILD_TOOLS: set US_GAME_DATA to the folder with your Ultimate Super Skidmarks files")
  endif()
  message(STATUS "Ultimate Super Skidmarks files (developer tools): ${US_GAME_DATA}")
  find_package(Python3 COMPONENTS Interpreter REQUIRED)

  add_library(usgame_ref STATIC ${US_SOURCES})
  target_include_directories(usgame_ref PUBLIC src)
  target_link_libraries(usgame_ref PUBLIC wmcommon wmdisc amigacore ${CMAKE_DL_LIBS})
  add_executable(usimage tools/src/usimage.cpp)
  target_link_libraries(usimage PRIVATE usgame_ref)

  # static recompilation at build time (Python reference version, every instruction an entry), C files in build/gen
  set(US_GEN_DIR ${CMAKE_BINARY_DIR}/gen_ussm)
  set(US_GEN_FILES 8)
  set(US_GEN_SOURCES ${US_GEN_DIR}/ussm_table.c)
  math(EXPR US_GEN_LAST "${US_GEN_FILES} - 1")
  foreach(n RANGE ${US_GEN_LAST})
    list(APPEND US_GEN_SOURCES ${US_GEN_DIR}/ussm_${n}.c)
  endforeach()
  set(US_RECOMP ${PROJECT_SOURCE_DIR}/common/recomp/m68krecomp.py)
  add_custom_command(
    OUTPUT ${US_GEN_SOURCES}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${US_GEN_DIR}
    COMMAND usimage "${US_GAME_DATA}" ${US_GEN_DIR}/prog.bin ${US_GEN_DIR}/relocs.txt
    COMMAND Python3::Interpreter ${US_RECOMP} --image ${US_GEN_DIR}/prog.bin --base 0x200000 --code-end 0x2355F2
            --relocs ${US_GEN_DIR}/relocs.txt --all-entries --files ${US_GEN_FILES} --name ussm --out ${US_GEN_DIR}
    DEPENDS usimage ${US_RECOMP}
    COMMENT "Recompiling Ultimate Super Skidmarks (68000 -> C)"
    VERBATIM)
  add_library(uscode STATIC ${US_GEN_SOURCES})
  target_include_directories(uscode PRIVATE ${PROJECT_SOURCE_DIR}/common/core/src)
  add_library(uscode_shadow STATIC ${US_GEN_SOURCES})
  target_include_directories(uscode_shadow PRIVATE ${PROJECT_SOURCE_DIR}/common/core/src)
  target_compile_definitions(uscode_shadow PRIVATE RC_SHADOW)
  foreach(t uscode uscode_shadow)
    if(MSVC)
      target_compile_options(${t} PRIVATE /W0 /bigobj)
    else()
      target_compile_options(${t} PRIVATE -w -O1)
    endif()
  endforeach()

  add_executable(usrun tools/src/usrun.cpp)
  target_link_libraries(usrun PRIVATE usgame_ref)
  add_executable(usstatic tools/src/usrun.cpp)
  target_link_libraries(usstatic PRIVATE usgame uscode)
  if(TARGET amigacore_sdl_static)       # US_GPU=1: the race of REMASTERED MODE also by the graphics card (us/gpurace.h)
    target_sources(usstatic PRIVATE src/us/gpurace.cpp)
    target_link_libraries(usstatic PRIVATE amigacore_sdl_static)
    target_compile_definitions(usstatic PRIVATE US_HAVE_GPU)
  endif()
  add_executable(usverify tools/src/usverify.cpp)
  target_compile_definitions(usverify PRIVATE RC_SHADOW)
  target_link_libraries(usverify PRIVATE usgame_ref uscode_shadow)
endif()

cmake_minimum_required(VERSION 3.25)
project(HuffyChess VERSION 0.1.1 LANGUAGES CXX)

if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
include(GNUInstallDirs)

add_library(chess_core src/chess/Position.cpp src/chess/Game.cpp src/config/Settings.cpp src/engine/Stockfish.cpp src/players/SimpleAI.cpp src/network/LanSession.cpp src/network/LanDiscovery.cpp)
target_include_directories(chess_core PUBLIC src)
if(MSVC)
  target_compile_options(chess_core PRIVATE /W4 /permissive-)
else()
  target_compile_options(chess_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(WIN32)
  target_link_libraries(chess_core PUBLIC ws2_32)
endif()

find_package(SDL2 CONFIG QUIET)
find_package(SDL2_ttf CONFIG QUIET)
find_package(SDL2_mixer CONFIG QUIET)
if(NOT SDL2_FOUND AND WIN32 AND EXISTS "C:/vcpkg/installed/x64-windows/share/sdl2/SDL2Config.cmake")
  find_package(SDL2 CONFIG REQUIRED PATHS "C:/vcpkg/installed/x64-windows/share/sdl2" NO_DEFAULT_PATH)
endif()
if(NOT SDL2_ttf_FOUND AND WIN32 AND EXISTS "C:/vcpkg/installed/x64-windows/share/SDL2_ttf/SDL2_ttfConfig.cmake")
  find_package(SDL2_ttf CONFIG REQUIRED PATHS "C:/vcpkg/installed/x64-windows/share/SDL2_ttf" NO_DEFAULT_PATH)
endif()
set(CHESSLAN_MIXER_TARGET "")
if(TARGET SDL2_mixer::SDL2_mixer)
  set(CHESSLAN_MIXER_TARGET SDL2_mixer::SDL2_mixer)
elseif(TARGET SDL2::SDL2_mixer)
  set(CHESSLAN_MIXER_TARGET SDL2::SDL2_mixer)
elseif(WIN32 AND EXISTS "C:/vcpkg/installed/x64-windows/include/SDL2/SDL_mixer.h" AND EXISTS "C:/vcpkg/installed/x64-windows/lib/SDL2_mixer.lib")
  set(CHESSLAN_MIXER_TARGET "C:/vcpkg/installed/x64-windows/lib/SDL2_mixer.lib")
  set(CHESSLAN_MIXER_INCLUDE "C:/vcpkg/installed/x64-windows/include/SDL2")
endif()
if(NOT CHESSLAN_MIXER_TARGET AND NOT WIN32)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(SDL2_MIXER QUIET IMPORTED_TARGET SDL2_mixer)
    if(TARGET PkgConfig::SDL2_MIXER)
      set(CHESSLAN_MIXER_TARGET PkgConfig::SDL2_MIXER)
    endif()
  endif()
endif()
set(CHESSLAN_MIXER_AVAILABLE OFF)
if(CHESSLAN_MIXER_TARGET)
  set(CHESSLAN_MIXER_AVAILABLE ON)
endif()

# SDL2main supplies WinMain for the SDL build.  Use the GUI subsystem so Windows
# does not briefly show a console before the fullscreen application appears.
if(WIN32)
  add_executable(huffy_chess WIN32 src/main.cpp)
else()
  add_executable(huffy_chess src/main.cpp)
endif()
set_target_properties(huffy_chess PROPERTIES OUTPUT_NAME "huffy-chess")
target_link_libraries(huffy_chess PRIVATE chess_core)
if(WIN32)
  target_sources(huffy_chess PRIVATE resources/huffy-chess.rc)
endif()
if(TARGET SDL2::SDL2 AND TARGET SDL2_ttf::SDL2_ttf AND CHESSLAN_MIXER_AVAILABLE)
  target_sources(huffy_chess PRIVATE
    src/ui/SdlApp.cpp src/ui/PieceAssets.cpp src/ui/Widgets.cpp src/ui/DesktopUi.cpp
    external/imgui/imgui.cpp external/imgui/imgui_draw.cpp external/imgui/imgui_tables.cpp external/imgui/imgui_widgets.cpp
    external/imgui/backends/imgui_impl_sdl2.cpp external/imgui/backends/imgui_impl_sdlrenderer2.cpp)
  target_include_directories(huffy_chess PRIVATE external external/imgui external/imgui/backends ${CHESSLAN_MIXER_INCLUDE})
  target_link_libraries(huffy_chess PRIVATE SDL2::SDL2 SDL2_ttf::SDL2_ttf ${CHESSLAN_MIXER_TARGET})
  target_compile_definitions(huffy_chess PRIVATE CHESSLAN_WITH_SDL=1)
  if(UNIX AND NOT APPLE)
    find_package(X11 QUIET)
    if(X11_FOUND)
      target_link_libraries(huffy_chess PRIVATE X11::X11)
      target_compile_definitions(huffy_chess PRIVATE CHESSLAN_WITH_X11=1)
    endif()
  endif()
  if(WIN32)
    if(CHESSLAN_RUNTIME_DLL_DIRS)
      foreach(runtime_dll_dir IN LISTS CHESSLAN_RUNTIME_DLL_DIRS)
        file(GLOB runtime_dlls "${runtime_dll_dir}/*.dll")
        foreach(runtime_dll IN LISTS runtime_dlls)
          add_custom_command(TARGET huffy_chess POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${runtime_dll}" "$<TARGET_FILE_DIR:huffy_chess>")
        endforeach()
      endforeach()
    else()
      foreach(runtime_dll SDL2.dll SDL2_ttf.dll SDL2_mixer.dll mpg123.dll vorbisfile.dll vorbis.dll ogg.dll wavpackdll.dll freetype.dll brotlicommon.dll brotlidec.dll z.dll bz2.dll libpng16.dll)
        if(EXISTS "C:/vcpkg/installed/x64-windows/bin/${runtime_dll}")
          add_custom_command(TARGET huffy_chess POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
              "C:/vcpkg/installed/x64-windows/bin/${runtime_dll}" "$<TARGET_FILE_DIR:huffy_chess>")
        endif()
      endforeach()
    endif()
    if(EXISTS "${CMAKE_SOURCE_DIR}/external/stockfish/stockfish/stockfish-windows-x86-64.exe")
      add_custom_command(TARGET huffy_chess POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:huffy_chess>/stockfish"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_SOURCE_DIR}/external/stockfish/stockfish/stockfish-windows-x86-64.exe"
          "$<TARGET_FILE_DIR:huffy_chess>/stockfish/stockfish-windows-x86-64.exe"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_SOURCE_DIR}/external/stockfish/stockfish/Copying.txt"
          "$<TARGET_FILE_DIR:huffy_chess>/stockfish/Copying.txt")
    endif()
    target_link_libraries(huffy_chess PRIVATE windowscodecs)
    install(FILES
      "C:/vcpkg/installed/x64-windows/bin/SDL2.dll"
      "C:/vcpkg/installed/x64-windows/bin/SDL2_ttf.dll"
      "C:/vcpkg/installed/x64-windows/bin/SDL2_mixer.dll"
      "C:/vcpkg/installed/x64-windows/bin/mpg123.dll"
      "C:/vcpkg/installed/x64-windows/bin/vorbisfile.dll"
      "C:/vcpkg/installed/x64-windows/bin/vorbis.dll"
      "C:/vcpkg/installed/x64-windows/bin/ogg.dll"
      "C:/vcpkg/installed/x64-windows/bin/wavpackdll.dll"
      "C:/vcpkg/installed/x64-windows/bin/freetype.dll"
      "C:/vcpkg/installed/x64-windows/bin/brotlicommon.dll"
      "C:/vcpkg/installed/x64-windows/bin/brotlidec.dll"
      "C:/vcpkg/installed/x64-windows/bin/z.dll"
      "C:/vcpkg/installed/x64-windows/bin/bz2.dll"
      "C:/vcpkg/installed/x64-windows/bin/libpng16.dll"
      "${CMAKE_SOURCE_DIR}/huffy.png"
      DESTINATION ${CMAKE_INSTALL_BINDIR})
    if(EXISTS "${CMAKE_SOURCE_DIR}/external/stockfish/stockfish/stockfish-windows-x86-64.exe")
      install(FILES
        "${CMAKE_SOURCE_DIR}/external/stockfish/stockfish/stockfish-windows-x86-64.exe"
        "${CMAKE_SOURCE_DIR}/external/stockfish/stockfish/Copying.txt"
        DESTINATION ${CMAKE_INSTALL_BINDIR}/stockfish)
    endif()
  endif()
  add_custom_command(TARGET huffy_chess POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:huffy_chess>/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/huffy.png" "$<TARGET_FILE_DIR:huffy_chess>/huffy.png")
else()
  message(WARNING "SDL2 was not found: Huffy Chess will build as a diagnostic console app.")
endif()

install(TARGETS huffy_chess RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY assets/ DESTINATION ${CMAKE_INSTALL_BINDIR}/assets PATTERN "branding" EXCLUDE)
if(UNIX AND NOT APPLE)
  install(FILES resources/huffy-chess.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES assets/branding/huffy-icon.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps RENAME huffy-chess.png)
endif()
set(CPACK_PACKAGE_NAME "Huffy Chess")
set(CPACK_PACKAGE_VENDOR "Huffy Chess")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_CONTACT "Rod Huffaker <rod.huffaker@gmail.com>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Native C++20 chess app with local play, LAN multiplayer, and a built-in AI")
if(WIN32)
  set(CPACK_GENERATOR "NSIS64")
  set(CPACK_NSIS_DISPLAY_NAME "Huffy Chess")
  set(CPACK_NSIS_PACKAGE_NAME "Huffy Chess")
  set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
  set(CPACK_NSIS_MUI_ICON "${CMAKE_SOURCE_DIR}/assets/branding/huffy-chess.ico")
  set(CPACK_NSIS_MUI_UNIICON "${CMAKE_SOURCE_DIR}/assets/branding/huffy-chess.ico")
  set(CPACK_NSIS_INSTALLED_ICON_NAME "bin/huffy-chess.exe")
  set(CPACK_PACKAGE_EXECUTABLES "huffy-chess" "Huffy Chess")
  set(CPACK_NSIS_MUI_FINISHPAGE_RUN "huffy-chess.exe")
  set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS
    "MessageBox MB_YESNO|MB_ICONQUESTION \\\"Create a desktop shortcut for Huffy Chess?\\\" IDNO noDesktopShortcut\nCreateShortCut \\\"$DESKTOP/Huffy Chess.lnk\\\" \\\"$INSTDIR/bin/huffy-chess.exe\\\"\nnoDesktopShortcut:")
  set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS "Delete \\\"$DESKTOP/Huffy Chess.lnk\\\"")
elseif(UNIX AND NOT APPLE)
  set(CPACK_GENERATOR "DEB")
  set(CPACK_DEBIAN_PACKAGE_NAME "huffy-chess")
  set(CPACK_DEBIAN_FILE_NAME "DEB-DEFAULT")
  set(CPACK_DEBIAN_PACKAGE_SECTION "games")
  set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/rodhuffaker/HuffyChess")
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "stockfish")
endif()
include(CPack)

enable_testing()
add_executable(chess_core_tests tests/chess_core_tests.cpp)
target_link_libraries(chess_core_tests PRIVATE chess_core)
add_test(NAME chess_core_tests COMMAND chess_core_tests)
add_executable(lan_session_tests tests/lan_session_tests.cpp)
target_link_libraries(lan_session_tests PRIVATE chess_core)
add_test(NAME lan_session_tests COMMAND lan_session_tests)
add_executable(stockfish_wrapper_tests tests/stockfish_wrapper_tests.cpp)
target_link_libraries(stockfish_wrapper_tests PRIVATE chess_core)
add_test(NAME stockfish_wrapper_tests COMMAND stockfish_wrapper_tests)
set_tests_properties(stockfish_wrapper_tests PROPERTIES TIMEOUT 30)
set(CHESSLAN_STOCKFISH_EXE "${CMAKE_SOURCE_DIR}/external/stockfish/stockfish/stockfish-windows-x86-64.exe")
if(WIN32 AND EXISTS "${CHESSLAN_STOCKFISH_EXE}")
  add_executable(stockfish_smoke tests/stockfish_smoke.cpp)
  target_link_libraries(stockfish_smoke PRIVATE chess_core)
  add_test(NAME stockfish_smoke COMMAND stockfish_smoke "${CHESSLAN_STOCKFISH_EXE}")
  set_tests_properties(stockfish_smoke PROPERTIES TIMEOUT 20)
endif()
if(TARGET SDL2::SDL2 AND CHESSLAN_MIXER_AVAILABLE)
  add_executable(audio_smoke tests/audio_smoke.cpp)
  target_include_directories(audio_smoke PRIVATE external ${CHESSLAN_MIXER_INCLUDE})
  target_link_libraries(audio_smoke PRIVATE SDL2::SDL2 ${CHESSLAN_MIXER_TARGET})
  add_test(NAME audio_smoke COMMAND audio_smoke)
  set_tests_properties(audio_smoke PROPERTIES WORKING_DIRECTORY "${CMAKE_BINARY_DIR}" ENVIRONMENT "SDL_AUDIODRIVER=dummy")
endif()

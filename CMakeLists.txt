cmake_minimum_required(VERSION 3.16)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" CHROMA_VERSION)
string(STRIP "${CHROMA_VERSION}" CHROMA_VERSION)
project(chroma VERSION ${CHROMA_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# The UI uses Unicode box drawing and music symbols, which need the
# wide-character ncurses build for correct column accounting. Prefer an
# explicit ncursesw (Homebrew keg on macOS), then wide find_package, then
# plain curses as a last resort (ASCII fallback still runs).
find_library(NCURSESW_LIBRARY ncursesw
  HINTS /opt/homebrew/opt/ncurses/lib /usr/local/opt/ncurses/lib)
find_path(NCURSESW_INCLUDE_DIR curses.h
  HINTS /opt/homebrew/opt/ncurses/include /usr/local/opt/ncurses/include)
if(NCURSESW_LIBRARY AND NCURSESW_INCLUDE_DIR)
  set(CURSES_LIBRARIES ${NCURSESW_LIBRARY})
  set(CURSES_INCLUDE_DIRS ${NCURSESW_INCLUDE_DIR})
  set(CURSES_FOUND TRUE)
else()
  set(CURSES_NEED_NCURSES TRUE)
  set(CURSES_NEED_WIDE TRUE)
  find_package(Curses QUIET)
  if(NOT CURSES_FOUND)
    set(CURSES_NEED_WIDE FALSE)
    find_package(Curses REQUIRED)
  endif()
endif()

# Pure game core: no ncurses, no audio. Shared by the game and the tests.
add_library(chroma_core STATIC
  src/music.cpp
  src/content.cpp
  src/theme.cpp
  src/game.cpp
)
target_include_directories(chroma_core PUBLIC src)

add_executable(chroma
  src/main.cpp
  src/tui.cpp
  src/audio.cpp
)
target_include_directories(chroma PRIVATE ${CURSES_INCLUDE_DIRS} third_party)
target_link_libraries(chroma PRIVATE chroma_core ${CURSES_LIBRARIES})

if(APPLE)
  target_link_libraries(chroma PRIVATE
    "-framework CoreFoundation"
    "-framework CoreAudio"
    "-framework AudioToolbox"
    "-framework AudioUnit"
  )
elseif(WIN32)
  # miniaudio runtime-links its native Windows backends; MSYS2's ncursesw
  # supplies the terminal runtime. No extra system libraries are needed.
else()
  find_package(Threads REQUIRED)
  target_link_libraries(chroma PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)
endif()

enable_testing()
add_executable(music_tests tests/music_tests.cpp)
target_link_libraries(music_tests PRIVATE chroma_core)
add_test(NAME music_tests COMMAND music_tests)

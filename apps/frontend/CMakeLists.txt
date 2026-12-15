# SPDX-License-Identifier: GPL-3.0-or-later
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

qt_add_executable(zen1-arcade
    main.cpp
    backend.hpp backend.cpp
    art_cache.hpp art_cache.cpp
    artwork_fetcher.hpp artwork_fetcher.cpp
    input_watcher.hpp input_watcher.cpp
    intro_audio.hpp intro_audio.cpp
    menu_music.hpp menu_music.cpp
    qml.qrc)

target_link_libraries(zen1-arcade PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Network
    zen1::common zen1::input zen1::display SDL3::SDL3 Threads::Threads)

install(TARGETS zen1-arcade RUNTIME DESTINATION bin)

# The downloader on its own (no window): checked against local mock servers and the real providers by the build server.
qt_add_executable(zen1_artwork_fetch_test artwork_fetch_test.cpp artwork_fetcher.cpp)
target_link_libraries(zen1_artwork_fetch_test PRIVATE Qt6::Core Qt6::Gui Qt6::Network zen1::common Threads::Threads)

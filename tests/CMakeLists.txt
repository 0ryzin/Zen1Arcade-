# SPDX-License-Identifier: GPL-3.0-or-later
add_executable(zen1_tests
    main.cpp
    test_display_plan.cpp
    test_settings.cpp
    test_data_root.cpp
    test_assignment.cpp
    test_edid.cpp
    test_cps1.cpp
    test_pacman.cpp
    test_galaxian.cpp test_konami.cpp
    test_neogeo.cpp
    test_gesture.cpp
    test_cps2.cpp test_cps1_qsound.cpp
    test_c1942.cpp
    test_consoles.cpp
    test_menu_nav.cpp
    test_dkong.cpp
    test_fourway.cpp
    test_sys256.cpp
    test_collections.cpp
    test_artwork_fetch.cpp
    test_ps2.cpp
    test_game_controls.cpp
    test_high_scores.cpp
    ../apps/engine/library_scan.cpp)
target_include_directories(zen1_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ../machines/dkong ../apps/engine)
if(TARGET SDL3::SDL3)
    find_package(Threads REQUIRED)
    target_sources(zen1_tests PRIVATE test_sfx.cpp ../apps/frontend/intro_audio.cpp)
    target_include_directories(zen1_tests PRIVATE ../apps/frontend)
    target_link_libraries(zen1_tests PRIVATE SDL3::SDL3 Threads::Threads)
endif()
target_link_libraries(zen1_tests PRIVATE zen1::common zen1::input zen1::display zen1::machines)
add_test(NAME zen1_tests COMMAND zen1_tests)

if(ZEN1_WITH_SYS256)
    target_compile_definitions(zen1_tests PRIVATE ZEN1_HAVE_SYS256=1)
endif()

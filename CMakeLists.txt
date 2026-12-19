# Dock UI - the shared liquid-glass look for our recomps.
#
# Both libraries are INTERFACE libraries: their sources compile inside the game's own target, so
# they pick up that target's ImGui and SDK include paths (rexglue_setup_target provides both)
# and need no paths of their own. A game adds this folder and links one of them:
#
#   add_subdirectory(thirdparty/dock-ui)
#   target_link_libraries(mygame PRIVATE dock_ui_rex)   # ReX games: toasts + achievements panel
#   target_link_libraries(mygame PRIVATE dock_ui_rex13) # ReX SDK 0.13 games: dock::rex13::App, toasts, achievements, key rows, menus
#   target_link_libraries(mygame PRIVATE dock_ui)       # any ImGui host: drawing kit + settings sheet
#   dock_ui_copy_fonts(mygame)                          # Inter in dock-fonts, for non-Windows
#
# Game code includes <dock/dock_ui.h>, <dock/dock_settings.h>, <dock/dock_toasts.h>,
# <dock/dock_achievements.h>, <dock/dock_perf.h>, <dock/dock_pad.h>, <dock/dock_debug_window.h>, <dock/dock_performance.h>,
# <dock/dock_toast_stack.h>, <dock/dock_input.h>, <dock/rex13/dock_performance.h>,
# <dock/dock_achievements_sheet.h>, <dock/rex13/dock_app.h>, <dock/rex13/dock_achievements.h>,
# <dock/rex13/dock_keys.h>, <dock/rex13/dock_settings_menu.h>, <dock/rex13/dock_toasts.h>,
# <dock/rex13/dock_pads.h>.

cmake_minimum_required(VERSION 3.25)
project(dock_ui LANGUAGES CXX)

# Core: theme, fonts, glass shapes, text and motion helpers, the settings sheet, and the
# performance window with the frame timing it reads. Needs only ImGui.
add_library(dock_ui INTERFACE)
target_sources(dock_ui INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/dock_ui.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/dock_settings.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/dock_perf.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/dock_debug_window.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/dock_pad.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/dock_toast_stack.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/dock_achievements_sheet.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/dock_config_file.cpp
)
target_include_directories(dock_ui INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(dock_ui INTERFACE cxx_std_20)

# ReX layer: toasts and the achievements panel, built on the ReXGlue SDK's achievement store,
# ImGuiDialog and icon cache.
add_library(dock_ui_rex INTERFACE)
target_sources(dock_ui_rex INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex/dock_toasts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex/dock_achievements.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex/dock_app.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex/dock_performance.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex/dock_settings_menu.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex/dock_input.cpp
)
target_link_libraries(dock_ui_rex INTERFACE dock_ui)

# ReX layer for SDK 0.13 (rex::app::TitleApp, IUISystem): dock::rex13::App, toasts, the
# achievements panel and unlock toasts (with SDK patch 0027), key rows for the settings sheet, the
# performance overlay on a key and the settings menu.
# Games on 0.13 link this instead of dock_ui_rex, whose pieces need SDK 0.10.
add_library(dock_ui_rex13 INTERFACE)
target_sources(dock_ui_rex13 INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex13/dock_performance.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex13/dock_settings_menu.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex13/dock_toasts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex13/dock_pads.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex13/dock_host_pad.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex13/dock_achievements.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex13/dock_keys.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex13/dock_app.cpp
)
target_link_libraries(dock_ui_rex13 INTERFACE dock_ui)

# Tests of the core's logic (tests/), on by default only when Dock UI is built on its own:
#   cmake -S . -B out/tests && cmake --build out/tests && ctest --test-dir out/tests
option(DOCK_UI_TESTS "Build Dock UI's tests" ${PROJECT_IS_TOP_LEVEL})
if(DOCK_UI_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# Dock UI's bundled font (Inter, SIL Open Font License; fonts/OFL.txt). Copies it into a
# dock-fonts folder next to the game's executable, where AddFonts looks for it. On Windows
# Segoe UI still comes first; elsewhere Inter is the face. Ship dock-fonts with the game.
#
#   dock_ui_copy_fonts(mygame)
set(DOCK_UI_FONTS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/fonts CACHE INTERNAL "")
function(dock_ui_copy_fonts target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${DOCK_UI_FONTS_DIR} $<TARGET_FILE_DIR:${target}>/dock-fonts
        VERBATIM
    )
endfunction()

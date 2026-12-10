# Dock UI - the shared liquid-glass look for our recomps.
#
# Both libraries are INTERFACE libraries: their sources compile inside the game's own target, so
# they pick up that target's ImGui and SDK include paths (rexglue_setup_target provides both)
# and need no paths of their own. A game adds this folder and links one of them:
#
#   add_subdirectory(thirdparty/dock-ui)
#   target_link_libraries(mygame PRIVATE dock_ui_rex)   # ReX games: toasts + achievements panel
#   target_link_libraries(mygame PRIVATE dock_ui)       # any ImGui host: the drawing kit only
#
# Game code includes <dock/dock_ui.h>, <dock/dock_toasts.h>, <dock/dock_achievements.h>.

cmake_minimum_required(VERSION 3.25)
project(dock_ui LANGUAGES CXX)

# Core: theme, fonts, glass shapes, text and motion helpers. Needs only ImGui.
add_library(dock_ui INTERFACE)
target_sources(dock_ui INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/core/dock_ui.cpp
)
target_include_directories(dock_ui INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(dock_ui INTERFACE cxx_std_20)

# ReX layer: toasts and the achievements panel, built on the ReXGlue SDK's achievement store,
# ImGuiDialog and icon cache.
add_library(dock_ui_rex INTERFACE)
target_sources(dock_ui_rex INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex/dock_toasts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/rex/dock_achievements.cpp
)
target_link_libraries(dock_ui_rex INTERFACE dock_ui)

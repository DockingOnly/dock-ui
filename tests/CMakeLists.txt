# Dock UI's tests: the core's logic (the settings sheet, the toast stack, the settings-file
# writer), headless. Needs only ImGui's source: DOCK_UI_IMGUI_DIR, or fetched (v1.92.5, the
# ReXGlue SDKs' version).
#
#   cmake -S . -B out/tests -DDOCK_UI_TESTS=ON [-DDOCK_UI_IMGUI_DIR=<imgui folder>]
#   cmake --build out/tests --config Debug
#   ctest --test-dir out/tests -C Debug --output-on-failure

set(DOCK_UI_IMGUI_DIR "" CACHE PATH "ImGui 1.92 source folder for the tests (empty: fetched)")
if(NOT DOCK_UI_IMGUI_DIR)
    include(FetchContent)
    FetchContent_Declare(dock_ui_imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG v1.92.5
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(dock_ui_imgui)
    set(DOCK_UI_IMGUI_DIR ${dock_ui_imgui_SOURCE_DIR})
endif()

add_library(dock_ui_test_imgui STATIC
    ${DOCK_UI_IMGUI_DIR}/imgui.cpp
    ${DOCK_UI_IMGUI_DIR}/imgui_draw.cpp
    ${DOCK_UI_IMGUI_DIR}/imgui_tables.cpp
    ${DOCK_UI_IMGUI_DIR}/imgui_widgets.cpp
)
target_include_directories(dock_ui_test_imgui PUBLIC ${DOCK_UI_IMGUI_DIR})

add_executable(dock_ui_tests dock_tests.cpp)
target_link_libraries(dock_ui_tests PRIVATE dock_ui dock_ui_test_imgui)
add_test(NAME dock_ui_tests COMMAND dock_ui_tests)
if(WIN32)
    # As the games' builds have it: the CRT's getenv warnings off.
    target_compile_definitions(dock_ui_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()

# The build check (.github/workflows/build.yml) turns Dock UI's own warnings into errors. ImGui is
# built as it comes.
option(DOCK_UI_WARNINGS_AS_ERRORS "Dock UI's files with warnings as errors" OFF)
if(DOCK_UI_WARNINGS_AS_ERRORS)
    if(MSVC)
        target_compile_options(dock_ui_tests PRIVATE /W3 /WX)
    else()
        target_compile_options(dock_ui_tests PRIVATE -Wall -Werror)
    endif()
endif()

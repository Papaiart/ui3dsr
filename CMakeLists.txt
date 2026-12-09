cmake_minimum_required(VERSION 3.16)

project(UI3DSR
    VERSION 0.1.0
    DESCRIPTION "UI3DSR - an immediate-mode C99 UI for games: menus with a gamepad, a HUD, pixel fonts with accents"
    LANGUAGES C
)

#   cmake -S . -B build
#   cmake --build build --config Release
#   ctest --test-dir build -C Release --output-on-failure
#   build/Release/ui3dsr_menu.exe out        (a menu drawn into a plain buffer, saved as BMP files)
#
# UI3DSR builds on its own or as a subdirectory or FetchContent subproject of an application: link ui3dsr::ui3dsr
# (the UI and the framebuffer backend), and ui3dsr::r3dsr for the R3DSR backend. That one is built only where
# there is an r3dsr::r3dsr target: make R3DSR available first. On its own, UI3DSR downloads R3DSR (the commit
# below, checked against its hash) for the test that holds the two backends to the same pixels; to use a copy
# you already have instead: -DFETCHCONTENT_SOURCE_DIR_R3DSR=path/to/r3dsr. -DUI3DSR_FETCH_R3DSR=OFF: none.

if(CMAKE_VERSION VERSION_LESS 3.21) # PROJECT_IS_TOP_LEVEL came with 3.21
    string(COMPARE EQUAL "${CMAKE_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}" PROJECT_IS_TOP_LEVEL)
endif()
option(UI3DSR_BUILD_TESTS "Build the test programs and register them with CTest" ${PROJECT_IS_TOP_LEVEL})
option(UI3DSR_BUILD_EXAMPLES "Build ui3dsr_menu, a menu drawn without any renderer" ${PROJECT_IS_TOP_LEVEL})
option(UI3DSR_FETCH_R3DSR "Download R3DSR for the R3DSR backend when no r3dsr::r3dsr target is there"
       ${PROJECT_IS_TOP_LEVEL})
set(UI3DSR_R3DSR_COMMIT fb383421f34276f82047bfb6e944031de4cd2595)
set(UI3DSR_R3DSR_SHA256 cf366954aaa71d718d852d77e52fd202c91d236613c65426529443649a3ee5ab)

function(ui3dsr_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()
endfunction()

# The UI and the framebuffer backend: no allocation, no I/O, only libc.
add_library(ui3dsr STATIC ui3dsr.c ui3dsr.h ui3dsr_font.h ui3dsr_fb.c ui3dsr_fb.h)
add_library(ui3dsr::ui3dsr ALIAS ui3dsr)
target_include_directories(ui3dsr PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(ui3dsr PUBLIC c_std_99)
if(NOT MSVC)
    target_link_libraries(ui3dsr PUBLIC m)
endif()
ui3dsr_warnings(ui3dsr)

# The R3DSR backend.
if(NOT TARGET r3dsr::r3dsr AND UI3DSR_FETCH_R3DSR)
    include(FetchContent)
    if(POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW) # extracted files get the time they were extracted
    endif()
    FetchContent_Declare(r3dsr
        URL https://github.com/Papaiart/r3dsr/archive/${UI3DSR_R3DSR_COMMIT}.zip
        URL_HASH SHA256=${UI3DSR_R3DSR_SHA256}
    )
    FetchContent_MakeAvailable(r3dsr) # as a subproject R3DSR builds only its libraries
endif()
if(TARGET r3dsr::r3dsr)
    add_library(ui3dsr_r3dsr STATIC ui3dsr_r3dsr.c ui3dsr_r3dsr.h)
    add_library(ui3dsr::r3dsr ALIAS ui3dsr_r3dsr)
    target_link_libraries(ui3dsr_r3dsr PUBLIC ui3dsr r3dsr::r3dsr)
    ui3dsr_warnings(ui3dsr_r3dsr)
endif()

if(UI3DSR_BUILD_EXAMPLES)
    add_executable(ui3dsr_menu examples/menu.c)
    target_link_libraries(ui3dsr_menu PRIVATE ui3dsr)
    ui3dsr_warnings(ui3dsr_menu)
endif()

if(UI3DSR_BUILD_TESTS)
    enable_testing()
    set(UI3DSR_TEST_OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/test_output)
    file(MAKE_DIRECTORY ${UI3DSR_TEST_OUTPUT})
    foreach(name ui text layout menus images hud)
        add_executable(ui3dsr_test_${name} tests/test_${name}.c)
        target_link_libraries(ui3dsr_test_${name} PRIVATE ui3dsr)
        add_test(NAME ui3dsr_${name} COMMAND ui3dsr_test_${name} ${UI3DSR_TEST_OUTPUT})
    endforeach()
    if(TARGET ui3dsr_r3dsr)
        add_executable(ui3dsr_test_r3dsr tests/test_r3dsr.c)
        target_link_libraries(ui3dsr_test_r3dsr PRIVATE ui3dsr_r3dsr)
        add_test(NAME ui3dsr_r3dsr COMMAND ui3dsr_test_r3dsr ${UI3DSR_TEST_OUTPUT})
    endif()
endif()

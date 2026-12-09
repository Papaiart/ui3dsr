cmake_minimum_required(VERSION 3.16)

# UI3DSR Windows demo: a separate project that uses the library from the outside, the way an application would.
#
#   cmake -S win32_demo -B win32_demo/build
#   cmake --build win32_demo/build --config Release
#   win32_demo/build/Release/ui3dsr_win32_demo.exe
#
# UI3DSR_ROOT points at the library; by default the folder above this one. The demo draws with the framebuffer
# backend alone, so it needs nothing else and downloads nothing.

project(UI3DSR_Win32Demo LANGUAGES C)

if(NOT WIN32)
    message(FATAL_ERROR "The UI3DSR Windows demo needs Windows (Win32, GDI, PlaySound and XInput).")
endif()

set(UI3DSR_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE PATH "Folder of the UI3DSR library (the one with ui3dsr.h)")
add_subdirectory(${UI3DSR_ROOT} ui3dsr) # as a subproject UI3DSR builds only its library, and fetches nothing

add_executable(ui3dsr_win32_demo WIN32 main.c)
target_link_libraries(ui3dsr_win32_demo PRIVATE ui3dsr::ui3dsr user32 gdi32 winmm dwmapi) # XInput: loaded at run time
target_include_directories(ui3dsr_win32_demo PRIVATE ${UI3DSR_ROOT}/support) # ui3dsr_bmp.h for screenshots
if(MSVC)
    target_compile_options(ui3dsr_win32_demo PRIVATE /W4 /utf-8) # the menus' words are UTF-8
    target_compile_definitions(ui3dsr_win32_demo PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(ui3dsr_win32_demo PRIVATE -Wall -Wextra)
    target_link_libraries(ui3dsr_win32_demo PRIVATE m)
endif()

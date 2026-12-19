cmake_minimum_required(VERSION 3.20)
project(OpenBattery LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(OpenBattery WIN32
    src/main.cpp
    src/ble.cpp
    src/settings.cpp
)

target_include_directories(OpenBattery PRIVATE src)

target_compile_definitions(OpenBattery PRIVATE
    UNICODE _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
)

# /await not needed on C++20; cppwinrt coroutines are standard-conforming here
target_compile_options(OpenBattery PRIVATE /W4 /permissive- /Zi)

target_link_libraries(OpenBattery PRIVATE
    user32 gdi32 shell32 advapi32 ole32 windowsapp dwmapi shcore hid setupapi gdiplus
)

set_target_properties(OpenBattery PROPERTIES
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/bin"
)

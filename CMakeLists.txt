cmake_minimum_required(VERSION 3.16)
project(ProcessMonitor LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (NOT WIN32)
    message(FATAL_ERROR
        "This project targets the Win32 API (Toolhelp32, Psapi, Process "
        "APIs) and must be built on Windows with MSVC or MinGW-w64.")
endif()

add_executable(ProcessMonitor
    src/main.cpp
    src/ProcessMonitor.cpp
    src/SelfHealing.cpp
    src/Logger.cpp
)

target_include_directories(ProcessMonitor PRIVATE include)

target_link_libraries(ProcessMonitor PRIVATE psapi user32)

if (MSVC)
    target_compile_options(ProcessMonitor PRIVATE /W4 /utf-8)
else()
    target_compile_options(ProcessMonitor PRIVATE -Wall -Wextra)
endif()

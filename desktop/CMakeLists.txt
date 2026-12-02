cmake_minimum_required(VERSION 3.21)
set(EBSD_APP_VERSION "" CACHE STRING "Asia/Taipei CalVer: YYYY.MM.DD.BUILD")
if(NOT EBSD_APP_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "Set EBSD_APP_VERSION to YYYY.MM.DD.BUILD; use scripts/build-windows.ps1 or scripts/package-windows.ps1.")
endif()
project(ebsd_desktop VERSION "${EBSD_APP_VERSION}" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Network WebEngineWidgets)

qt_add_executable(ebsd_desktop WIN32
    src/main.cpp
    src/RuntimeSupervisor.cpp src/RuntimeSupervisor.h
    src/MainWindow.cpp src/MainWindow.h
)
target_link_libraries(ebsd_desktop PRIVATE Qt6::Widgets Qt6::Network Qt6::WebEngineWidgets)
target_compile_definitions(ebsd_desktop PRIVATE EBSD_APP_VERSION="${EBSD_APP_VERSION}")
if(MSVC)
    target_compile_options(ebsd_desktop PRIVATE /utf-8 /W4)
    target_compile_definitions(ebsd_desktop PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
install(TARGETS ebsd_desktop RUNTIME DESTINATION .)

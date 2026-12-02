cmake_minimum_required(VERSION 3.21)
project(ebsd_desktop VERSION 0.1.0 LANGUAGES CXX)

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
if(MSVC)
    target_compile_options(ebsd_desktop PRIVATE /utf-8 /W4)
    target_compile_definitions(ebsd_desktop PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()
install(TARGETS ebsd_desktop RUNTIME DESTINATION .)

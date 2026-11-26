cmake_minimum_required(VERSION 3.19)

project(oscillate LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_executable(oscillate
    src/main.cpp
    src/oscilloscopewidget.cpp
    src/pcmsource.cpp
)

target_link_libraries(oscillate PRIVATE Qt6::Widgets)

cmake_minimum_required(VERSION 3.16)

project(projet_clean LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# IMPORTANT POUR Q_OBJECT / SIGNALS / SLOTS
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core SerialPort)

add_executable(projet_clean
    main.cpp
    fpgauart.cpp
    fpgauart.h
)

target_link_libraries(projet_clean PRIVATE
    Qt6::Core
    Qt6::SerialPort
)

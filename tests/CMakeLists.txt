cmake_minimum_required(VERSION 3.16)

project(fpgauart_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# IMPORTANT POUR Q_OBJECT / SIGNALS / SLOTS
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Core SerialPort Test)

enable_testing()

# on recompile la classe de l'API avec le programme de test
add_executable(tst_fpgauart
    tst_fpgauart.cpp
    ../src/fpgauart.cpp
    ../src/fpgauart.h
)

target_include_directories(tst_fpgauart PRIVATE ../src)

target_link_libraries(tst_fpgauart PRIVATE
    Qt6::Core
    Qt6::SerialPort
    Qt6::Test
)

add_test(NAME tst_fpgauart COMMAND tst_fpgauart)

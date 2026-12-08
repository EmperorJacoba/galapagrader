cmake_minimum_required(VERSION 4.3)
project(galapagrader C)

set(CMAKE_C_STANDARD 99)

add_executable(galapagrader
        galapagrader.c)
add_executable(test_creator test_creator.c
        test_creator.c)

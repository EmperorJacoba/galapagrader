cmake_minimum_required(VERSION 4.3)
project(galapagrader C)

set(CMAKE_C_STANDARD 99)

add_executable(galapagrader galapagrader.c
        junction.c
        junction.h)
add_executable(galapagrader_test_creator
        pipe_package.h
        pipe_package.c
        test_creator.c
)

cmake_minimum_required(VERSION 3.16)
project(pinhole LANGUAGES CXX)

add_executable(pinhole src/main.cc src/Pinhole.cc)
target_include_directories(pinhole PRIVATE include)

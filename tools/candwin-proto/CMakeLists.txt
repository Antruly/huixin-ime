cmake_minimum_required(VERSION 3.16)
project(candwin-proto LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 只链 Qt5 Widgets，不依赖 fcitx5，也不进主构建。
find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets)

add_executable(candwin-proto main.cpp)
target_link_libraries(candwin-proto PRIVATE Qt5::Widgets)
target_compile_options(candwin-proto PRIVATE -Wall -Wextra)

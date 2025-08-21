cmake_minimum_required(VERSION 3.16)

project(antomata LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Enable warnings
if (MSVC)
    add_compile_options(/W4 /permissive-)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# Create the executable
add_executable(antomata
    src/refactored_main.cpp
)

target_link_libraries(antomata
    PRIVATE
    stdc++fs
)

install(TARGETS antomata DESTINATION bin)

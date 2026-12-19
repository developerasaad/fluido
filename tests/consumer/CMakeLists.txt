# Copyright (c) 2026 Asaad Khan.
# Licensed under the Fluido Software License 1.0.
# See LICENSE.txt for details.

# Independent consumer of the installed Fluido package. This project is
# configured against a staged install prefix only (never the build tree)
# by scripts/package.sh, exercising find_package, the public headers and
# the real shared library.

cmake_minimum_required(VERSION 3.25)

project(fluido_consumer CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Fluido CONFIG REQUIRED)

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE fluido::fluido)

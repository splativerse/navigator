# The command line, the window and the figures:
#   cmake -B build && cmake --build build && ctest --test-dir build
cmake_minimum_required(VERSION 3.16)
project(navigator CXX)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Test Widgets)
find_package(Python3 COMPONENTS Interpreter)
enable_testing()

# The programs system, looks, regions, plate and neighborhood take part in the tests, and in nothing that is built here.
set(BODIES ${CMAKE_CURRENT_SOURCE_DIR}/../bodies CACHE PATH "The folder of splativerse/bodies, built in its folder build")
get_filename_component(BODIES ${BODIES} ABSOLUTE)
if(NOT EXISTS ${BODIES}/build/bin/looks OR NOT EXISTS ${BODIES}/build/bin/system OR NOT EXISTS ${BODIES}/build/bin/regions OR NOT EXISTS ${BODIES}/build/bin/neighborhood)
    message(WARNING "Most tests are left out, since system, looks, regions and neighborhood are not all in ${BODIES}/build/bin")
    set(BODIES "")
endif()
add_subdirectory(line)
add_subdirectory(figure)

# Define minimum CMake version
cmake_minimum_required(VERSION 3.20)

# Define project and languages
project(VizExamples VERSION 26.12.1 LANGUAGES CXX)

# Define executable sources and headers
file(GLOB_RECURSE EXAMPLE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.c"
)
file(GLOB_RECURSE EXAMPLE_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.hpp"
)

# Create executable
add_executable(VizPlayground ${EXAMPLE_SOURCES} ${EXAMPLE_HEADERS})

# Set output directories
set_target_properties(VizPlayground PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_ARCHIVE_OUTPUT_DIRECTORY}/Examples/
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/Examples/
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/Examples/
)

# Link Viz
target_link_libraries(VizPlayground PRIVATE Viz::Viz)

# Set C++ standard
target_compile_features(VizPlayground PRIVATE cxx_std_17)

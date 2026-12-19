cmake_minimum_required(VERSION 3.20)

project(VizExamples VERSION 1.0.0 LANGUAGES CXX)

file(GLOB_RECURSE EXAMPLE_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.c"
)
file(GLOB_RECURSE EXAMPLE_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.hpp"
)

list(FILTER EXAMPLE_SOURCES EXCLUDE REGEX ".*/gallery\\.cpp$")

add_executable(VizPlayground ${EXAMPLE_SOURCES} ${EXAMPLE_HEADERS})

set_target_properties(VizPlayground PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_ARCHIVE_OUTPUT_DIRECTORY}/Examples/
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/Examples/
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/Examples/
)

target_link_libraries(VizPlayground PRIVATE Viz::Viz)
if(TARGET Viz::Smt)
    target_link_libraries(VizPlayground PRIVATE Viz::Smt)
endif()

target_compile_features(VizPlayground PRIVATE cxx_std_17)

if(VIZ_BUILD_GALLERY)
    add_executable(VizGallery "${CMAKE_CURRENT_SOURCE_DIR}/gallery.cpp")
    set_target_properties(VizGallery PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_ARCHIVE_OUTPUT_DIRECTORY}/Examples/
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/Examples/
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/Examples/
    )
    target_link_libraries(VizGallery PRIVATE Viz::Viz Viz::Smt)
    target_compile_features(VizGallery PRIVATE cxx_std_17)
endif()

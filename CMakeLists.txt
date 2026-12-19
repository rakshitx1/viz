cmake_minimum_required(VERSION 3.20)

find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
    set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    message(STATUS "Using ccache: ${CCACHE_PROGRAM}")
endif()

project(Viz VERSION 1.0.0 LANGUAGES CXX C)

set(OpenGL_GL_PREFERENCE "GLVND" CACHE STRING "" FORCE)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# Use mold or lld if available (much faster than GNU ld)
find_program(MOLD_LINKER mold)
find_program(LLD_LINKER ld.lld)
if(MOLD_LINKER)
    add_link_options(-fuse-ld=mold)
    message(STATUS "Using linker: ${MOLD_LINKER}")
elseif(LLD_LINKER)
    add_link_options(-fuse-ld=lld)
    message(STATUS "Using linker: ${LLD_LINKER}")
endif()

# Set C++ and C Standards
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Check and print clang version
find_program(CLANG_EXECUTABLE clang)
if(CLANG_EXECUTABLE)
    execute_process(
        COMMAND ${CLANG_EXECUTABLE} --version
        OUTPUT_VARIABLE CLANG_VERSION_OUTPUT
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    message(STATUS "Clang version: ${CLANG_VERSION_OUTPUT}")
else()
    message(WARNING "Clang not found. Unable to determine version.")
endif()

message(STATUS "Using C++ standard version ${CMAKE_CXX_STANDARD}")
message(STATUS "Using C standard version ${CMAKE_C_STANDARD}")

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "" FORCE)
endif()

# Required so static dependencies can be linked into shared libViz.so / libVizSmt.so
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(BUILD_SHARED_LIBS)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${CMAKE_BUILD_TYPE}-Shared/)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${CMAKE_BUILD_TYPE}-Shared/)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${CMAKE_BUILD_TYPE}-Shared/)
else()
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${CMAKE_BUILD_TYPE}-Static/)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${CMAKE_BUILD_TYPE}-Static/)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${CMAKE_BUILD_TYPE}-Static/)
endif()

# Component options
option(VIZ_BUILD_RENDERER   "Build Viz 2D/3D visualization library (Viz::Viz)"  ON)
option(VIZ_BUILD_SMT        "Build Viz SMT/SAT solver library (Viz::Smt)"       ON)
option(VIZ_BUILD_EXAMPLES   "Build Viz example/playground app"                  ON)
option(VIZ_BUILD_GALLERY    "Build Gallery example app"                         ON)

if(VIZ_BUILD_GALLERY AND (NOT VIZ_BUILD_RENDERER OR NOT VIZ_BUILD_SMT))
    message(FATAL_ERROR "VIZ_BUILD_GALLERY requires both VIZ_BUILD_SMT and VIZ_BUILD_RENDERER to be enabled.")
endif()

set(BUILD_TESTING OFF CACHE BOOL "" FORCE)

if(VIZ_BUILD_RENDERER)
    set(DILIGENT_NO_DIRECT3D OFF CACHE BOOL "" FORCE)
    set(DILIGENT_BUILD_DXC OFF CACHE BOOL "" FORCE)
    set(DILIGENT_ENABLE_DXC OFF CACHE BOOL "" FORCE)
    set(DILIGENT_BUILD_ARCHIVER OFF CACHE BOOL "" FORCE)
    set(DILIGENT_BUILD_TOOLS ON CACHE BOOL "" FORCE)
    set(DILIGENT_NO_GLTF_LOADER ON CACHE BOOL "" FORCE)
    set(DILIGENT_NO_TEXTURE_LOADER ON CACHE BOOL "" FORCE)
    set(DILIGENT_NO_FORMAT_ATTRIBUTE_INFO ON CACHE BOOL "" FORCE)
    set(DILIGENT_BUILD_FX OFF CACHE BOOL "" FORCE)
    set(DILIGENT_BUILD_SAMPLES OFF CACHE BOOL "" FORCE)
    set(DILIGENT_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(DILIGENT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(DILIGENT_INSTALL_TOOLS OFF CACHE BOOL "" FORCE)
    set(DILIGENT_INSTALL_FX OFF CACHE BOOL "" FORCE)
    set(DILIGENT_INSTALL_CORE OFF CACHE BOOL "" FORCE)
endif()

add_subdirectory(dependencies)
add_subdirectory(viz)

if(VIZ_BUILD_EXAMPLES AND VIZ_BUILD_RENDERER)
    add_subdirectory(examples)
endif()

function(set_common_compile_options target)
    target_compile_options(${target} PRIVATE
        $<$<CONFIG:DEBUG>:
            -O0
            -g
            -Wall
            -Wextra
            -pedantic
            -Wno-gnu-zero-variadic-macro-arguments
            -Wshadow
            -Wconversion
            -Wsign-conversion
            -Wunreachable-code
        >
        $<$<CONFIG:RELEASE>:
            -O3
            -Wall
            -Wextra
            -pedantic
        >
        $<$<CONFIG:RELWITHDEBINFO>:
            -O2
            -g
            -Wall
            -Wextra
            -pedantic
        >
        $<$<CONFIG:MINSIZEREL>:
            -Os
            -Wall
            -Wextra
            -pedantic
        >
    )
endfunction()

if(VIZ_BUILD_RENDERER)
    set_common_compile_options(Viz)
endif()

if(VIZ_BUILD_SMT)
    set_common_compile_options(VizSmt)
endif()

if(VIZ_BUILD_EXAMPLES AND VIZ_BUILD_RENDERER)
    set_common_compile_options(VizPlayground)
    if(VIZ_BUILD_GALLERY)
        set_common_compile_options(VizGallery)
    endif()
endif()

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/VizConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/VizConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Viz
)

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/VizConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/VizConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/VizConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Viz
    COMPONENT Viz
)

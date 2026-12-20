cmake_minimum_required(VERSION 3.20)

find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
    set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
    message(STATUS "Using ccache: ${CCACHE_PROGRAM}")
endif()

project(Viz VERSION 1.0.0 LANGUAGES CXX C)

option(VIZ_BUILD_RENDERER "Build Viz 2D/3D visualization library (Viz::Viz)" ON)
option(VIZ_BUILD_SMT "Build Viz SMT/SAT solver library (Viz::Smt)" ON)
option(VIZ_BUILD_EXAMPLES "Build Viz example/playground app" ON)
option(VIZ_BUILD_GALLERY "Build Viz gallery app" OFF)
option(VIZ_BUILD_TESTS "Build Viz test suite" OFF)
option(BUILD_SHARED_LIBS "Build shared libraries instead of static libraries" OFF)

if(VIZ_BUILD_GALLERY AND (NOT VIZ_BUILD_RENDERER OR NOT VIZ_BUILD_SMT))
    message(
        FATAL_ERROR
            "VIZ_BUILD_GALLERY requires both VIZ_BUILD_SMT and VIZ_BUILD_RENDERER to be enabled.")
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

if(BUILD_SHARED_LIBS)
    set(VIZ_LIB_TYPE SHARED)
    set(VIZ_LIB_SUFFIX "Shared")
else()
    set(VIZ_LIB_TYPE STATIC)
    set(VIZ_LIB_SUFFIX "Static")
endif()

set(VIZ_BUILD_OUTPUT_ROOT "${CMAKE_BINARY_DIR}/$<CONFIG>-${VIZ_LIB_SUFFIX}")

message(STATUS "C++ compiler: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "Viz library type: ${VIZ_LIB_TYPE}")

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU" AND NOT APPLE AND NOT WIN32)
    find_program(MOLD_LINKER mold)
    find_program(LLD_LINKER ld.lld)
    if(MOLD_LINKER)
        add_link_options(-fuse-ld=mold)
        message(STATUS "Using linker: ${MOLD_LINKER}")
    elseif(LLD_LINKER)
        add_link_options(-fuse-ld=lld)
        message(STATUS "Using linker: ${LLD_LINKER}")
    endif()
endif()

function(viz_set_common_compile_options target)
    target_compile_options(
        ${target}
        PRIVATE $<$<CXX_COMPILER_ID:Clang,GNU>:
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
                $<$<CONFIG:RELEASE>:-O3
                -Wall
                -Wextra
                -pedantic>
                $<$<CONFIG:RELWITHDEBINFO>:-O2
                -g
                -Wall
                -Wextra
                -pedantic>
                $<$<CONFIG:MINSIZEREL>:-Os
                -Wall
                -Wextra
                -pedantic>
                >)
endfunction()

find_package(Threads REQUIRED)
if(VIZ_BUILD_RENDERER)
    set(OpenGL_GL_PREFERENCE "GLVND" CACHE STRING "" FORCE)
    find_package(glfw3 3.3 REQUIRED)
    find_package(Vulkan REQUIRED)
endif()

# Suppress tests/extras inside vendored dependencies
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)

if(VIZ_BUILD_RENDERER)
    set(DILIGENT_NO_DIRECT3D ON CACHE BOOL "" FORCE)
    set(DILIGENT_BUILD_DXC OFF CACHE BOOL "" FORCE)
    set(DILIGENT_ENABLE_DXC OFF CACHE BOOL "" FORCE)
    set(DILIGENT_BUILD_ARCHIVER OFF CACHE BOOL "" FORCE)
    set(DILIGENT_NO_GLTF_LOADER ON CACHE BOOL "" FORCE)
    set(DILIGENT_NO_TEXTURE_LOADER ON CACHE BOOL "" FORCE)
    set(DILIGENT_NO_FORMAT_ATTRIBUTE_INFO ON CACHE BOOL "" FORCE)
    set(DILIGENT_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(DILIGENT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(DILIGENT_INSTALL_TOOLS OFF CACHE BOOL "" FORCE)
    set(DILIGENT_INSTALL_CORE OFF CACHE BOOL "" FORCE)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}/dependencies")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}/dependencies")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}/dependencies")
add_subdirectory(dependencies)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}/viz")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}/viz")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}/viz")
add_subdirectory(viz)

if(VIZ_BUILD_EXAMPLES AND VIZ_BUILD_RENDERER)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}")
    add_subdirectory(examples)
endif()

if(VIZ_BUILD_TESTS)
    enable_testing()
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}/tests")
    add_subdirectory(tests)
endif()

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/VizConfig.cmake.in ${CMAKE_CURRENT_BINARY_DIR}/VizConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Viz)

write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/VizConfigVersion.cmake
                                 VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/VizConfig.cmake
              ${CMAKE_CURRENT_BINARY_DIR}/VizConfigVersion.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Viz COMPONENT Viz)

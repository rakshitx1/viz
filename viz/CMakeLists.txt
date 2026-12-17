# Define minimum CMake version
cmake_minimum_required(VERSION 3.20)

# Define project and languages
project(VizLib VERSION 26.12.1 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# Define library sources and headers
file(GLOB_RECURSE VIZ_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
)
file(GLOB_RECURSE VIZ_HEADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/include/*.hpp"
)

# Create shared library (encapsulates Diligent internally)
add_library(Viz SHARED ${VIZ_SOURCES} ${VIZ_HEADERS})
add_library(Viz::Viz ALIAS Viz)

# Set output directories
set_target_properties(Viz PROPERTIES
    VERSION ${PROJECT_VERSION}
    ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_ARCHIVE_OUTPUT_DIRECTORY}/Viz/
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/Viz/
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/Viz/
)

# Include directories
target_include_directories(Viz
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Find packages
find_package(Threads REQUIRED)

# Define preprocessor definitions
if(UNIX AND NOT APPLE)
    target_compile_definitions(Viz PRIVATE VIZ_PLATFORM_LINUX)
elseif(WIN32)
    target_compile_definitions(Viz PRIVATE VIZ_PLATFORM_WINDOWS)
endif()

# Link Diligent Engine and system libraries (kept strictly PRIVATE)
target_link_libraries(Viz
    PRIVATE
        # Diligent Core
        Diligent-BuildSettings
        Diligent-Common
        Diligent-GraphicsTools
        Diligent-ShaderTools
        Diligent-GraphicsEngineVk-static
        Diligent-GraphicsEngineOpenGL-static
        $<$<PLATFORM_ID:Windows>:Diligent-GraphicsEngineD3D12-static>
        $<$<PLATFORM_ID:Windows>:Diligent-GraphicsEngineD3D11-static>

        # Diligent Tools & FX
        Diligent-TextureLoader
        Diligent-AssetLoader
        Diligent-Imgui
        DiligentFX

        # System
        Threads::Threads
        ${CMAKE_DL_LIBS}
)

# Set C++ standard
target_compile_features(Viz PUBLIC cxx_std_17)

# Install rules
install(TARGETS Viz
    EXPORT VizTargets
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(EXPORT VizTargets
    FILE VizTargets.cmake
    NAMESPACE Viz::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Viz
)

configure_package_config_file(
    ${CMAKE_SOURCE_DIR}/cmake/VizConfig.cmake.in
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
)

cmake_minimum_required(VERSION 3.20)

project(VizLib VERSION 26.12.1 LANGUAGES CXX)

include(GNUInstallDirs)

# --- Component 1: Viz::Viz (2D/3D Renderer) ---
if(VIZ_BUILD_RENDERER)
    set(VIZ_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/app.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/camera.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/renderer.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/ui.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/window.cpp"
    )
    set(VIZ_PRIVATE_HEADERS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/window_impl.hpp"
    )
    set(VIZ_PUBLIC_HEADERS
        "${CMAKE_CURRENT_SOURCE_DIR}/include/viz/app.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/viz/camera.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/viz/renderer.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/viz/types.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/viz/ui.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/viz/viz.hpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/viz/window.hpp"
    )

    add_library(Viz SHARED ${VIZ_SOURCES} ${VIZ_PRIVATE_HEADERS} ${VIZ_PUBLIC_HEADERS})
    add_library(Viz::Viz ALIAS Viz)

    set_target_properties(Viz PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_ARCHIVE_OUTPUT_DIRECTORY}/Viz/
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/Viz/
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/Viz/
    )

    target_include_directories(Viz
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src
    )

    find_package(Threads REQUIRED)
    find_package(glfw3 REQUIRED)

    target_compile_definitions(Viz PRIVATE VIZ_PLATFORM_LINUX GLFW_INCLUDE_NONE)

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
            glfw
            Threads::Threads
            ${CMAKE_DL_LIBS}
    )

    target_compile_features(Viz PUBLIC cxx_std_17)

    install(TARGETS Viz
        EXPORT VizRendererTargets
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Viz
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Viz
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Viz
    )

    install(FILES ${VIZ_PUBLIC_HEADERS}
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/viz
        COMPONENT Viz
    )

    install(EXPORT VizRendererTargets
        FILE VizRendererTargets.cmake
        NAMESPACE Viz::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Viz
        COMPONENT Viz
    )
endif()

# --- Component 2: Viz::Smt (Z3 SMT/SAT Solver, zero graphics deps) ---
if(VIZ_BUILD_SMT)
    set(SMT_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/src/smt.cpp"
    )
    set(SMT_PUBLIC_HEADERS
        "${CMAKE_CURRENT_SOURCE_DIR}/include/viz/smt.hpp"
    )

    add_library(VizSmt SHARED ${SMT_SOURCES} ${SMT_PUBLIC_HEADERS})
    add_library(Viz::Smt ALIAS VizSmt)

    set_target_properties(VizSmt PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_ARCHIVE_OUTPUT_DIRECTORY}/Smt/
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/Smt/
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/Smt/
    )

    target_include_directories(VizSmt
        PUBLIC
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src
    )

    target_link_libraries(VizSmt PRIVATE libz3)
    target_compile_features(VizSmt PUBLIC cxx_std_17)

    install(TARGETS VizSmt
        EXPORT VizSmtTargets
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Viz
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Viz
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Viz
    )

    install(FILES ${SMT_PUBLIC_HEADERS}
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/viz
        COMPONENT Viz
    )

    install(EXPORT VizSmtTargets
        FILE VizSmtTargets.cmake
        NAMESPACE Viz::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Viz
        COMPONENT Viz
    )
endif()

if(VIZ_BUILD_RENDERER AND VIZ_BUILD_SMT)
    add_library(VizAll INTERFACE)
    add_library(Viz::All ALIAS VizAll)
    target_link_libraries(VizAll INTERFACE Viz::Viz Viz::Smt)
endif()

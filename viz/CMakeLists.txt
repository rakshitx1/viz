# ===========================================================================
# Viz — renderer component
# ===========================================================================
if(VIZ_BUILD_RENDERER)
    add_library(Viz ${VIZ_LIB_TYPE} src/app.cpp src/camera.cpp src/renderer.cpp src/ui.cpp
                    src/window.cpp)
    add_library(Viz::Viz ALIAS Viz)

    target_include_directories(Viz PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
                                          $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

    target_compile_definitions(Viz PRIVATE VIZ_PLATFORM_LINUX PLATFORM_LINUX VULKAN_SUPPORTED
                                           GL_SUPPORTED)

    target_link_libraries(
        Viz
        PRIVATE $<BUILD_INTERFACE:Diligent-GraphicsEngineVk-static>
                $<BUILD_INTERFACE:Diligent-GraphicsEngineOpenGL-static>
                $<BUILD_INTERFACE:Diligent-Imgui>
                $<BUILD_INTERFACE:Diligent-BuildSettings>
                $<BUILD_INTERFACE:Diligent-Common>
                $<BUILD_INTERFACE:Diligent-GraphicsTools>
                $<BUILD_INTERFACE:Diligent-ShaderTools>
        PUBLIC glfw Threads::Threads)

    if(NOT BUILD_SHARED_LIBS)
        target_link_libraries(Viz PRIVATE $<INSTALL_INTERFACE:Viz::DiligentArchives>)
    endif()

    set_target_properties(
        Viz PROPERTIES EXPORT_NAME Viz VERSION ${PROJECT_VERSION} SOVERSION ${PROJECT_VERSION_MAJOR}
                       POSITION_INDEPENDENT_CODE ON)

    viz_set_common_compile_options(Viz)

    install(DIRECTORY include/viz DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} COMPONENT Viz)

    install(
        TARGETS Viz
        EXPORT VizRendererTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Viz
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Viz
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Viz)

    install(
        EXPORT VizRendererTargets
        FILE VizRendererTargets.cmake
        NAMESPACE Viz::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Viz
        COMPONENT Viz)
endif()

# ===========================================================================
# VizSmt — Z3-backed SMT component
# ===========================================================================
if(VIZ_BUILD_SMT)
    if(TARGET libz3)
        set(_viz_z3_target libz3)
    elseif(TARGET z3)
        set(_viz_z3_target z3)
    else()
        message(FATAL_ERROR "Viz: Z3 target (libz3 or z3) not found.")
    endif()

    add_library(VizSmt ${VIZ_LIB_TYPE} src/smt.cpp)
    add_library(Viz::Smt ALIAS VizSmt)

    target_include_directories(VizSmt PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
                                             $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

    target_link_libraries(VizSmt PRIVATE $<BUILD_INTERFACE:${_viz_z3_target}>
                          PUBLIC Threads::Threads)

    if(NOT BUILD_SHARED_LIBS)
        target_link_libraries(VizSmt PRIVATE $<INSTALL_INTERFACE:Viz::Z3Archive>)
    endif()

    set_target_properties(
        VizSmt
        PROPERTIES EXPORT_NAME Smt
                   OUTPUT_NAME VizSmt
                   VERSION ${PROJECT_VERSION}
                   SOVERSION ${PROJECT_VERSION_MAJOR}
                   POSITION_INDEPENDENT_CODE ON)

    viz_set_common_compile_options(VizSmt)

    if(NOT VIZ_BUILD_RENDERER)
        install(FILES include/viz/smt.hpp DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/viz COMPONENT Viz)
    endif()

    install(
        TARGETS VizSmt
        EXPORT VizSmtTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Viz
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Viz
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Viz)

    install(
        EXPORT VizSmtTargets
        FILE VizSmtTargets.cmake
        NAMESPACE Viz::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Viz
        COMPONENT Viz)
endif()

# ===========================================================================
# Viz::All — in-tree convenience interface (installed target synthesized in
# VizConfig.cmake.in so VizRendererTargets and VizSmtTargets stay decoupled)
# ===========================================================================
if(VIZ_BUILD_RENDERER AND VIZ_BUILD_SMT)
    add_library(VizAll INTERFACE)
    add_library(Viz::All ALIAS VizAll)
    target_link_libraries(VizAll INTERFACE Viz::Viz Viz::Smt)
endif()

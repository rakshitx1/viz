set(VIZ_PLAYGROUND_SOURCES curves.cpp gradient.cpp main.cpp plotting.cpp wave.cpp)

if(VIZ_BUILD_SMT)
    list(APPEND VIZ_PLAYGROUND_SOURCES smt_nqueens.cpp smt_packer.cpp)
endif()

add_executable(VizPlayground ${VIZ_PLAYGROUND_SOURCES} demo.hpp)

set_target_properties(
    VizPlayground
    PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}/Examples"
               LIBRARY_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}/Examples"
               RUNTIME_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}/Examples")

target_link_libraries(VizPlayground PRIVATE Viz::Viz)
if(TARGET Viz::Smt)
    target_link_libraries(VizPlayground PRIVATE Viz::Smt)
endif()

target_compile_features(VizPlayground PRIVATE cxx_std_17)
viz_set_common_compile_options(VizPlayground)

if(VIZ_BUILD_GALLERY)
    add_executable(VizGallery gallery.cpp)
    set_target_properties(
        VizGallery
        PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}/Examples"
                   LIBRARY_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}/Examples"
                   RUNTIME_OUTPUT_DIRECTORY "${VIZ_BUILD_OUTPUT_ROOT}/Examples")
    target_link_libraries(VizGallery PRIVATE Viz::All)
    target_compile_features(VizGallery PRIVATE cxx_std_17)
    viz_set_common_compile_options(VizGallery)
endif()

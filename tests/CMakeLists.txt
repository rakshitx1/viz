set(VIZ_TEST_SOURCES test_main.cpp)

if(VIZ_BUILD_SMT)
    list(APPEND VIZ_TEST_SOURCES test_smt.cpp)
endif()

if(VIZ_BUILD_RENDERER)
    list(APPEND VIZ_TEST_SOURCES test_golden.cpp)
endif()

add_executable(VizTests ${VIZ_TEST_SOURCES} test_harness.hpp)

if(VIZ_BUILD_SMT)
    target_link_libraries(VizTests PRIVATE Viz::Smt)
endif()
if(VIZ_BUILD_RENDERER)
    target_link_libraries(VizTests PRIVATE Viz::Viz)
endif()
target_link_libraries(VizTests PRIVATE Threads::Threads)
target_compile_features(VizTests PRIVATE cxx_std_17)
viz_set_common_compile_options(VizTests)

if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/golden")
    add_custom_command(
        TARGET VizTests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/golden"
                "$<TARGET_FILE_DIR:VizTests>/golden")
endif()

add_test(NAME VizTests COMMAND VizTests)
set_tests_properties(VizTests PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")

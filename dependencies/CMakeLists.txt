if(VIZ_BUILD_RENDERER)
    set(_viz_shared_libs "${BUILD_SHARED_LIBS}")
    set(BUILD_SHARED_LIBS OFF)
    add_subdirectory(DiligentCore EXCLUDE_FROM_ALL)
    add_subdirectory(DiligentTools EXCLUDE_FROM_ALL)
    set(BUILD_SHARED_LIBS "${_viz_shared_libs}")
    unset(_viz_shared_libs)
endif()

if(VIZ_BUILD_SMT)
    set(Z3_BUILD_LIBZ3_SHARED OFF CACHE BOOL "" FORCE)
    set(Z3_BUILD_EXECUTABLE OFF CACHE BOOL "" FORCE)
    set(Z3_BUILD_TEST_EXECUTABLES OFF CACHE BOOL "" FORCE)
    set(Z3_BUILD_PYTHON_BINDINGS OFF CACHE BOOL "" FORCE)
    set(Z3_BUILD_JAVA_BINDINGS OFF CACHE BOOL "" FORCE)
    set(Z3_BUILD_DOTNET_BINDINGS OFF CACHE BOOL "" FORCE)
    set(Z3_BUILD_DOCUMENTATION OFF CACHE BOOL "" FORCE)
    set(Z3_ENABLE_EXAMPLE_TARGETS OFF CACHE BOOL "" FORCE)
    set(Z3_INSTALL_API_BINDINGS OFF CACHE BOOL "" FORCE)
    set(Z3_INCLUDE_GIT_HASH OFF CACHE BOOL "" FORCE)
    set(Z3_INCLUDE_GIT_DESCRIBE OFF CACHE BOOL "" FORCE)
    set(Z3_CLANG_UPDATE_API OFF CACHE BOOL "" FORCE)
    set(Z3_SINGLE_THREADED OFF CACHE BOOL "" FORCE)

    add_subdirectory(z3 EXCLUDE_FROM_ALL)

    if(TARGET libz3)
        set(_viz_z3_target libz3)
    elseif(TARGET z3)
        set(_viz_z3_target z3)
    else()
        message(FATAL_ERROR "Viz: Z3 target (libz3 or z3) was not created.")
    endif()

    set_target_properties(
        ${_viz_z3_target}
        PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_ARCHIVE_OUTPUT_DIRECTORY}"
                   LIBRARY_OUTPUT_DIRECTORY "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}"
                   RUNTIME_OUTPUT_DIRECTORY "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
endif()

if(NOT BUILD_SHARED_LIBS)
    set(_viz_diligent_archives
        Diligent-GraphicsEngineVk-static Diligent-GraphicsEngineOpenGL-static Diligent-Imgui
        Diligent-GraphicsTools Diligent-ShaderTools Diligent-Common Diligent-Primitives)

    function(_viz_archive_relpath target out_var)
        get_target_property(_out_name ${target} OUTPUT_NAME)
        if(NOT _out_name)
            set(_out_name ${target})
        endif()
        if(WIN32)
            set(${out_var} "${CMAKE_INSTALL_LIBDIR}/${_out_name}.lib" PARENT_SCOPE)
        else()
            set(${out_var} "${CMAKE_INSTALL_LIBDIR}/lib${_out_name}.a" PARENT_SCOPE)
        endif()
    endfunction()

    function(_viz_collect_link_dependencies target visited_var targets_var links_var)
        set(_visited "${${visited_var}}")
        set(_targets "${${targets_var}}")
        set(_links "${${links_var}}")

        if(NOT TARGET "${target}")
            list(APPEND _links "${target}")
            set(${visited_var} "${_visited}" PARENT_SCOPE)
            set(${targets_var} "${_targets}" PARENT_SCOPE)
            set(${links_var} "${_links}" PARENT_SCOPE)
            return()
        endif()

        get_target_property(_aliased_target "${target}" ALIASED_TARGET)
        if(_aliased_target)
            set(target "${_aliased_target}")
        endif()

        if(target IN_LIST _visited)
            set(${visited_var} "${_visited}" PARENT_SCOPE)
            set(${targets_var} "${_targets}" PARENT_SCOPE)
            set(${links_var} "${_links}" PARENT_SCOPE)
            return()
        endif()
        list(APPEND _visited "${target}")

        get_target_property(_imported "${target}" IMPORTED)
        if(_imported)
            list(APPEND _links "${target}")
        else()
            get_target_property(_type "${target}" TYPE)
            if(_type STREQUAL "STATIC_LIBRARY")
                list(APPEND _targets "${target}")
                _viz_archive_relpath("${target}" _rel)
                list(APPEND _links "\${PACKAGE_PREFIX_DIR}/${_rel}")
            endif()

            get_target_property(_target_links "${target}" LINK_LIBRARIES)
            get_target_property(_interface_links "${target}" INTERFACE_LINK_LIBRARIES)
            if(_target_links MATCHES "-NOTFOUND$")
                set(_target_links "")
            endif()
            if(_interface_links MATCHES "-NOTFOUND$")
                set(_interface_links "")
            endif()
            foreach(_dependency IN LISTS _target_links _interface_links)
                if(_dependency MATCHES "^::@")
                    continue()
                endif()
                if(_dependency MATCHES "^\\$<LINK_ONLY:(.*)>$")
                    set(_dependency "${CMAKE_MATCH_1}")
                endif()
                if(_dependency MATCHES "^\\$<BUILD_INTERFACE:(.*)>$")
                    set(_dependency "${CMAKE_MATCH_1}")
                endif()
                if(_dependency MATCHES "^\\$<INSTALL_INTERFACE:(.*)>$")
                    set(_dependency "${CMAKE_MATCH_1}")
                endif()
                if(NOT TARGET "${_dependency}"
                   AND _dependency MATCHES "^.*/lib([^/]+)\\.(so|a)(\\.[0-9.]+)?$")
                    set(_dependency "${CMAKE_MATCH_1}")
                endif()
                if(_dependency)
                    _viz_collect_link_dependencies(
                        "${_dependency}" _visited _targets _links)
                endif()
            endforeach()
        endif()

        set(${visited_var} "${_visited}" PARENT_SCOPE)
        set(${targets_var} "${_targets}" PARENT_SCOPE)
        set(${links_var} "${_links}" PARENT_SCOPE)
    endfunction()

    set(_viz_diligent_install_targets)
    set(_viz_diligent_archive_paths)
    if(VIZ_BUILD_RENDERER)
        foreach(_t IN LISTS _viz_diligent_archives)
            if(TARGET ${_t})
                _viz_collect_link_dependencies(
                    "${_t}" _viz_diligent_visited _viz_diligent_install_targets
                    _viz_diligent_archive_paths)
            else()
                message(
                    WARNING "Viz: Diligent target '${_t}' not found; archive will not be installed."
                )
            endif()
        endforeach()

        set(_viz_primary_archive_paths)
        foreach(_t IN LISTS _viz_diligent_archives)
            if(TARGET ${_t})
                _viz_archive_relpath("${_t}" _rel)
                list(APPEND _viz_primary_archive_paths "\${PACKAGE_PREFIX_DIR}/${_rel}")
            endif()
        endforeach()

        set(_viz_ordered_link_dependencies ${_viz_primary_archive_paths})
        foreach(_dependency IN LISTS _viz_diligent_archive_paths)
            if(_dependency IN_LIST _viz_primary_archive_paths)
                continue()
            endif()
            list(APPEND _viz_ordered_link_dependencies "${_dependency}")
        endforeach()
        set(_viz_diligent_archive_paths "${_viz_ordered_link_dependencies}")

        if(_viz_diligent_install_targets)
            install(
                TARGETS ${_viz_diligent_install_targets}
                ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Viz
                LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Viz
                RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Viz)
        endif()

        set(_viz_diligent_archive_links)
        set(_viz_diligent_system_links)
        foreach(_dependency IN LISTS _viz_diligent_archive_paths)
            if(_dependency MATCHES "^\\$\\{PACKAGE_PREFIX_DIR\\}/")
                list(APPEND _viz_diligent_archive_links "${_dependency}")
            else()
                list(APPEND _viz_diligent_system_links "${_dependency}")
            endif()
        endforeach()
        if(UNIX AND NOT APPLE)
            set(_viz_diligent_archive_paths
                -Wl,--start-group ${_viz_diligent_archive_links} -Wl,--end-group
                ${_viz_diligent_system_links})
        else()
            set(_viz_diligent_archive_paths
                ${_viz_diligent_archive_links} ${_viz_diligent_system_links})
        endif()
    endif()

    set(_viz_z3_archive_path "")
    if(VIZ_BUILD_SMT AND DEFINED _viz_z3_target)
        install(
            TARGETS ${_viz_z3_target}
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Viz
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Viz
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Viz)
        _viz_archive_relpath(${_viz_z3_target} _z3_rel)
        set(_viz_z3_archive_path "\${PACKAGE_PREFIX_DIR}/${_z3_rel}")
    endif()

    set(_viz_vendored_file "${CMAKE_BINARY_DIR}/VizVendoredArchives.cmake")
    file(
        WRITE "${_viz_vendored_file}"
        "# Auto-generated by Viz's CMake build. Do not edit.\n"
        "if(NOT DEFINED PACKAGE_PREFIX_DIR)\n"
        "    message(FATAL_ERROR \"VizVendoredArchives.cmake must be included from VizConfig.cmake\")\n"
        "endif()\n\n")

    if(_viz_diligent_archive_paths)
        file(
            APPEND "${_viz_vendored_file}"
            "if(NOT TARGET Viz::DiligentArchives)\n"
            "    add_library(Viz::DiligentArchives INTERFACE IMPORTED)\n"
            "    set_target_properties(Viz::DiligentArchives PROPERTIES\n"
            "        INTERFACE_LINK_LIBRARIES \"")
        file(APPEND "${_viz_vendored_file}" "${_viz_diligent_archive_paths}\"\n" "    )\n" "endif()\n\n")
    endif()

    if(_viz_z3_archive_path)
        file(
            APPEND "${_viz_vendored_file}"
            "if(NOT TARGET Viz::Z3Archive)\n"
            "    add_library(Viz::Z3Archive INTERFACE IMPORTED)\n"
            "    set_target_properties(Viz::Z3Archive PROPERTIES\n"
            "        INTERFACE_LINK_LIBRARIES \"${_viz_z3_archive_path}\"\n"
            "    )\n"
            "endif()\n")
    endif()

    install(FILES "${_viz_vendored_file}" DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Viz
            COMPONENT Viz)
endif()

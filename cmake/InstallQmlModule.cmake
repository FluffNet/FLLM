# SPDX-FileCopyrightText: 2027 FluffNet LLC
# SPDX-License-Identifier: BSD-3-Clause

# Qt's registrar produces both C++ and typeinfo for the module and its
# registration target. Makefile install_prep targets need an explicit owner.
# ECM's plugin installer does not forward BUILD_DEPENDS to install(FILES).
function(fllm_install_qml_module target)
    qt6_query_qml_module(${target} TARGET_PATH path PLUGIN_TARGET plugin
        QMLDIR qmldir TYPEINFO typeinfo)
    set(destination "${KDE_INSTALL_QMLDIR}/${path}")

    if(CMAKE_VERSION VERSION_GREATER_EQUAL 4.5)
        set(dependencies BUILD_DEPENDS ${target})
    elseif(TARGET "${plugin}")
        ecm_finalize_qml_module(${target})
        return()
    endif()
    install(FILES "${qmldir}" "${typeinfo}" DESTINATION "${destination}" ${dependencies})

    # Executables only export their QML metadata here.
    if(NOT TARGET "${plugin}")
        return()
    endif()
    install(TARGETS ${plugin} LIBRARY DESTINATION "${destination}" RUNTIME DESTINATION "${destination}")
    foreach(kind IN ITEMS QML_FILES RESOURCES)
        qt6_query_qml_module(${target} ${kind} sources)
        if(sources)
            qt6_query_qml_module(${target} ${kind}_DEPLOY_PATHS paths)
            foreach(source relative IN ZIP_LISTS sources paths)
                get_filename_component(directory "${relative}" DIRECTORY)
                get_filename_component(name "${relative}" NAME)
                install(FILES "${source}" DESTINATION "${destination}/${directory}" RENAME "${name}")
            endforeach()
        endif()
    endforeach()
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${target}-kde-qmlmodule.version" CONTENT "${PROJECT_VERSION}\n")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${target}-kde-qmlmodule.version"
        DESTINATION "${destination}" RENAME kde-qmlmodule.version)
endfunction()

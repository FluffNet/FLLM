# Modified by FluffNet LLC, 2026-10-29.
cmake_minimum_required(VERSION 3.24)

if(NOT DEFINED FLLM_SOURCE_DIR OR NOT DEFINED FLLM_BUILD_DIR)
    message(FATAL_ERROR "Use make fakeroot from the project directory.")
endif()
file(REAL_PATH "${FLLM_SOURCE_DIR}" source)
# A first build has no directory yet. Resolve only its existing ancestor, then
# append the missing components without creating anything during validation.
# Resolving that ancestor still catches symlinks into the packaging tree.
cmake_path(ABSOLUTE_PATH FLLM_BUILD_DIR BASE_DIRECTORY "${source}" NORMALIZE OUTPUT_VARIABLE build)
set(build_parent "${build}")
set(build_suffix "")
while(NOT EXISTS "${build_parent}")
    if(IS_SYMLINK "${build_parent}")
        message(FATAL_ERROR "BUILD_DIR must not traverse a dangling symlink.")
    endif()
    cmake_path(GET build_parent FILENAME component)
    list(PREPEND build_suffix "${component}")
    cmake_path(GET build_parent PARENT_PATH build_parent)
endwhile()
if(NOT IS_DIRECTORY "${build_parent}")
    message(FATAL_ERROR "BUILD_DIR must refer to a directory, not a file.")
endif()
file(REAL_PATH "${build_parent}" build)
foreach(component IN LISTS build_suffix)
    cmake_path(APPEND build "${component}")
endforeach()
set(destination "${source}/fakeroot")
if(NOT EXISTS "${source}/.PKGINFO")
    message(FATAL_ERROR "Missing package metadata: ${source}/.PKGINFO")
endif()
if(IS_SYMLINK "${destination}" OR
   (EXISTS "${destination}" AND NOT IS_DIRECTORY "${destination}"))
    message(FATAL_ERROR "Refusing to replace fakeroot: it must be a real directory, not a symlink or file.")
endif()
# Never move/remove the active build tree while replacing a packaging tree.
cmake_path(IS_PREFIX destination "${build}" NORMALIZE build_in_destination)
if(build_in_destination OR build STREQUAL source)
    message(FATAL_ERROR "BUILD_DIR must be separate from the source directory and outside fakeroot/.")
endif()

file(READ "${source}/.PKGINFO" metadata)
include("${source}/cmake/FLLMVersion.cmake")
# The FLLM release does not describe the upstream kscreenlocker version.
foreach(name plasma-keyboard flufflinux-plasma-keyboard kscreenlocker flufflinux-kscreenlocker)
    file(STRINGS "${source}/.PKGINFO" entries REGEX "^provides = ${name}(=|$)")
    if(NOT entries STREQUAL "provides = ${name}")
        message(FATAL_ERROR "Expected one unversioned provides entry for ${name} in .PKGINFO.")
    endif()
    if(NOT name STREQUAL "kscreenlocker")
        string(REPLACE "\nprovides = ${name}\n" "\nprovides = ${name}=${FLLM_VERSION}\n" metadata "${metadata}")
    endif()
endforeach()
foreach(field builddate size)
    string(REGEX MATCHALL "(^|\n)${field} = [^\n]*" fields "${metadata}")
    list(LENGTH fields count)
    if(NOT count EQUAL 1 OR NOT fields MATCHES " = [0-9]+$")
        message(FATAL_ERROR ".PKGINFO must contain exactly one numeric ${field} field.")
    endif()
endforeach()
if(NOT EXISTS "${source}/.INSTALL")
    message(FATAL_ERROR "Missing package install script: ${source}/.INSTALL")
endif()
if(FLLM_VALIDATE_ONLY)
    return()
endif()

# Build a fresh tree first. A failed install never destroys the previous one.
string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef suffix)
set(staging "${source}/.fakeroot-stage-${suffix}")
set(previous "${source}/.fakeroot-previous-${suffix}")
file(MAKE_DIRECTORY "${staging}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "DESTDIR=${staging}"
        "${CMAKE_COMMAND}" --install "${build}" --prefix /usr --config Release
    RESULT_VARIABLE installed)
if(NOT installed STREQUAL "0")
    file(REMOVE_RECURSE "${staging}")
    message(FATAL_ERROR "Staging failed; the previous fakeroot was left unchanged.")
endif()

# A provider without the locker runtime would leave KWin unable to lock.
# Check these before replacing the last successful packaging tree.
foreach(path lib/libKScreenLocker.so.6 lib/kscreenlocker_greet lib/kscreenlocker_worker
        lib/qt6/plugins/plasma/kcms/systemsettings/kcm_screenlocker.so
        lib/qt6/qml/org/kde/kscreenlocker/qmldir
        lib/pam.d/kde lib/pam.d/kde-fingerprint lib/pam.d/kde-smartcard
        share/plasma/shells/org.flufflinux.fllm/contents/lockscreen/LockScreen.qml)
    if(NOT EXISTS "${staging}/usr/${path}")
        file(REMOVE_RECURSE "${staging}")
        message(FATAL_ERROR "Incomplete bundled screen locker. Missing usr/${path}")
    endif()
endforeach()

# Verify the compiled inputs and include their complete corresponding source.
execute_process(COMMAND "${CMAKE_COMMAND}"
    "-DFLLM_SOURCE_DIR=${source}" "-DFLLM_BUILD_DIR=${build}"
    "-DFLLM_STAGING_DIR=${staging}" -P "${source}/cmake/SourcePackage.cmake"
    RESULT_VARIABLE source_result)
if(NOT source_result STREQUAL "0")
    file(REMOVE_RECURSE "${staging}")
    message(FATAL_ERROR "Could not package corresponding source; previous fakeroot preserved.")
endif()

# Metadata is not counted as installed payload. Do not follow
# symlinks out of the package tree when measuring its regular files.
set(size 0)
file(GLOB_RECURSE payload LIST_DIRECTORIES FALSE "${staging}/*")
foreach(path IN LISTS payload)
    if(NOT IS_SYMLINK "${path}")
        file(SIZE "${path}" bytes)
        math(EXPR size "${size} + ${bytes}")
    endif()
endforeach()
string(TIMESTAMP builddate "%s" UTC)
string(REGEX REPLACE "(^|\n)builddate = [0-9]+" "\\1builddate = ${builddate}" metadata "${metadata}")
string(REGEX REPLACE "(^|\n)size = [0-9]+" "\\1size = ${size}" metadata "${metadata}")
file(WRITE "${staging}/.PKGINFO" "${metadata}")
configure_file("${source}/.INSTALL" "${staging}/.INSTALL" COPYONLY)

if(EXISTS "${destination}")
    file(RENAME "${destination}" "${previous}" RESULT moved)
    if(NOT moved STREQUAL "0")
        file(REMOVE_RECURSE "${staging}")
        message(FATAL_ERROR "Could not preserve the previous fakeroot: ${moved}")
    endif()
endif()
file(RENAME "${staging}" "${destination}" RESULT published)
if(NOT published STREQUAL "0")
    if(EXISTS "${previous}")
        file(RENAME "${previous}" "${destination}" RESULT restored)
        if(NOT restored STREQUAL "0")
            message(FATAL_ERROR "Staging failed. Previous output is preserved at ${previous}")
        endif()
    endif()
    file(REMOVE_RECURSE "${staging}")
    message(FATAL_ERROR "Could not publish fakeroot: ${published}")
endif()
if(EXISTS "${previous}")
    file(REMOVE_RECURSE "${previous}")
endif()
message(STATUS "Package files ready in ${destination}, including .PKGINFO (${size} bytes of payload).")

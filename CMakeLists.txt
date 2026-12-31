cmake_minimum_required(VERSION 3.20)
project(FeatherSFTPd VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(FS_UCRT_ROOT "C:/msys2/ucrt64" CACHE PATH "MSYS2 UCRT64 root containing FLTK and libssh")

set(FS_CORE_SOURCES
    src/util.cpp
    src/platform.cpp
    src/fileio.cpp
    src/config.cpp
    src/i18n.cpp
    src/sftp_path.cpp
    src/sftp_filesystem.cpp
    src/hostkey.cpp
    src/sftp_protocol.cpp
    src/server.cpp
)

add_library(feathersftp_core STATIC ${FS_CORE_SOURCES})
target_include_directories(feathersftp_core PUBLIC src "${FS_UCRT_ROOT}/include")
target_compile_definitions(feathersftp_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN WITH_SERVER _CRT_SECURE_NO_WARNINGS _WIN32_WINNT=0x0A00)
target_compile_options(feathersftp_core PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(feathersftp_core PUBLIC
    "${FS_UCRT_ROOT}/lib/libssh.dll.a"
    bcrypt
    ws2_32
    iphlpapi
)

if(WIN32)
    target_compile_definitions(feathersftp_core PUBLIC UNICODE _UNICODE)
endif()

add_executable(FeatherSFTPd WIN32
    src/main.cpp
    src/app_window.cpp
    src/ui_fonts.cpp
)
target_link_libraries(FeatherSFTPd PRIVATE
    feathersftp_core
    "${FS_UCRT_ROOT}/lib/libfltk.dll.a"
    comctl32
    comdlg32
    gdi32
    ole32
    uuid
    imm32
    shell32
    shlwapi
    advapi32
)
target_link_options(FeatherSFTPd PRIVATE -mwindows)
if(EXISTS "${CMAKE_SOURCE_DIR}/resources/feathersftpd.rc.in")
    # windres cannot open files below non-ASCII paths (e.g. a workspace under a Chinese user folder),
    # so stage the icon and resource script in an ASCII temporary directory before compiling them.
    if(DEFINED ENV{TEMP} AND NOT "$ENV{TEMP}" STREQUAL "")
        file(TO_CMAKE_PATH "$ENV{TEMP}" FS_RC_TMP_ROOT)
    else()
        set(FS_RC_TMP_ROOT "${CMAKE_BINARY_DIR}")
    endif()
    set(FS_RC_DIR "${FS_RC_TMP_ROOT}/feathersftpd_build")
    file(MAKE_DIRECTORY "${FS_RC_DIR}")
    file(COPY "${CMAKE_SOURCE_DIR}/resources/feathersftpd.ico" DESTINATION "${FS_RC_DIR}")
    set(FS_RC_ICON "${FS_RC_DIR}/feathersftpd.ico")
    set(FS_RC_SCRIPT "${FS_RC_DIR}/feathersftpd.rc")
    set(FS_RC_OBJ "${FS_RC_DIR}/feathersftpd.rc.obj")
    configure_file("${CMAKE_SOURCE_DIR}/resources/feathersftpd.rc.in" "${FS_RC_SCRIPT}" @ONLY)
    # Compile the resource object separately: CMake would otherwise pass the target's non-ASCII
    # include directory (the workspace path) to windres, whose preprocessor invocation fails on it.
    add_custom_command(
        OUTPUT "${FS_RC_OBJ}"
        COMMAND "${CMAKE_RC_COMPILER}" -O coff -i "${FS_RC_SCRIPT}" -o "${FS_RC_OBJ}"
        DEPENDS "${FS_RC_SCRIPT}" "${FS_RC_ICON}"
        VERBATIM
    )
    add_custom_target(feathersftpd_resource DEPENDS "${FS_RC_OBJ}")
    add_dependencies(FeatherSFTPd feathersftpd_resource)
    target_link_options(FeatherSFTPd PRIVATE "${FS_RC_OBJ}")
endif()
add_custom_command(TARGET FeatherSFTPd POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/data" "$<TARGET_FILE_DIR:FeatherSFTPd>/data"
    COMMENT "Copying FeatherSFTPd data resources"
)

option(FS_BUILD_TESTS "Build FeatherSFTPd tests" ON)
if(FS_BUILD_TESTS)
    enable_testing()
    add_executable(test_core tests/test_core.cpp)
    target_link_libraries(test_core PRIVATE feathersftp_core)
    add_test(NAME core COMMAND test_core "${CMAKE_SOURCE_DIR}/data/lang")

    add_executable(test_sftp_integration tests/test_sftp_integration.cpp)
    target_link_libraries(test_sftp_integration PRIVATE feathersftp_core)
    add_test(NAME sftp_integration COMMAND test_sftp_integration)
endif()

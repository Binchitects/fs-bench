cmake_minimum_required(VERSION 3.16)

# The version lives in src/version.hpp only.
file(STRINGS ${CMAKE_CURRENT_LIST_DIR}/src/version.hpp FSBENCH_VERSION_LINE REGEX "define FSBENCH_VERSION")
string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" FSBENCH_VERSION "${FSBENCH_VERSION_LINE}")

option(FSBENCH_STATIC "Link the C and C++ runtimes statically, so that the binary runs on any machine" OFF)
cmake_policy(SET CMP0091 NEW)  # CMAKE_MSVC_RUNTIME_LIBRARY selects the C runtime
if(FSBENCH_STATIC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# macOS: the oldest version with the C++20 library features used here.
set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "Oldest macOS version the program runs on")

project(fsbench VERSION ${FSBENCH_VERSION} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

file(GLOB FSBENCH_SOURCES CONFIGURE_DEPENDS
  ${CMAKE_SOURCE_DIR}/src/*.cpp
  ${CMAKE_SOURCE_DIR}/src/tests/*.cpp
  ${CMAKE_SOURCE_DIR}/src/bench/*.cpp)

add_executable(fsbench ${FSBENCH_SOURCES})
target_include_directories(fsbench PRIVATE ${CMAKE_SOURCE_DIR}/src)

find_package(Threads REQUIRED)
target_link_libraries(fsbench PRIVATE Threads::Threads)

if(MSVC)
  target_compile_options(fsbench PRIVATE /W4 /permissive- /utf-8 /EHsc /O2 /MP)
  target_compile_definitions(fsbench PRIVATE _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
  # longPathAware: paths past MAX_PATH work when the LongPathsEnabled registry value is set.
  target_sources(fsbench PRIVATE ${CMAKE_SOURCE_DIR}/src/fsbench.manifest)
else()
  target_compile_options(fsbench PRIVATE -Wall -Wextra -O2)
endif()

if(WIN32)
  target_link_libraries(fsbench PRIVATE advapi32 winmm)
  if(MINGW)
    target_link_options(fsbench PRIVATE -static)
  endif()
endif()

if(APPLE)
  # Leave symbols out while linking: stripping later would break the code signature.
  target_link_options(fsbench PRIVATE -Wl,-dead_strip -Wl,-x -Wl,-S)
  target_link_libraries(fsbench PRIVATE "-framework IOKit" "-framework CoreFoundation")
  # Ad-hoc signature. The linker signs only the Apple silicon half of a universal binary.
  add_custom_command(TARGET fsbench POST_BUILD COMMAND codesign --force --sign - $<TARGET_FILE:fsbench> VERBATIM)
endif()

# macOS has no static system libraries; a program that uses only those runs on every Mac anyway.
if(FSBENCH_STATIC AND NOT MSVC AND NOT APPLE)
  target_link_options(fsbench PRIVATE -static)
endif()

# ---- installation and packages (cpack)
include(GNUInstallDirs)
if(WIN32 OR APPLE)
  install(TARGETS fsbench RUNTIME DESTINATION .)
  install(FILES README.md CHANGELOG.md LICENSE DESTINATION .)
else()
  install(TARGETS fsbench RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES README.md CHANGELOG.md LICENSE DESTINATION ${CMAKE_INSTALL_DOCDIR})
endif()

set(FSBENCH_PACKAGE_ARCH "${CMAKE_SYSTEM_PROCESSOR}" CACHE STRING "Architecture in package file names, e.g. x64 or arm64")
string(TOLOWER "${CMAKE_SYSTEM_NAME}" FSBENCH_PACKAGE_OS)
if(APPLE)
  set(FSBENCH_PACKAGE_OS macos)
endif()
set(CPACK_PACKAGE_NAME fsbench)
set(CPACK_PACKAGE_VENDOR "Binchitects")
set(CPACK_PACKAGE_CONTACT "Binchitects <https://github.com/Binchitects/fs-bench>")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/Binchitects/fs-bench")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Filesystem tests and benchmarks, and the impact of programs on a system")
set(CPACK_PACKAGE_FILE_NAME "fsbench-${PROJECT_VERSION}-${FSBENCH_PACKAGE_OS}-${FSBENCH_PACKAGE_ARCH}")
set(CPACK_RESOURCE_FILE_LICENSE ${CMAKE_CURRENT_LIST_DIR}/LICENSE)
if(NOT APPLE)
  set(CPACK_STRIP_FILES ON)
endif()
set(CPACK_VERBATIM_VARIABLES ON)
if(WIN32)
  set(CPACK_GENERATOR ZIP)
elseif(APPLE)
  set(CPACK_GENERATOR TGZ)
else()
  set(CPACK_GENERATOR TGZ)
  set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
  set(CPACK_DEBIAN_PACKAGE_SECTION utils)
  set(CPACK_RPM_PACKAGE_LICENSE "AGPL-3.0-only")
  set(CPACK_RPM_PACKAGE_AUTOREQPROV OFF)
  set(CPACK_RPM_COMPRESSION_TYPE gzip)  # readable by every rpm version
  set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION /usr/share/doc)
endif()
include(CPack)

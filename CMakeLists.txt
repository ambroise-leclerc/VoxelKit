cmake_minimum_required(VERSION 4.2)

include("${CMAKE_CURRENT_LIST_DIR}/cmake/ImportStd.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/StdModule.cmake")
# The std module is built with the dialect in force here.
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

project(
    VoxelKit
    VERSION 0.1.0
    DESCRIPTION "Volumes in space and time in modern C++: readers without dependencies and a Vulkan viewer with a WebFront interface"
    LANGUAGES CXX
)

# Below these the failure would come late, from a header or from CMake itself (docs/TOOLCHAINS.md).
if(CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
    message(FATAL_ERROR "VoxelKit does not build with the Clang of Xcode: use the LLVM of Homebrew (brew install llvm).")
elseif((CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS "16.1")
        OR (CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS "20"))
    message(FATAL_ERROR "VoxelKit needs GCC 16.1 or Clang 20 or later; this is ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}.")
endif()

# CMake 4.5 no longer lists the dialects that have `import std;`: it records where the standard library describes its modules.
if(CMAKE_VERSION VERSION_GREATER_EQUAL "4.5")
    if(CMAKE_GENERATOR MATCHES "Ninja" AND EXISTS "${CMAKE_CXX_STDLIB_MODULES_JSON}")
        set(VOXELKIT_HAS_IMPORT_STD TRUE)
    endif()
elseif(23 IN_LIST CMAKE_CXX_COMPILER_IMPORT_STD)
    set(VOXELKIT_HAS_IMPORT_STD TRUE)
endif()
if(NOT VOXELKIT_HAS_IMPORT_STD)
    message(FATAL_ERROR
        "VoxelKit is written with C++ modules and `import std;`, which this configuration does not provide "
        "(compiler ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}, CMake ${CMAKE_VERSION}, generator ${CMAKE_GENERATOR}). "
        "It needs the Ninja generator and MSVC 19.50, GCC 16.1, or Clang 20 or later with libc++.")
endif()

# The sources are UTF-8, and so are the texts they hold. For every target, the standard library's module included: MSVC refuses
# to import a module built with another character set.
if(MSVC)
    string(APPEND CMAKE_CXX_FLAGS " /utf-8")
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(StandardProjectSettings)
include(PreventInSourceBuilds)
include(Cache)
include(Sanitizers)
include(CompilerWarnings)
include(CPM)

add_library(project_options INTERFACE)
target_compile_features(project_options INTERFACE cxx_std_23)
add_library(project_warnings INTERFACE)
set_project_warnings(project_warnings)
enable_sanitizers(project_options)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # GCC 16 takes the control block of a make_shared for another type once the standard library's module is inlined, and
    # reports its destruction as out of bounds: the warning stays, without failing the build.
    target_compile_options(project_warnings INTERFACE -Wno-error=array-bounds)
endif()

option(VOXELKIT_BUILD_VIEWER "Build the interactive viewer: a Vulkan engine under a WebFront interface" ON)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

find_package(Threads REQUIRED)

# The LLVM of Homebrew compiles against its own libc++, and would link against the older one of the system.
if(APPLE AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    file(REAL_PATH "${CMAKE_CXX_COMPILER}" _clang)
    get_filename_component(_clang "${_clang}" DIRECTORY)
    foreach(_libraries "${_clang}/../lib/c++" "${_clang}/../lib")
        cmake_path(NORMAL_PATH _libraries)
        if(EXISTS "${_libraries}/libc++.dylib")
            add_link_options("-L${_libraries}" "-Wl,-rpath,${_libraries}")
            break()
        endif()
    endforeach()
endif()

add_subdirectory(src)
if(VOXELKIT_BUILD_VIEWER)
    add_subdirectory(viewer)
endif()
add_subdirectory(app)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

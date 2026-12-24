# The viewer: a Vulkan engine written in modules, under an interface made with WebFront.
# The Vulkan SDK sets VULKAN_SDK; it brings glslc and the headers. The program itself needs only the loader that drivers install.
find_program(GLSLC glslc HINTS "$ENV{VULKAN_SDK}/Bin" "$ENV{VULKAN_SDK}/bin")
find_path(VULKAN_HEADERS vulkan/vulkan.h HINTS "$ENV{VULKAN_SDK}/Include" "$ENV{VULKAN_SDK}/include")
# The window: Win32 and WebView2 on Windows, where it lends itself to a swapchain; GTK 4 and WebKitGTK 6 on Linux, where it shows
# the images the engine shares with it.
if(WIN32)
    set(VIEWER_WINDOW "WEBFRONT_EMBED_WEBVIEW2 ON")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(VIEWER_WINDOW "WEBFRONT_EMBED_WEBKITGTK ON")
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(VIEWER_WEBKITGTK QUIET webkitgtk-6.0)
    endif()
    if(NOT VIEWER_WEBKITGTK_FOUND)
        message(WARNING "Viewer: not built. To build it: install WebKitGTK 6.0 (libwebkitgtk-6.0-dev on Ubuntu and Debian, webkitgtk6.0-devel on Fedora). "
            "-DVOXELKIT_BUILD_VIEWER=OFF builds the library and the command line alone.")
        return()
    endif()
else()
    message(STATUS "Viewer: its window is implemented on Windows and on Linux; building the library and the command line without it")
    return()
endif()
if(NOT GLSLC OR NOT VULKAN_HEADERS)
    if(WIN32)
        set(VIEWER_VULKAN "the Vulkan SDK (https://vulkan.lunarg.com)")
    else()
        set(VIEWER_VULKAN "glslc and the Vulkan headers (glslc and libvulkan-dev on Ubuntu and Debian, glslc and vulkan-headers on Fedora)")
    endif()
    message(WARNING "Viewer: not built. To build it: install ${VIEWER_VULKAN}. -DVOXELKIT_BUILD_VIEWER=OFF builds the library and the command line alone.")
    return()
endif()

# WebFront: its native rendering surfaces lend the engine the window, and draw the page over it.
# -DCPM_WebFront_SOURCE=/path/to/WebFront builds against a local checkout.
set(VOXELKIT_WEBFRONT_TAG 2c277b99124fae93f6c849b3d1ad6c471fbd8bb2 CACHE STRING "Commit or tag of WebFront: this one is 1.7.0")
CPMAddPackage(
    NAME WebFront
    GITHUB_REPOSITORY BareNative/WebFront
    GIT_TAG ${VOXELKIT_WEBFRONT_TAG}
    OPTIONS "${VIEWER_WINDOW}" "WEBFRONT_BUILD_EXAMPLES OFF")

# The shaders, compiled to SPIR-V and put in the program as arrays of words: MSVC has no #embed. The header names them
# beside itself, not by the path of the build tree, so that it is the same in every tree and the compiler cache serves it.
set(SHADERS volume slab compose paint blur glass)
set(SHADER_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SHADER_DIRECTORY})
set(SHADER_HEADER "#pragma once\n#include <cstdint>\nnamespace voxelkit::viewer::shaders {\n")
set(SPIRV "")
foreach(shader IN LISTS SHADERS)
    add_custom_command(
        OUTPUT ${SHADER_DIRECTORY}/${shader}.spv
        COMMAND ${GLSLC} --target-env=vulkan1.1 -O -mfmt=num -o ${SHADER_DIRECTORY}/${shader}.spv ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}.comp
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}.comp ${CMAKE_CURRENT_SOURCE_DIR}/shaders/frame.glsl
        COMMENT "Compiling ${shader}.comp" VERBATIM)
    list(APPEND SPIRV ${SHADER_DIRECTORY}/${shader}.spv)
    string(APPEND SHADER_HEADER "inline constexpr std::uint32_t ${shader}[] = {\n#include \"${shader}.spv\"\n};\n")
endforeach()
file(CONFIGURE OUTPUT ${SHADER_DIRECTORY}/Shaders.hpp CONTENT "${SHADER_HEADER}}\n" @ONLY)
add_custom_target(voxelkit_shaders DEPENDS ${SPIRV})

# The engine: modules only.
add_library(voxelkit_engine STATIC)
target_sources(voxelkit_engine
    PUBLIC
        FILE_SET CXX_MODULES BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/src FILES
            src/Viewer.cppm
            src/Engine.cppm
            src/Data.cppm
            src/Grid.cppm
            src/Scene.cppm
    PRIVATE src/Engine.cpp src/Data.cpp src/Fetch.cpp src/Grid.cpp src/Scene.cpp src/Create.cpp)
set_target_properties(voxelkit_engine PROPERTIES CXX_SCAN_FOR_MODULES ON CXX_MODULE_STD ON)
# The included words are among the dependencies only once they exist.
set_source_files_properties(src/Engine.cpp PROPERTIES OBJECT_DEPENDS "${SPIRV}")
add_dependencies(voxelkit_engine voxelkit_shaders)
target_include_directories(voxelkit_engine PUBLIC src PRIVATE ${SHADER_DIRECTORY})
target_include_directories(voxelkit_engine SYSTEM PRIVATE ${VULKAN_HEADERS})
target_link_libraries(voxelkit_engine PUBLIC VoxelKit::voxelkit PRIVATE project_options project_warnings)
if(WIN32)
    target_link_libraries(voxelkit_engine PRIVATE winhttp)
else()
    target_link_libraries(voxelkit_engine PRIVATE ${CMAKE_DL_LIBS})  # the Vulkan loader is opened at run time
endif()

# The window and the interface: the only unit that includes WebFront, compiled without the modules. It sees the engine through
# Backend.hpp, a plain header.
add_library(voxelkit_viewer STATIC src/Host.cpp)
set_target_properties(voxelkit_viewer PROPERTIES CXX_SCAN_FOR_MODULES OFF)
target_compile_features(voxelkit_viewer PUBLIC cxx_std_23)
target_include_directories(voxelkit_viewer PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(voxelkit_viewer PUBLIC VOXELKIT_VIEWER)
if(MSVC)
    # getenv and sscanf are standard C++; MSVC reports them as unsafe. The warning is turned off rather than its macro defined:
    # the declarations come from the `std` module, which is built without it.
    target_compile_options(voxelkit_engine PRIVATE /wd4996)
    target_compile_options(voxelkit_viewer PRIVATE /wd4996)
endif()
target_link_libraries(voxelkit_viewer PRIVATE WebFront::WebFront voxelkit_engine)

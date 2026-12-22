# The VoxelKit library: the module `voxelkit` and its partitions. It depends on nothing but the standard library.
add_library(voxelkit STATIC)
add_library(VoxelKit::voxelkit ALIAS voxelkit)
target_sources(voxelkit
    PUBLIC
        FILE_SET CXX_MODULES BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR} FILES
            voxelkit.cppm
            core/Core.cppm
            core/Volume.cppm
            io/Bytes.cppm
            io/Deflate.cppm
            formats/Hdf5.cppm
            formats/Formats.cppm
    PRIVATE
        io/Bytes.cpp
        io/Deflate.cpp
        core/Volume.cpp
        formats/Hdf5.cpp
        formats/Formats.cpp)
set_target_properties(voxelkit PROPERTIES CXX_SCAN_FOR_MODULES ON CXX_MODULE_STD ON)
target_compile_features(voxelkit PUBLIC cxx_std_23)
target_link_libraries(voxelkit PUBLIC Threads::Threads PRIVATE $<BUILD_INTERFACE:project_options> $<BUILD_INTERFACE:project_warnings>)
if(MSVC)
    # The standard functions that MSVC calls unsafe are standard; the mark is in the compiled std module, out of reach of a macro.
    target_compile_options(voxelkit PRIVATE /wd4996)
endif()

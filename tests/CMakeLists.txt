# The tests of the library: one program without a framework, that makes the files it reads.
add_executable(voxelkitTests tests.cpp)
target_link_libraries(voxelkitTests PRIVATE VoxelKit::voxelkit project_options project_warnings)
set_target_properties(voxelkitTests PROPERTIES CXX_SCAN_FOR_MODULES ON CXX_MODULE_STD ON)
if(MSVC)
    target_compile_options(voxelkitTests PRIVATE /wd4996)
endif()
add_test(NAME voxelkit COMMAND voxelkitTests)

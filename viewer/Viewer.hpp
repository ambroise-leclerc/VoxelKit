#pragma once
#include <string>

namespace voxelkit::viewer {

struct Options {
    std::string input;    ///< What to open first; empty: the gallery.
    std::string dataset;  ///< Which volume of a file that holds several.
    std::string rawSize, rawType;
    std::string window{"1600x1000"};
    std::string script, recordDirectory;
};

/// Opens the window and returns when it is closed: the status of the program.
int run(const Options& options);

}  // namespace voxelkit::viewer

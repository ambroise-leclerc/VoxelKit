#include "Backend.hpp"

import std;
import voxelkit;
import voxelkit.viewer;

// Backend belongs to no module: what it declares is defined in a unit that belongs to none either.
namespace voxelkit::viewer {

std::unique_ptr<Backend> Backend::create(std::string& why) { return makeBackend(why); }

std::string savePicture(const std::string& path, int width, int height, const std::string& rgb) {
    const auto written = writePng(path, static_cast<std::size_t>(width), static_cast<std::size_t>(height), 3, std::as_bytes(std::span(rgb)));
    return written ? std::string{} : written.error();
}

}  // namespace voxelkit::viewer
module;
#include "Backend.hpp"
export module voxelkit.viewer:scene;

import std;

export namespace voxelkit::viewer {

/// The engine and what it shows, behind the interface the window knows. Never null; `why` says what prevents it from running.
[[nodiscard]] std::unique_ptr<Backend> makeBackend(std::string& why);

}  // namespace voxelkit::viewer

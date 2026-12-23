export module voxelkit.viewer:data;

import std;
import voxelkit;

export namespace voxelkit::viewer {

/// A volume worth seeing, that the program makes or that is public and fetched from where its authors keep it.
struct Source {
    std::string id, title, place, description, format, licence, credit, kind, modality;
    std::vector<std::string> tags;
    double megabytes{0}, instants{1};
    std::string url{};   ///< Empty: the program makes it.
    std::string file{};  ///< Its name on this machine.
    Vec3 spacing{0, 0, 0};  ///< When the file does not say.
    std::string unit{};
};

[[nodiscard]] const std::vector<Source>& sources();
/// Where fetched volumes are kept: %LOCALAPPDATA%/VoxelKit/data, or ~/.cache/voxelkit.
[[nodiscard]] std::filesystem::path cacheDirectory();
/// Where the pictures and the annotations a person asks for are written: a VoxelKit folder among their documents.
[[nodiscard]] std::filesystem::path outputDirectory();

/// A volume made by the program: "demo:vortex" turns over time, "demo:fractal" is a still shape.
[[nodiscard]] Result<Volume> makeDemo(std::string_view id, const std::function<void(double)>& progress);

/// Fetches a file over HTTP or HTTPS. `progress` is told the part received and answers false to stop.
[[nodiscard]] Result<void> download(const std::string& url, const std::filesystem::path& to, const std::function<bool(double)>& progress);

}  // namespace voxelkit::viewer

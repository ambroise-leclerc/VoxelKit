export module voxelkit.viewer:grid;

import std;
import voxelkit;

export namespace voxelkit::viewer {

/// A fan of beams from an apex: the first two indexes of the grid are angles, the third a distance. Lengths are millimetres.
struct Sector {
    bool on{false};
    bool depthFirst{false};       ///< The distance is the first index of the grid, not the last.
    double nearest{0}, farthest{1};  ///< Distances to the apex of the two ends of a beam.
    double firstAcross{0}, sweepAcross{1}, firstAlong{0}, sweepAlong{1};  ///< Radians.
    Vec3 apex;
};

/**
 * @brief Where the samples of a volume are in the space the viewer draws
 *
 * That space is a box from the origin to `extent`, in the unit of the volume. A regular grid fills it, index by index. A sector is
 * bent into it as it was acquired, so that distances and angles measured on the screen are true.
 */
struct Grid {
    std::array<std::size_t, 3> size{1, 1, 1};
    Vec3 extent{1, 1, 1};
    double grain{1};  ///< The smallest distance between two samples.
    Sector sector;
    std::string unit;
    Vec3 up{0, 0, 1};  ///< The direction that should be at the top of the screen.

    [[nodiscard]] static Grid of(const Volume& volume);
    /// The place in the texture, each coordinate from 0 to 1; outside that, the point is outside the volume.
    [[nodiscard]] Vec3 place(const Vec3& world) const;
    [[nodiscard]] bool holds(const Vec3& world) const {
        const auto at = place(world);
        return at.x >= 0 && at.y >= 0 && at.z >= 0 && at.x <= 1 && at.y <= 1 && at.z <= 1;
    }
};

/// The stored value at a point, between the eight samples around it; nothing outside the volume.
[[nodiscard]] std::optional<double> valueAt(const Volume& volume, const Grid& grid, const Vec3& world, std::size_t instant);

/// The smallest and the largest stored value, every sample read.
[[nodiscard]] std::pair<double, double> exactRange(const Volume& volume);

/// One instant as the card wants it: one or two bytes a sample, `from` at 0 and `to` at the largest number.
[[nodiscard]] std::vector<std::byte> texels(const Volume& volume, std::size_t instant, bool sixteen, double from, double to);

constexpr std::uint32_t paletteRows = 14;
/// Rows of 256 colours with their opacity, R G B A.
[[nodiscard]] std::vector<std::uint32_t> makePalettes();
/// The colormaps, in the order of the rows: the name of each, and the CSS gradient that shows it.
[[nodiscard]] std::vector<std::pair<std::string, std::string>> colormaps();

/// Runs `body(first, last)` over `count` items, on every core.
void inParallel(std::size_t count, const std::function<void(std::size_t, std::size_t)>& body);

}  // namespace voxelkit::viewer

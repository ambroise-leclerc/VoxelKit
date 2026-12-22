/** @brief Opening a volume, whatever the file: HDF5, NIfTI, NRRD, MetaImage, or bare samples whose name tells the shape. */
export module voxelkit:formats;

import std;
import :core;
import :volume;

export namespace voxelkit {

/** @brief One volume among those a file holds. */
struct Entry {
    std::string dataset;  ///< What to give to `OpenOptions::dataset`; empty when the file holds only one.
    std::array<std::size_t, 3> size{};
    std::size_t instants{1};
    std::string type;
};

struct OpenOptions {
    /// Which volume of a file that holds several; empty: the one with the most instants, then the largest.
    std::string dataset;
    /// For bare samples whose name does not tell: "500x500x100" and "float32".
    std::string rawSize, rawType;
    /// Told while a long read goes on: what is being done, and the part done.
    std::function<void(std::string_view stage, double fraction)> progress;
};

/**
 * @brief Opens a volume
 *
 * The format is recognised by the content of the file, then by its name. A name with a `*` opens every file it matches,
 * in the order of their names, as the instants of one volume: `CLOUDf*.f32` is a storm over 48 hours.
 *
 * @code
 * auto volume = voxelkit::open("heart.seq.nrrd");
 * if (!volume) std::println("{}", volume.error());
 * @endcode
 */
[[nodiscard]] Result<Volume> open(const std::filesystem::path& path, const OpenOptions& options = {});

/** @brief What a file holds, without reading its samples. */
[[nodiscard]] Result<std::vector<Entry>> contents(const std::filesystem::path& path);

/** @brief True when the name looks like something `open` reads. */
[[nodiscard]] bool looksReadable(const std::filesystem::path& path);

/** @brief Writes a volume as NRRD, samples as they are: every instant, the geometry, nothing lost. */
[[nodiscard]] Result<void> writeNrrd(const std::filesystem::path& path, const Volume& volume);

/** @brief Writes an image of 8 bits per channel as PNG. `channels` is 1, 3 or 4. */
[[nodiscard]] Result<void> writePng(const std::filesystem::path& path, std::size_t width, std::size_t height, std::size_t channels, std::span<const std::byte> pixels);

}  // namespace voxelkit

/** @brief A volume in space and time: a regular grid of samples, one buffer for each instant. */
export module voxelkit:volume;

import std;
import :core;

export namespace voxelkit {

enum class Sample : std::uint8_t { u8, i8, u16, i16, u32, i32, u64, i64, f32, f64 };

[[nodiscard]] constexpr std::size_t bytesOf(Sample s) {
    constexpr std::array<std::size_t, 10> sizes{1, 1, 2, 2, 4, 4, 8, 8, 4, 8};
    return sizes[static_cast<std::size_t>(s)];
}
[[nodiscard]] constexpr std::string_view nameOf(Sample s) {
    constexpr std::array<std::string_view, 10> names{"uint8", "int8", "uint16", "int16", "uint32", "int32", "uint64", "int64", "float32", "float64"};
    return names[static_cast<std::size_t>(s)];
}

/** @brief One stored sample as a number, whatever its type. The bytes are in the order of this machine. */
[[nodiscard]] inline double sampleAt(const std::byte* at, Sample s) {
    const auto read = [&]<typename T>(std::type_identity<T>) {
        T value;
        std::memcpy(&value, at, sizeof(T));
        return static_cast<double>(value);
    };
    switch (s) {
        case Sample::u8: return read(std::type_identity<std::uint8_t>{});
        case Sample::i8: return read(std::type_identity<std::int8_t>{});
        case Sample::u16: return read(std::type_identity<std::uint16_t>{});
        case Sample::i16: return read(std::type_identity<std::int16_t>{});
        case Sample::u32: return read(std::type_identity<std::uint32_t>{});
        case Sample::i32: return read(std::type_identity<std::int32_t>{});
        case Sample::u64: return read(std::type_identity<std::uint64_t>{});
        case Sample::i64: return read(std::type_identity<std::int64_t>{});
        case Sample::f32: return read(std::type_identity<float>{});
        default: return read(std::type_identity<double>{});
    }
}

/**
 * @brief How the grid sits in the world
 *
 * A grid is `regular` when its three axes are lengths. An ultrasound probe that sweeps a sector gives a `sector`: the first
 * two axes of the grid are angles in radians around an apex, the third is the distance along the beam.
 */
enum class Geometry : std::uint8_t { regular, sector };

/**
 * @brief Samples on a grid of three dimensions, at one or several instants
 *
 * The first index of the grid varies fastest in memory. `axes[i]` is the direction in the world of the index `i`, so a file
 * whose fastest axis is its depth is used as it is stored, without a copy: only the axes say so. The samples of each
 * instant are a buffer of their own, which may be a part of a mapped file.
 */
struct Volume {
    std::string name;    ///< For a person: the name of the file or of its dataset.
    std::string source;  ///< Where it was read.
    std::string format;  ///< "HDF5", "NIfTI-1", "NRRD"...
    std::array<std::size_t, 3> size{0, 0, 0};
    Sample sample{Sample::u8};
    std::vector<Buffer> frames;

    Vec3 spacing{1, 1, 1};                                  ///< Between two samples along each index.
    Vec3 origin{0, 0, 0};                                   ///< Of the first sample, in the world.
    std::array<Vec3, 3> axes{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};  ///< Unit directions of the three indexes.
    std::string unit;                                       ///< Of the lengths: "mm", "µm", "m"; empty when the file does not say.
    double frameSeconds{0};                                 ///< Between two instants; 0 when the file does not say.
    Geometry geometry{Geometry::regular};
    double apex{0};                                         ///< Of a sector: where the beams meet, along the depth, in the unit of the depth.
    double slope{1}, intercept{0};                          ///< A physical value is `stored * slope + intercept`.
    std::vector<std::pair<std::string, std::string>> facts;  ///< What the file says of itself, to be shown.

    [[nodiscard]] std::size_t voxels() const { return size[0] * size[1] * size[2]; }
    [[nodiscard]] std::size_t frameBytes() const { return voxels() * bytesOf(sample); }
    [[nodiscard]] std::size_t instants() const { return frames.size(); }
    /** @brief Lengths of the three sides of the grid, in the unit of the volume. */
    [[nodiscard]] Vec3 extent() const { return {static_cast<double>(size[0]) * spacing.x, static_cast<double>(size[1]) * spacing.y, static_cast<double>(size[2]) * spacing.z}; }
    /** @brief The stored value at a place of the grid, which must be inside it. */
    [[nodiscard]] double at(std::size_t i, std::size_t j, std::size_t k, std::size_t instant = 0) const {
        return sampleAt(frames[instant].bytes.data() + ((k * size[1] + j) * size[0] + i) * bytesOf(sample), sample);
    }
    /** @brief Checks that the buffers hold what the sizes say. Every reader ends with it. */
    [[nodiscard]] Result<void> check() const {
        if (size[0] == 0 || size[1] == 0 || size[2] == 0) return fail("{} is empty", name);
        if (frames.empty()) return fail("{} holds no instant", name);
        for (const auto& frame : frames)
            if (frame.bytes.size() != frameBytes()) return fail("{} does not hold the {} bytes its dimensions say", name, frameBytes());
        return {};
    }
};

/** @brief What the samples are worth: their extremes, the values between which nearly all of them lie, and how they spread. */
struct Statistics {
    double lowest{0}, highest{1};    ///< Stored values.
    double low{0}, high{1};          ///< Between the 0.5th and the 99.9th hundredth: what a display starts from.
    std::array<float, 256> histogram{};  ///< From `lowest` to `highest`, the tallest bar is 1.
};
/** @brief Looks at a regular part of the samples, a few millions at most, over all the instants. */
[[nodiscard]] Statistics measure(const Volume& volume);

/**
 * @brief A volume reduced by an integer along each index, each sample the mean of those it replaces
 *
 * It is what is shown when a card cannot hold the whole grid. The type of the samples is kept.
 */
[[nodiscard]] Volume reduce(const Volume& volume, std::array<std::size_t, 3> by, const std::function<void(double)>& progress = {});

}  // namespace voxelkit

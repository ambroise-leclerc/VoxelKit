module voxelkit.viewer;

import std;
import voxelkit;
import :grid;

namespace voxelkit::viewer {

namespace {
template <typename Body>
auto typed(Sample sample, const std::byte* data, Body&& body) {
    switch (sample) {
        case Sample::u8: return body(reinterpret_cast<const std::uint8_t*>(data));
        case Sample::i8: return body(reinterpret_cast<const std::int8_t*>(data));
        case Sample::u16: return body(reinterpret_cast<const std::uint16_t*>(data));
        case Sample::i16: return body(reinterpret_cast<const std::int16_t*>(data));
        case Sample::u32: return body(reinterpret_cast<const std::uint32_t*>(data));
        case Sample::i32: return body(reinterpret_cast<const std::int32_t*>(data));
        case Sample::u64: return body(reinterpret_cast<const std::uint64_t*>(data));
        case Sample::i64: return body(reinterpret_cast<const std::int64_t*>(data));
        case Sample::f32: return body(reinterpret_cast<const float*>(data));
        default: return body(reinterpret_cast<const double*>(data));
    }
}

}  // namespace

void inParallel(std::size_t count, const std::function<void(std::size_t, std::size_t)>& body) {
    const auto threads = std::clamp<std::size_t>(std::thread::hardware_concurrency(), 1, 32);
    const auto each = std::max<std::size_t>(1, (count + threads - 1) / threads);
    std::vector<std::jthread> pool;
    for (std::size_t first = each; first < count; first += each) pool.emplace_back([&body, first, last = std::min(count, first + each)] { body(first, last); });
    body(0, std::min(count, each));
}

Grid Grid::of(const Volume& volume) {
    Grid g;
    g.size = volume.size;
    g.unit = volume.unit;
    const auto count = [&](std::size_t a) { return static_cast<double>(volume.size[a]); };
    // The top of the screen: where the file says the head is, else the last index.
    std::size_t tallest = 2;
    for (std::size_t a = 0; a < 3; ++a)
        if (std::abs(volume.axes[a].z) > std::abs(volume.axes[tallest].z) + 1e-9) tallest = a;
    const double sign = volume.axes[tallest].z < 0 ? -1.0 : 1.0;
    g.up = tallest == 0 ? Vec3{sign, 0, 0} : tallest == 1 ? Vec3{0, sign, 0} : Vec3{0, 0, sign};

    if (volume.geometry != Geometry::sector) {
        g.extent = {count(0) * volume.spacing.x, count(1) * volume.spacing.y, count(2) * volume.spacing.z};
        g.grain = std::min({volume.spacing.x, volume.spacing.y, volume.spacing.z});
        return g;
    }
    // The file counts in metres and radians; the viewer in millimetres. A sample is the middle of its cell.
    auto& s = g.sector;
    s.on = true;
    s.depthFirst = std::abs(volume.axes[0].z) > 0.5;
    const std::size_t deep = s.depthFirst ? 0 : 2, across = s.depthFirst ? 2 : 0, along = 1;
    const double pace = volume.spacing[deep] * 1000, stepAcross = volume.spacing[across], stepAlong = volume.spacing[along];
    s.nearest = (volume.origin.z - volume.apex) * 1000 - pace / 2;
    s.farthest = s.nearest + count(deep) * pace;
    s.nearest = std::max(s.nearest, 1e-3);
    s.firstAcross = volume.origin.x - stepAcross / 2;
    s.sweepAcross = count(across) * stepAcross;
    s.firstAlong = volume.origin.y - stepAlong / 2;
    s.sweepAlong = count(along) * stepAlong;
    const double widest = std::min(1.45, std::max(std::abs(s.firstAcross), std::abs(s.firstAcross + s.sweepAcross)));
    const double longest = std::min(1.45, std::max(std::abs(s.firstAlong), std::abs(s.firstAlong + s.sweepAlong)));
    const double halfX = s.farthest * std::sin(widest), halfY = s.farthest * std::sin(longest);
    const double top = s.nearest / std::sqrt(1 + std::pow(std::tan(widest), 2) + std::pow(std::tan(longest), 2));
    s.apex = {halfX, halfY, -top};
    g.extent = {2 * halfX, 2 * halfY, s.farthest - top};
    g.grain = std::min(pace, s.nearest * std::min(stepAcross, stepAlong));
    g.unit = "mm";
    g.up = {0, 0, -1};  // the probe at the top, as on the screen of an echograph
    return g;
}

Vec3 Grid::place(const Vec3& world) const {
    if (!sector.on) return {world.x / extent.x, world.y / extent.y, world.z / extent.z};
    const Vec3 from = world - sector.apex;
    const double deep = std::max(from.z, 1e-6);
    const Vec3 natural{(std::atan2(from.x, deep) - sector.firstAcross) / sector.sweepAcross, (std::atan2(from.y, deep) - sector.firstAlong) / sector.sweepAlong,
                       (length(from) - sector.nearest) / (sector.farthest - sector.nearest)};
    return sector.depthFirst ? Vec3{natural.z, natural.y, natural.x} : natural;
}

std::optional<double> valueAt(const Volume& volume, const Grid& grid, const Vec3& world, std::size_t instant) {
    const auto at = grid.place(world);
    if (at.x < 0 || at.y < 0 || at.z < 0 || at.x > 1 || at.y > 1 || at.z > 1 || instant >= volume.instants()) return std::nullopt;
    std::array<std::size_t, 3> low{}, high{};
    std::array<double, 3> part{};
    for (std::size_t a = 0; a < 3; ++a) {
        const double index = std::clamp(at[a] * static_cast<double>(volume.size[a]) - 0.5, 0.0, static_cast<double>(volume.size[a] - 1));
        low[a] = static_cast<std::size_t>(index);
        high[a] = std::min(low[a] + 1, volume.size[a] - 1);
        part[a] = index - static_cast<double>(low[a]);
    }
    const auto read = [&](std::size_t i, std::size_t j, std::size_t k) { return volume.at(i, j, k, instant); };
    const auto along = [&](std::size_t j, std::size_t k) { return std::lerp(read(low[0], j, k), read(high[0], j, k), part[0]); };
    return std::lerp(std::lerp(along(low[1], low[2]), along(high[1], low[2]), part[1]), std::lerp(along(low[1], high[2]), along(high[1], high[2]), part[1]), part[2]);
}

std::pair<double, double> exactRange(const Volume& volume) {
    double lowest = std::numeric_limits<double>::infinity(), highest = -lowest;
    std::mutex guard;
    for (const auto& frame : volume.frames)
        inParallel(volume.voxels(), [&](std::size_t first, std::size_t last) {
            const auto [low, high] = typed(volume.sample, frame.bytes.data(), [&](const auto* samples) {
                auto least = samples[first], most = samples[first];
                for (std::size_t n = first; n < last; ++n) {
                    const auto v = samples[n];
                    if (v < least) least = v;
                    if (v > most) most = v;  // a comparison with a value that is not a number is false: it is left out
                }
                return std::pair{static_cast<double>(least), static_cast<double>(most)};
            });
            const std::scoped_lock lock{guard};
            if (std::isfinite(low)) lowest = std::min(lowest, low);
            if (std::isfinite(high)) highest = std::max(highest, high);
        });
    if (!(highest > lowest)) return {std::isfinite(lowest) ? lowest : 0.0, (std::isfinite(lowest) ? lowest : 0.0) + 1};
    return {lowest, highest};
}

std::vector<std::byte> texels(const Volume& volume, std::size_t instant, bool sixteen, double from, double to) {
    const auto count = volume.voxels();
    std::vector<std::byte> out(count * (sixteen ? 2 : 1));
    const double most = sixteen ? 65535.0 : 255.0, scale = most / std::max(to - from, 1e-300);
    typed(volume.sample, volume.frames[instant].bytes.data(), [&](const auto* samples) {
        inParallel(count, [&](std::size_t first, std::size_t last) {
            if (sixteen) {
                auto* target = reinterpret_cast<std::uint16_t*>(out.data());
                for (std::size_t n = first; n < last; ++n) {
                    const double v = (static_cast<double>(samples[n]) - from) * scale;
                    target[n] = v > 0 ? static_cast<std::uint16_t>(std::min(v, most) + 0.5) : std::uint16_t{0};  // what is not a number is 0
                }
            } else {
                auto* target = reinterpret_cast<std::uint8_t*>(out.data());
                for (std::size_t n = first; n < last; ++n) {
                    const double v = (static_cast<double>(samples[n]) - from) * scale;
                    target[n] = v > 0 ? static_cast<std::uint8_t>(std::min(v, most) + 0.5) : std::uint8_t{0};
                }
            }
        });
        return 0;
    });
    return out;
}

namespace {
/// A colormap as its authors publish it: colours at even steps, or at the places given.
struct Colormap {
    std::string_view name;
    bool diverging;  ///< Its middle is the neutral value: a density is opaque at both ends.
    std::vector<std::uint32_t> colours;  ///< 0xRRGGBB
    std::vector<double> places;          ///< Empty: even steps.
};
const std::array<Colormap, paletteRows>& maps() {
    static const std::array<Colormap, paletteRows> all{{
        {"Gray", false, {0x000000, 0xffffff}, {}},
        {"Gray, inverted", false, {0xffffff, 0x000000}, {}},
        // matplotlib: bone, hot.
        {"Bone", false, {0x000000, 0x515171, 0xa6c6c6, 0xffffff}, {0, 0.365, 0.746, 1}},
        {"Hot", false, {0x0b0000, 0xff0000, 0xffff00, 0xffffff}, {0, 0.365, 0.746, 1}},
        // DICOM PS3.6, B.1.1: red rises over the first half, green over the second, blue over the last quarter.
        {"Hot Iron", false, {0x000000, 0xff0000, 0xff8000, 0xffffff}, {0, 0.5, 0.75, 1}},
        // van der Walt, Smith and Firing: perceptually uniform.
        {"Viridis", false, {0x440154, 0x472d7b, 0x3b528b, 0x2c728e, 0x21918c, 0x28ae80, 0x5ec962, 0xaddc30, 0xfde725}, {}},
        {"Magma", false, {0x000004, 0x1d1147, 0x51127c, 0x832681, 0xb73779, 0xe75263, 0xfc8961, 0xfec488, 0xfcfdbf}, {}},
        {"Inferno", false, {0x000004, 0x210c4a, 0x56106e, 0x89226a, 0xbb3754, 0xe35932, 0xf98e09, 0xf9cb35, 0xfcffa4}, {}},
        {"Plasma", false, {0x0d0887, 0x4c02a1, 0x7e03a8, 0xa92395, 0xcc4778, 0xe56b5d, 0xf89540, 0xfdc527, 0xf0f921}, {}},
        // Nunez, Anderton and Renslow: uniform for every colour vision.
        {"Cividis", false, {0x00224e, 0x123570, 0x3b496c, 0x575d6d, 0x707173, 0x8a8678, 0xa59c74, 0xc3b369, 0xe1cc55, 0xfee838}, {}},
        // Mikhailov, Google: the rainbow without its false edges.
        {"Turbo", false, {0x30123b, 0x4662d7, 0x36aaf9, 0x1ae4b6, 0x72fe5e, 0xc7ef34, 0xfaba39, 0xf66b19, 0xca2a04, 0x7a0403}, {}},
        {"Jet", false, {0x000080, 0x0000ff, 0x00ffff, 0xffff00, 0xff0000, 0x800000}, {0, 0.125, 0.375, 0.625, 0.875, 1}},
        // Moreland: diverging, through a neutral grey.
        {"Cool to warm", true, {0x3b4cc0, 0x6788ee, 0x9abbff, 0xc9d7f0, 0xdddcdc, 0xf7c4ad, 0xf4987a, 0xde6045, 0xb40426}, {}},
        // As a colour Doppler: away in blue, towards in red, nothing in black.
        {"Doppler", true, {0x66f0ff, 0x0a5cff, 0x001a80, 0x000000, 0x800a00, 0xff3c0a, 0xffe45c}, {}},
    }};
    return all;
}
double placeOf(const Colormap& map, std::size_t stop) { return map.places.empty() ? static_cast<double>(stop) / static_cast<double>(map.colours.size() - 1) : map.places[stop]; }
}  // namespace

std::vector<std::uint32_t> makePalettes() {
    std::vector<std::uint32_t> colours(256 * paletteRows);
    for (std::size_t row = 0; row < paletteRows; ++row) {
        const auto& map = maps()[row];
        for (std::size_t n = 0; n < 256; ++n) {
            const double at = static_cast<double>(n) / 255;
            std::size_t next = 1;
            while (next + 1 < map.colours.size() && placeOf(map, next) < at) ++next;
            const double from = placeOf(map, next - 1), to = placeOf(map, next);
            const double t = std::clamp((at - from) / std::max(to - from, 1e-9), 0.0, 1.0);
            const auto channel = [&](int shift) {
                const double a = (map.colours[next - 1] >> shift) & 0xFF, b = (map.colours[next] >> shift) & 0xFF;
                return static_cast<std::uint32_t>(std::lerp(a, b, t) + 0.5);
            };
            // What a density lets through: nothing at the level that means nothing, all at the one that means most.
            const double opacity = map.diverging ? std::abs(2 * at - 1) : at;
            colours[row * 256 + n] = channel(16) | channel(8) << 8 | channel(0) << 16 | static_cast<std::uint32_t>(opacity * 255 + 0.5) << 24;
        }
    }
    return colours;
}

std::vector<std::pair<std::string, std::string>> colormaps() {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& map : maps()) {
        std::string gradient = "linear-gradient(90deg";
        for (std::size_t stop = 0; stop < map.colours.size(); ++stop) gradient += std::format(",#{:06x} {:.1f}%", map.colours[stop], placeOf(map, stop) * 100);
        out.emplace_back(std::string(map.name), gradient + ")");
    }
    return out;
}

}  // namespace voxelkit::viewer

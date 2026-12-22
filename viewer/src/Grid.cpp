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

struct Stop {
    double at, red, green, blue, opacity;
};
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

std::vector<std::uint32_t> makePalettes() {
    const std::array<std::vector<Stop>, paletteRows> rows{{
        {{0, 0, 0, 0, 0}, {1, 1, 1, 1, 1}},                                                                                                                          // 0 greys
        {{0, 0, 0, 0, 0}, {0.35, 0.32, 0.26, 0.30, 0.25}, {0.7, 0.78, 0.72, 0.64, 0.7}, {1, 1, 0.98, 0.94, 1}},                                                      // 1 bone
        {{0, 0, 0, 0, 0}, {0.25, 0.35, 0.02, 0.04, 0.2}, {0.55, 0.95, 0.25, 0.08, 0.6}, {0.8, 1, 0.72, 0.3, 0.9}, {1, 1, 1, 0.92, 1}},                               // 2 angio
        {{0, 0, 0, 0.02, 0}, {0.25, 0.23, 0.06, 0.44, 0.25}, {0.5, 0.71, 0.21, 0.47, 0.55}, {0.75, 0.99, 0.54, 0.38, 0.85}, {1, 0.99, 0.99, 0.75, 1}},               // 3 ember
        {{0, 0, 0, 0, 0}, {0.3, 0.04, 0.16, 0.42, 0.25}, {0.6, 0.12, 0.56, 0.85, 0.6}, {0.85, 0.6, 0.92, 1, 0.9}, {1, 1, 1, 1, 1}},                                  // 4 ice
        {{0, 0.27, 0, 0.33, 0}, {0.25, 0.23, 0.32, 0.55, 0.3}, {0.5, 0.13, 0.57, 0.55, 0.55}, {0.75, 0.37, 0.79, 0.38, 0.8}, {1, 0.99, 0.91, 0.14, 1}},              // 5 viridis
        {{0, 0, 0, 0, 0}, {0.3, 0, 0.3, 0.35, 0.25}, {0.6, 0.1, 0.8, 0.6, 0.6}, {0.85, 0.75, 1, 0.5, 0.9}, {1, 1, 1, 0.9, 1}},                                       // 6 aurora
        {{0, 0, 0, 0, 0}, {0.3, 0.25, 0.05, 0.4, 0.25}, {0.6, 0.8, 0.25, 0.75, 0.6}, {0.85, 1, 0.65, 0.85, 0.9}, {1, 1, 0.97, 1, 1}},                                // 7 orchid
        {{0, 0, 0, 0, 0}, {0.2, 0.35, 0.12, 0.08, 0}, {0.4, 0.75, 0.32, 0.22, 0.18}, {0.6, 0.92, 0.62, 0.45, 0.35}, {0.8, 0.95, 0.9, 0.78, 0.85}, {1, 1, 1, 1, 1}},  // 8 tissue
        {{0, 0, 0, 0, 0}, {0.35, 0.35, 0.18, 0.02, 0.25}, {0.7, 0.95, 0.68, 0.15, 0.7}, {1, 1, 0.97, 0.8, 1}},                                                       // 9 gold
        {{0, 0.1, 0.3, 1, 1}, {0.35, 0.02, 0.05, 0.3, 0.35}, {0.5, 0, 0, 0, 0}, {0.65, 0.3, 0.03, 0.02, 0.35}, {1, 1, 0.3, 0.1, 1}},                                 // 10 two ways
        {{0, 0.19, 0.07, 0.23, 0}, {0.2, 0.27, 0.44, 0.98, 0.3}, {0.4, 0.1, 0.84, 0.72, 0.5}, {0.6, 0.64, 0.99, 0.24, 0.7}, {0.8, 0.98, 0.6, 0.12, 0.85}, {1, 0.6, 0.05, 0.02, 1}},  // 11 spectrum
    }};
    std::vector<std::uint32_t> colours(256 * paletteRows);
    for (std::size_t row = 0; row < paletteRows; ++row)
        for (std::size_t n = 0; n < 256; ++n) {
            const double at = static_cast<double>(n) / 255;
            const auto& stops = rows[row];
            std::size_t next = 1;
            while (next + 1 < stops.size() && stops[next].at < at) ++next;
            const auto& a = stops[next - 1];
            const auto& b = stops[next];
            const double t = std::clamp((at - a.at) / std::max(b.at - a.at, 1e-9), 0.0, 1.0);
            const auto byte = [&](double from, double to) { return static_cast<std::uint32_t>(std::clamp(std::lerp(from, to, t), 0.0, 1.0) * 255 + 0.5); };
            colours[row * 256 + n] = byte(a.red, b.red) | byte(a.green, b.green) << 8 | byte(a.blue, b.blue) << 16 | byte(a.opacity, b.opacity) << 24;
        }
    return colours;
}

}  // namespace voxelkit::viewer

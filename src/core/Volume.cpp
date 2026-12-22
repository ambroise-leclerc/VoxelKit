module voxelkit;

import std;
import :core;
import :volume;

namespace voxelkit {

namespace {
/// Runs `body(first, last)` over `count` items, on every core.
void inParallel(std::size_t count, const std::function<void(std::size_t, std::size_t)>& body) {
    const auto threads = std::clamp<std::size_t>(std::thread::hardware_concurrency(), 1, 32);
    const auto each = std::max<std::size_t>(1, (count + threads - 1) / threads);
    std::vector<std::jthread> pool;
    for (std::size_t first = each; first < count; first += each) pool.emplace_back([&body, first, last = std::min(count, first + each)] { body(first, last); });
    body(0, std::min(count, each));
}

template <typename T>
void reduceFrame(const Volume& in, std::span<const std::byte> source, std::span<std::byte> target, std::array<std::size_t, 3> by, std::array<std::size_t, 3> size) {
    const auto* from = reinterpret_cast<const T*>(source.data());
    auto* to = reinterpret_cast<T*>(target.data());
    inParallel(size[2], [&](std::size_t first, std::size_t last) {
        for (std::size_t k = first; k < last; ++k)
            for (std::size_t j = 0; j < size[1]; ++j)
                for (std::size_t i = 0; i < size[0]; ++i) {
                    double sum = 0;
                    std::size_t count = 0;
                    for (std::size_t dk = 0; dk < by[2] && k * by[2] + dk < in.size[2]; ++dk)
                        for (std::size_t dj = 0; dj < by[1] && j * by[1] + dj < in.size[1]; ++dj) {
                            const auto* row = from + ((k * by[2] + dk) * in.size[1] + j * by[1] + dj) * in.size[0] + i * by[0];
                            for (std::size_t di = 0; di < by[0] && i * by[0] + di < in.size[0]; ++di, ++count) sum += static_cast<double>(row[di]);
                        }
                    const double mean = sum / static_cast<double>(count);
                    to[(k * size[1] + j) * size[0] + i] = std::is_floating_point_v<T> ? static_cast<T>(mean) : static_cast<T>(std::llround(mean));
                }
    });
}
}  // namespace

Statistics measure(const Volume& volume) {
    Statistics s;
    if (volume.frames.empty() || volume.voxels() == 0) return s;
    const auto bytes = bytesOf(volume.sample);
    const auto total = volume.voxels() * volume.instants();
    // A prime step visits every part of the grid without following its rows.
    const std::size_t wanted = 4'000'000;
    std::size_t step = std::max<std::size_t>(1, total / wanted);
    if (step > 1)
        for (step |= 1;; step += 2) {
            bool prime = true;
            for (std::size_t d = 3; d * d <= step && prime; d += 2) prime = step % d != 0;
            if (prime) break;
        }
    std::vector<float> values;
    values.reserve(total / step + 1);
    for (std::size_t n = 0; n < total; n += step) {
        const auto& frame = volume.frames[n / volume.voxels()];
        const double v = sampleAt(frame.bytes.data() + (n % volume.voxels()) * bytes, volume.sample);
        if (std::isfinite(v)) values.push_back(static_cast<float>(v));
    }
    if (values.empty()) return s;
    const auto [lowest, highest] = std::ranges::minmax(values);
    s.lowest = lowest;
    s.highest = highest;
    if (!(s.highest > s.lowest)) {
        s.highest = s.lowest + 1;
        s.low = s.lowest;
        s.high = s.highest;
        s.histogram[0] = 1;
        return s;
    }
    std::array<std::size_t, 256> counts{};
    const double scale = 255.999 / (s.highest - s.lowest);
    for (const auto v : values) ++counts[static_cast<std::size_t>((static_cast<double>(v) - s.lowest) * scale)];
    // The tallest bar is often the background: the second sets the scale so that the rest can be seen.
    auto sorted = counts;
    std::ranges::sort(sorted, std::greater{});
    const double top = static_cast<double>(std::max<std::size_t>(sorted[1], 1));
    for (std::size_t b = 0; b < 256; ++b) s.histogram[b] = static_cast<float>(std::min(1.0, static_cast<double>(counts[b]) / top));
    // When one value holds most of the volume, it is the emptiness around the subject: the window is that of the rest.
    const auto most = static_cast<std::size_t>(std::ranges::max_element(counts) - counts.begin());
    if (counts[most] * 5 > values.size() * 2) {
        const auto kept = std::ranges::remove_if(values, [&](float v) { return static_cast<std::size_t>((static_cast<double>(v) - s.lowest) * scale) == most; });
        if (static_cast<std::size_t>(kept.begin() - values.begin()) >= 64) values.erase(kept.begin(), values.end());
    }
    const auto nth = [&](double part) {
        const auto at = values.begin() + static_cast<std::ptrdiff_t>(std::min(values.size() - 1, static_cast<std::size_t>(part * static_cast<double>(values.size()))));
        std::nth_element(values.begin(), at, values.end());
        return static_cast<double>(*at);
    };
    s.low = nth(0.005);
    s.high = nth(0.998);
    if (!(s.high > s.low)) s.low = s.lowest, s.high = s.highest;
    return s;
}

Volume reduce(const Volume& volume, std::array<std::size_t, 3> by, const std::function<void(double)>& progress) {
    Volume out = volume;
    out.frames.clear();
    for (std::size_t a = 0; a < 3; ++a) {
        by[a] = std::max<std::size_t>(by[a], 1);
        out.size[a] = (volume.size[a] + by[a] - 1) / by[a];
    }
    // The centre of the first sample moves to the middle of those it replaces.
    for (std::size_t a = 0; a < 3; ++a) out.origin += volume.axes[a] * (volume.spacing[a] * (static_cast<double>(by[a]) - 1) / 2);
    out.spacing = {volume.spacing.x * static_cast<double>(by[0]), volume.spacing.y * static_cast<double>(by[1]), volume.spacing.z * static_cast<double>(by[2])};
    for (std::size_t t = 0; t < volume.instants(); ++t) {
        std::vector<std::byte> target(out.frameBytes());
        const auto source = volume.frames[t].bytes;
        switch (volume.sample) {
            case Sample::u8: reduceFrame<std::uint8_t>(volume, source, target, by, out.size); break;
            case Sample::i8: reduceFrame<std::int8_t>(volume, source, target, by, out.size); break;
            case Sample::u16: reduceFrame<std::uint16_t>(volume, source, target, by, out.size); break;
            case Sample::i16: reduceFrame<std::int16_t>(volume, source, target, by, out.size); break;
            case Sample::u32: reduceFrame<std::uint32_t>(volume, source, target, by, out.size); break;
            case Sample::i32: reduceFrame<std::int32_t>(volume, source, target, by, out.size); break;
            case Sample::u64: reduceFrame<std::uint64_t>(volume, source, target, by, out.size); break;
            case Sample::i64: reduceFrame<std::int64_t>(volume, source, target, by, out.size); break;
            case Sample::f32: reduceFrame<float>(volume, source, target, by, out.size); break;
            case Sample::f64: reduceFrame<double>(volume, source, target, by, out.size); break;
        }
        out.frames.push_back(Buffer::own(std::move(target)));
        if (progress) progress(static_cast<double>(t + 1) / static_cast<double>(volume.instants()));
    }
    return out;
}

}  // namespace voxelkit

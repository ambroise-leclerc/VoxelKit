module voxelkit;

import std;
import :core;
import :bytes;
import :deflate;
import :hdf5;
import :volume;
import :formats;

namespace voxelkit {

namespace {
using io::Cursor;

std::string lower(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}
std::string trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    return std::string(text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1));
}
std::vector<std::string> words(std::string_view text) {
    std::vector<std::string> out;
    std::istringstream stream{std::string(text)};
    for (std::string word; stream >> word;) out.push_back(word);
    return out;
}
std::optional<double> number(std::string_view text) {
    double value = 0;
    const auto t = trim(text);
    const auto [end, error] = std::from_chars(t.data(), t.data() + t.size(), value);
    if (error != std::errc{} || end != t.data() + t.size()) return std::nullopt;
    return value;
}
std::string show(double value) { return std::format("{:.6g}", value); }

std::optional<Sample> sampleNamed(std::string_view name) {
    static const std::map<std::string, Sample, std::less<>> names{
        {"uint8", Sample::u8}, {"uchar", Sample::u8}, {"unsigned char", Sample::u8}, {"uint8_t", Sample::u8}, {"u8", Sample::u8}, {"met_uchar", Sample::u8}, {"byte", Sample::u8},
        {"int8", Sample::i8}, {"signed char", Sample::i8}, {"int8_t", Sample::i8}, {"char", Sample::i8}, {"met_char", Sample::i8},
        {"uint16", Sample::u16}, {"ushort", Sample::u16}, {"unsigned short", Sample::u16}, {"unsigned short int", Sample::u16}, {"uint16_t", Sample::u16}, {"u16", Sample::u16}, {"met_ushort", Sample::u16},
        {"int16", Sample::i16}, {"short", Sample::i16}, {"short int", Sample::i16}, {"signed short", Sample::i16}, {"int16_t", Sample::i16}, {"i16", Sample::i16}, {"met_short", Sample::i16},
        {"uint32", Sample::u32}, {"uint", Sample::u32}, {"unsigned int", Sample::u32}, {"uint32_t", Sample::u32}, {"met_uint", Sample::u32},
        {"int32", Sample::i32}, {"int", Sample::i32}, {"signed int", Sample::i32}, {"int32_t", Sample::i32}, {"met_int", Sample::i32},
        {"uint64", Sample::u64}, {"ulonglong", Sample::u64}, {"unsigned long long", Sample::u64}, {"uint64_t", Sample::u64}, {"met_ulong_long", Sample::u64},
        {"int64", Sample::i64}, {"longlong", Sample::i64}, {"long long", Sample::i64}, {"int64_t", Sample::i64}, {"met_long_long", Sample::i64},
        {"float32", Sample::f32}, {"float", Sample::f32}, {"f32", Sample::f32}, {"met_float", Sample::f32},
        {"float64", Sample::f64}, {"double", Sample::f64}, {"f64", Sample::f64}, {"met_double", Sample::f64}};
    const auto found = names.find(lower(trim(name)));
    return found == names.end() ? std::nullopt : std::optional(found->second);
}

/// The samples in the byte order of this machine: as they are, or a swapped copy.
Buffer inNativeOrder(Buffer data, std::size_t elementSize, bool bigEndian) {
    if (elementSize < 2 || bigEndian == (std::endian::native == std::endian::big)) return data;
    std::vector<std::byte> copy(data.bytes.begin(), data.bytes.end());
    io::swapBytes(copy, elementSize);
    return Buffer::own(std::move(copy));
}

/// Cuts one buffer into the instants of a volume.
Result<void> cut(Volume& v, const Buffer& all, std::size_t instants) {
    const auto each = v.frameBytes();
    if (each == 0 || instants == 0 || all.bytes.size() / each < instants) return fail("{} holds {} bytes where its dimensions ask for {}", v.name, all.bytes.size(), each * instants);
    for (std::size_t t = 0; t < instants; ++t) v.frames.push_back({all.owner, all.bytes.subspan(t * each, each)});
    return v.check();
}

std::string stemOf(const std::filesystem::path& path) {
    auto name = path.filename().string();
    for (const std::string_view ending : {".gz", ".nii", ".nrrd", ".nhdr", ".mhd", ".mha", ".h5", ".hdf5", ".hdf", ".seq", ".raw", ".perf", ".mat"})
        if (lower(name).ends_with(ending) && name.size() > ending.size()) name.resize(name.size() - ending.size());
    return name;
}

// ---------------------------------------------------------------- HDF5

struct Candidate {
    const hdf5::Dataset* dataset{nullptr};
    std::array<std::size_t, 3> stored{};  ///< The three spatial dimensions, slowest first.
    std::size_t instants{1};
    Sample sample{Sample::u8};
};

std::vector<Candidate> candidatesOf(const hdf5::File& file) {
    std::vector<Candidate> out;
    for (const auto& d : file.datasets()) {
        Candidate c;
        c.dataset = &d;
        using Kind = hdf5::Type::Kind;
        if (d.type.kind == Kind::real && d.type.size == 4) c.sample = Sample::f32;
        else if (d.type.kind == Kind::real && d.type.size == 8) c.sample = Sample::f64;
        else if (d.type.kind == Kind::integer && std::has_single_bit(d.type.size) && d.type.size <= 8)
            c.sample = static_cast<Sample>(std::countr_zero(d.type.size) * 2 + (d.type.isSigned ? 1 : 0));
        else continue;
        std::vector<std::size_t> shape;
        for (const auto n : d.shape)
            if (n != 1) shape.push_back(static_cast<std::size_t>(n));
        if (shape.size() == 4) c.instants = shape[0], shape.erase(shape.begin());
        if (shape.size() != 3 || std::ranges::any_of(shape, [](auto n) { return n < 2; })) continue;
        std::ranges::copy(shape, c.stored.begin());
        out.push_back(c);
    }
    return out;
}

Result<Volume> fromHdf5(Buffer buffer, const std::filesystem::path& path, const OpenOptions& options) {
    const auto file = hdf5::File::open(std::move(buffer));
    if (!file) return std::unexpected(file.error());
    const auto candidates = candidatesOf(*file);
    if (candidates.empty()) {
        if (!file->notes().empty()) return fail("{}: {}", path.filename().string(), file->notes().front());
        return fail("{} holds no dataset of three or four dimensions", path.filename().string());
    }
    const Candidate* chosen = nullptr;
    for (const auto& c : candidates) {
        if (!options.dataset.empty()) {
            if (c.dataset->path == options.dataset || c.dataset->path == "/" + options.dataset) chosen = &c;
            continue;
        }
        const auto weight = [](const Candidate& k) { return std::pair{k.instants > 1, k.dataset->elements()}; };
        if (!chosen || weight(c) > weight(*chosen)) chosen = &c;
    }
    if (!chosen) return fail("{} holds no volume named {}", path.filename().string(), options.dataset);
    const auto& d = *chosen->dataset;

    Volume v;
    v.source = path.string();
    v.format = "HDF5";
    v.name = candidates.size() == 1 ? stemOf(path) : stemOf(path) + d.path;
    v.sample = chosen->sample;
    const auto numbers = [&](std::string_view name) -> std::span<const double> {
        for (const auto& a : d.attributes)
            if (a.name == name) return a.numbers;
        return {};
    };
    // Instruments write the shape they mean beside the data: it tells a file written depth first from one written depth last.
    auto meant = numbers("xyz_shape");
    bool withTime = false;
    if (const auto with = numbers("txyz_shape"); with.size() == 4) meant = with.subspan(1), withTime = true;
    // A cube does not tell: those that give the time first are written depth last.
    const bool depthFastest = meant.size() == 3 && static_cast<std::size_t>(meant[0]) == chosen->stored[0] && static_cast<std::size_t>(meant[2]) == chosen->stored[2] &&
                              (chosen->stored[0] != chosen->stored[2] || withTime);
    v.size = {chosen->stored[2], chosen->stored[1], chosen->stored[0]};
    const auto steps = numbers("xyz_steps"), starts = numbers("xyz_starts");
    Vec3 step{1, 1, 1}, start{0, 0, 0};
    if (steps.size() == 3 && std::ranges::all_of(steps, [](double s) { return std::isfinite(s) && s != 0; })) step = {std::abs(steps[0]), std::abs(steps[1]), std::abs(steps[2])};
    if (starts.size() == 3 && std::ranges::all_of(starts, [](double s) { return std::isfinite(s); })) start = {starts[0], starts[1], starts[2]};
    if (depthFastest) {
        v.axes = {{{0, 0, 1}, {0, 1, 0}, {1, 0, 0}}};
        v.spacing = {step.z, step.y, step.x};
    } else
        v.spacing = step;
    v.origin = start;
    if (const auto apex = numbers("sector_center"); apex.size() == 1 && steps.size() == 3 && step.x < 0.2 && step.y < 0.2) {
        v.geometry = Geometry::sector;
        v.apex = apex[0];
        v.unit = "m";
    }
    if (const auto rate = numbers("frame_rate"); rate.size() == 1 && rate[0] > 0) {
        const auto timeline = numbers("timeline");
        if (timeline.size() >= 2 && timeline[1] > timeline[0]) v.frameSeconds = (timeline[1] - timeline[0]) / rate[0];
        else if (rate[0] <= 240) v.frameSeconds = 1 / rate[0];
    }
    for (const auto& a : d.attributes) {
        if (!a.text.empty()) v.facts.emplace_back(a.name, a.text.substr(0, 240));
        else if (a.numbers.size() == 1) v.facts.emplace_back(a.name, show(a.numbers[0]));
        else if (a.numbers.size() > 1 && a.numbers.size() <= 4) v.facts.emplace_back(a.name, std::format("{::.6g}", a.numbers));
    }
    if (d.layout == hdf5::Dataset::Layout::chunked) v.facts.emplace_back("storage", d.filters.empty() ? "chunked" : "chunked, compressed");

    auto data = file->read(d, [&](double part) {
        if (options.progress) options.progress("read", part);
    });
    if (!data) return std::unexpected(data.error());
    const auto all = inNativeOrder(std::move(*data), d.type.size, d.type.bigEndian);
    if (const auto done = cut(v, all, chosen->instants); !done) return std::unexpected(done.error());
    return v;
}

// ---------------------------------------------------------------- NIfTI

Result<Volume> fromNifti(Buffer buffer, const std::filesystem::path& path) {
    const auto bytes = buffer.bytes;
    Cursor probe(bytes);
    const auto first = probe.u32();
    const bool big = first != 348 && first != 540;
    const bool second = first == 540 || std::byteswap(first) == 540;
    Volume v;
    v.source = path.string();
    v.name = stemOf(path);
    v.format = second ? "NIfTI-2" : "NIfTI-1";
    Cursor c(bytes, 0, big);
    std::array<std::int64_t, 8> dim{};
    std::array<double, 8> pixdim{};
    std::int64_t offset = 0;
    int datatype = 0, units = 0, qform = 0, sform = 0;
    double slope = 0, intercept = 0;
    std::array<double, 3> quaternion{}, shift{};
    std::array<std::array<double, 4>, 3> rows{};
    std::string description;
    if (second) {
        c.seek(12);
        datatype = c.i16();
        c.seek(16);
        for (auto& n : dim) n = c.i64();
        c.seek(104);
        for (auto& p : pixdim) p = c.f64();
        offset = c.i64();
        slope = c.f64();
        intercept = c.f64();
        c.seek(240);
        description = c.text(80);
        c.seek(344);
        qform = c.i32();
        sform = c.i32();
        for (auto& q : quaternion) q = c.f64();
        for (auto& s : shift) s = c.f64();
        for (auto& row : rows)
            for (auto& value : row) value = c.f64();
        c.seek(500);
        units = c.i32();
    } else {
        c.seek(40);
        for (auto& n : dim) n = c.i16();
        c.seek(70);
        datatype = c.i16();
        c.seek(76);
        for (auto& p : pixdim) p = static_cast<double>(c.f32());
        offset = static_cast<std::int64_t>(c.f32());
        slope = static_cast<double>(c.f32());
        intercept = static_cast<double>(c.f32());
        c.seek(123);
        units = c.u8();
        c.seek(148);
        description = c.text(80);
        c.seek(252);
        qform = c.i16();
        sform = c.i16();
        for (auto& q : quaternion) q = static_cast<double>(c.f32());
        for (auto& s : shift) s = static_cast<double>(c.f32());
        for (auto& row : rows)
            for (auto& value : row) value = static_cast<double>(c.f32());
    }
    if (!c.ok()) return fail("{} is cut short in its header", v.name);
    static const std::map<int, Sample> types{{2, Sample::u8}, {4, Sample::i16}, {8, Sample::i32}, {16, Sample::f32}, {64, Sample::f64}, {256, Sample::i8}, {512, Sample::u16}, {768, Sample::u32}, {1024, Sample::i64}, {1280, Sample::u64}};
    const auto type = types.find(datatype);
    if (type == types.end()) return fail("{} holds samples of a kind that is not read (NIfTI datatype {}): colours and complex numbers are not volumes of one value", v.name, datatype);
    v.sample = type->second;
    if (dim[0] < 3 || dim[0] > 7) return fail("{} has {} dimensions: a volume has three or four", v.name, dim[0]);
    std::size_t instants = 1;
    for (std::int64_t a = 4; a <= dim[0]; ++a) {
        if (dim[static_cast<std::size_t>(a)] < 1) return fail("{} has an empty dimension", v.name);
        instants *= static_cast<std::size_t>(dim[static_cast<std::size_t>(a)]);
    }
    for (std::size_t a = 0; a < 3; ++a) {
        if (dim[a + 1] < 1 || dim[a + 1] > 65536) return fail("{} has a dimension of {}", v.name, dim[a + 1]);
        v.size[a] = static_cast<std::size_t>(dim[a + 1]);
    }
    const auto positive = [](double p) { return std::isfinite(p) && std::abs(p) > 1e-12 ? std::abs(p) : 1.0; };
    v.spacing = {positive(pixdim[1]), positive(pixdim[2]), positive(pixdim[3])};
    if (sform > 0) {
        for (std::size_t a = 0; a < 3; ++a) {
            const Vec3 column{rows[0][a], rows[1][a], rows[2][a]};
            if (const double l = length(column); l > 1e-12) {
                v.axes[a] = column / l;
                (a == 0 ? v.spacing.x : a == 1 ? v.spacing.y : v.spacing.z) = l;
            }
        }
        v.origin = {rows[0][3], rows[1][3], rows[2][3]};
    } else if (qform > 0) {
        const double b = quaternion[0], cc = quaternion[1], d = quaternion[2];
        const Quat q{std::sqrt(std::max(0.0, 1 - b * b - cc * cc - d * d)), b, cc, d};
        v.axes = {q.rotate({1, 0, 0}), q.rotate({0, 1, 0}), q.rotate({0, 0, 1}) * (pixdim[0] < 0 ? -1.0 : 1.0)};
        v.origin = {shift[0], shift[1], shift[2]};
    }
    v.unit = (units & 7) == 1 ? "m" : (units & 7) == 2 ? "mm" : (units & 7) == 3 ? "µm" : "";
    if (instants > 1 && std::isfinite(pixdim[4]) && pixdim[4] > 0) v.frameSeconds = pixdim[4] * ((units & 56) == 16 ? 1e-3 : (units & 56) == 24 ? 1e-6 : 1.0);
    if (std::isfinite(slope) && slope != 0 && std::isfinite(intercept)) v.slope = slope, v.intercept = intercept;
    if (!trim(description).empty()) v.facts.emplace_back("description", trim(description));

    Buffer data = buffer;
    std::size_t at = static_cast<std::size_t>(std::max<std::int64_t>(offset, 0));
    const bool pair = bytes.size() >= 348 && !second && bytes[344] == std::byte{'n'} && bytes[345] == std::byte{'i'};
    if (pair) {  // the samples are in the file beside this one
        auto image = path;
        image.replace_extension(".img");
        auto mapped = io::mapFile(image);
        if (!mapped) return fail("{} keeps its samples in {}, which cannot be read", v.name, image.filename().string());
        data = std::move(*mapped);
    } else if (at < (second ? 540U : 348U))
        at = second ? 544 : 352;
    if (at > data.bytes.size()) return fail("{} is cut short", v.name);
    const Buffer samples = inNativeOrder({data.owner, data.bytes.subspan(at)}, bytesOf(v.sample), big);
    if (const auto done = cut(v, samples, instants); !done) return std::unexpected(done.error());
    return v;
}

// ---------------------------------------------------------------- headers of text

/// The lines of a header of text, up to its end; `consumed` is where the samples start.
std::vector<std::string> headerLines(std::span<const std::byte> bytes, std::size_t& consumed, bool stopAtBlank, std::string_view lastKey = {}) {
    std::vector<std::string> lines;
    std::size_t at = 0;
    while (at < bytes.size() && lines.size() < 4096) {
        std::size_t end = at;
        while (end < bytes.size() && bytes[end] != std::byte{'\n'}) ++end;
        if (end - at > 65536) break;
        std::string line(reinterpret_cast<const char*>(bytes.data() + at), end - at);
        at = std::min(end + 1, bytes.size());
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (stopAtBlank && line.empty()) break;
        lines.push_back(line);
        if (!lastKey.empty() && trim(std::string_view(line).substr(0, line.find('='))) == lastKey) break;
    }
    consumed = at;
    return lines;
}

/// "(1,0,0) (0,1,0) none" as vectors; a missing one is empty.
std::vector<std::optional<Vec3>> vectorsOf(std::string_view text) {
    std::vector<std::optional<Vec3>> out;
    for (std::size_t at = 0; at < text.size();) {
        if (text[at] == '(') {
            const auto end = text.find(')', at);
            if (end == std::string_view::npos) break;
            std::string inside(text.substr(at + 1, end - at - 1));
            std::ranges::replace(inside, ',', ' ');
            const auto parts = words(inside);
            Vec3 value;
            if (parts.size() >= 3) value = {number(parts[0]).value_or(0), number(parts[1]).value_or(0), number(parts[2]).value_or(0)};
            out.emplace_back(value);
            at = end + 1;
        } else if (text.substr(at).starts_with("none")) {
            out.emplace_back(std::nullopt);
            at += 4;
        } else
            ++at;
    }
    return out;
}

Result<Buffer> detached(const std::filesystem::path& header, const std::string& name) {
    auto file = std::filesystem::path(name);
    if (file.is_relative()) file = header.parent_path() / file;
    auto mapped = io::mapFile(file);
    if (!mapped) return fail("{} keeps its samples in {}, which cannot be read", header.filename().string(), name);
    return mapped;
}

Result<Volume> fromNrrd(Buffer buffer, const std::filesystem::path& path, const OpenOptions& options) {
    std::size_t consumed = 0;
    const auto lines = headerLines(buffer.bytes, consumed, true);
    std::map<std::string, std::string, std::less<>> fields;
    for (const auto& line : lines | std::views::drop(1)) {
        if (line.starts_with('#')) continue;
        const auto colon = line.find(':');
        if (colon == std::string::npos || line.substr(colon).starts_with(":=")) continue;
        fields[lower(trim(line.substr(0, colon)))] = trim(line.substr(colon + 1));
    }
    const auto field = [&](std::initializer_list<std::string_view> names) -> std::string {
        for (const auto name : names)
            if (const auto found = fields.find(name); found != fields.end()) return found->second;
        return {};
    };
    Volume v;
    v.source = path.string();
    v.name = stemOf(path);
    v.format = "NRRD";
    const auto type = sampleNamed(field({"type"}));
    if (!type) return fail("{} holds samples of the type '{}', which is not read", v.name, field({"type"}));
    v.sample = *type;
    std::vector<std::size_t> sizes;
    for (const auto& word : words(field({"sizes"}))) sizes.push_back(static_cast<std::size_t>(number(word).value_or(0)));
    if (static_cast<double>(sizes.size()) != number(field({"dimension"})).value_or(0) || sizes.size() < 3 || sizes.size() > 4) return fail("{} has {} dimensions: a volume has three or four", v.name, sizes.size());
    if (std::ranges::any_of(sizes, [](auto n) { return n == 0 || n > 1'000'000; })) return fail("{} has a dimension that makes no sense", v.name);
    const auto directions = vectorsOf(field({"space directions"}));
    const auto kinds = words(field({"kinds"}));
    // Of four axes one is not of space: the instants, which some programs write first, mixed sample by sample.
    std::size_t other = sizes.size() == 4 ? 3 : 4;
    if (sizes.size() == 4) {
        for (std::size_t a = 0; a < 4; ++a) {
            const bool spatial = (a < directions.size() && directions[a]) || (directions.size() != 4 && a < kinds.size() && (kinds[a] == "domain" || kinds[a] == "space"));
            if (!spatial && (directions.size() == 4 || kinds.size() == 4)) {
                other = a;
                break;
            }
        }
        if (other != 0 && other != 3) return fail("{} keeps its instants on an axis in the middle, which is not read", v.name);
    }
    const std::size_t firstSpatial = other == 0 ? 1 : 0;
    const std::size_t instants = other < 4 ? sizes[other] : 1;
    for (std::size_t a = 0; a < 3; ++a) v.size[a] = sizes[firstSpatial + a];
    const auto spacings = words(field({"spacings"}));
    for (std::size_t a = 0; a < 3; ++a) {
        auto& step = a == 0 ? v.spacing.x : a == 1 ? v.spacing.y : v.spacing.z;
        if (firstSpatial + a < directions.size() && directions[firstSpatial + a]) {
            if (const double l = length(*directions[firstSpatial + a]); l > 1e-12) step = l, v.axes[a] = *directions[firstSpatial + a] / l;
        } else if (firstSpatial + a < spacings.size()) {
            if (const auto s = number(spacings[firstSpatial + a]); s && std::isfinite(*s) && *s != 0) step = std::abs(*s);
        }
    }
    if (const auto origin = vectorsOf(field({"space origin"})); !origin.empty() && origin[0]) v.origin = *origin[0];
    if (const auto units = field({"space units"}); units.contains("mm")) v.unit = "mm";
    else if (units.contains("um") || units.contains("µm")) v.unit = "µm";
    else if (!field({"space"}).empty()) v.unit = "mm";  // the named spaces of NRRD are those of scanners
    for (const auto& name : {"space", "modality", "content"})
        if (const auto value = field({name}); !value.empty()) v.facts.emplace_back(name, value);

    Buffer data{buffer.owner, buffer.bytes.subspan(std::min(consumed, buffer.bytes.size()))};
    if (const auto file = field({"data file", "datafile"}); !file.empty()) {
        if (file.starts_with("LIST") || file.contains('%')) return fail("{} keeps its samples in several files, which is not read", v.name);
        auto other_ = detached(path, file);
        if (!other_) return std::unexpected(other_.error());
        data = std::move(*other_);
    }
    const auto encoding = lower(field({"encoding"}));
    const auto total = v.frameBytes() * instants;
    if (encoding == "gzip" || encoding == "gz") {
        if (options.progress) options.progress("decompress", 0);
        auto plain = io::inflate(data.bytes, io::Wrapper::automatic, total, total);
        if (!plain) return fail("{}: {}", v.name, plain.error());
        data = Buffer::own(std::move(*plain));
    } else if (encoding == "raw" || encoding.empty()) {
        const auto skip = number(field({"byte skip", "byteskip"})).value_or(0);
        if (skip < 0 && data.bytes.size() >= total) data.bytes = data.bytes.last(total);
        else if (skip > 0 && static_cast<std::size_t>(skip) <= data.bytes.size()) data.bytes = data.bytes.subspan(static_cast<std::size_t>(skip));
    } else
        return fail("{} is encoded as '{}', which is not read: raw and gzip are", v.name, encoding);
    data = inNativeOrder(std::move(data), bytesOf(v.sample), lower(field({"endian"})) == "big");
    if (other == 0 && instants > 1) {
        if (data.bytes.size() < total) return fail("{} holds {} bytes where its dimensions ask for {}", v.name, data.bytes.size(), total);
        const auto size = bytesOf(v.sample), voxels = v.voxels();
        std::vector<std::vector<std::byte>> frames(instants, std::vector<std::byte>(v.frameBytes()));
        for (std::size_t n = 0; n < voxels; ++n)
            for (std::size_t t = 0; t < instants; ++t) std::memcpy(frames[t].data() + n * size, data.bytes.data() + (n * instants + t) * size, size);
        for (auto& frame : frames) v.frames.push_back(Buffer::own(std::move(frame)));
        if (const auto done = v.check(); !done) return std::unexpected(done.error());
        return v;
    }
    if (const auto done = cut(v, data, instants); !done) return std::unexpected(done.error());
    return v;
}

Result<Volume> fromMeta(Buffer buffer, const std::filesystem::path& path, const OpenOptions& options) {
    std::size_t consumed = 0;
    const auto lines = headerLines(buffer.bytes, consumed, false, "ElementDataFile");
    std::map<std::string, std::string, std::less<>> fields;
    for (const auto& line : lines)
        if (const auto equal = line.find('='); equal != std::string::npos) fields[lower(trim(line.substr(0, equal)))] = trim(line.substr(equal + 1));
    const auto field = [&](std::initializer_list<std::string_view> names) -> std::string {
        for (const auto name : names)
            if (const auto found = fields.find(name); found != fields.end()) return found->second;
        return {};
    };
    const auto numbers = [&](std::initializer_list<std::string_view> names) {
        std::vector<double> out;
        for (const auto& word : words(field(names))) out.push_back(number(word).value_or(0));
        return out;
    };
    Volume v;
    v.source = path.string();
    v.name = stemOf(path);
    v.format = "MetaImage";
    v.unit = "mm";
    const auto type = sampleNamed(field({"elementtype"}));
    if (!type) return fail("{} holds samples of the type '{}', which is not read", v.name, field({"elementtype"}));
    v.sample = *type;
    if (const auto channels = numbers({"elementnumberofchannels"}); !channels.empty() && channels[0] != 1) return fail("{} holds several values for each sample, which is not read", v.name);
    const auto sizes = numbers({"dimsize"});
    if (sizes.size() < 3 || sizes.size() > 4 || std::ranges::any_of(sizes, [](double n) { return n < 1 || n > 1'000'000; })) return fail("{} has {} dimensions: a volume has three or four", v.name, sizes.size());
    for (std::size_t a = 0; a < 3; ++a) v.size[a] = static_cast<std::size_t>(sizes[a]);
    const std::size_t instants = sizes.size() == 4 ? static_cast<std::size_t>(sizes[3]) : 1;
    if (const auto steps = numbers({"elementspacing", "elementsize"}); steps.size() >= 3 && std::ranges::all_of(steps, [](double s) { return std::isfinite(s) && s != 0; }))
        v.spacing = {std::abs(steps[0]), std::abs(steps[1]), std::abs(steps[2])};
    if (const auto origin = numbers({"offset", "position", "origin"}); origin.size() >= 3) v.origin = {origin[0], origin[1], origin[2]};
    if (const auto m = numbers({"transformmatrix", "orientation", "rotation"}); m.size() == 9)
        for (std::size_t a = 0; a < 3; ++a)
            if (const Vec3 axis{m[a * 3], m[a * 3 + 1], m[a * 3 + 2]}; length(axis) > 1e-9) v.axes[a] = normalize(axis);
    const auto truth = [&](std::initializer_list<std::string_view> names) { return lower(field(names)) == "true"; };
    Buffer data{buffer.owner, buffer.bytes.subspan(std::min(consumed, buffer.bytes.size()))};
    const auto file = field({"elementdatafile"});
    if (file.empty()) return fail("{} does not say where its samples are", v.name);
    if (file != "LOCAL") {
        if (file.starts_with("LIST") || file.contains('%')) return fail("{} keeps its samples in several files, which is not read", v.name);
        auto other = detached(path, file);
        if (!other) return std::unexpected(other.error());
        data = std::move(*other);
        if (const auto skip = numbers({"headersize"}); !skip.empty() && skip[0] > 0 && static_cast<std::size_t>(skip[0]) <= data.bytes.size()) data.bytes = data.bytes.subspan(static_cast<std::size_t>(skip[0]));
    }
    const auto total = v.frameBytes() * instants;
    if (truth({"compresseddata"})) {
        if (options.progress) options.progress("decompress", 0);
        auto plain = io::inflate(data.bytes, io::Wrapper::automatic, total, total);
        if (!plain) return fail("{}: {}", v.name, plain.error());
        data = Buffer::own(std::move(*plain));
    } else if (const auto skip = numbers({"headersize"}); !skip.empty() && skip[0] < 0 && data.bytes.size() >= total)
        data.bytes = data.bytes.last(total);
    data = inNativeOrder(std::move(data), bytesOf(v.sample), truth({"elementbyteordermsb", "binarydatabyteordermsb"}));
    if (const auto done = cut(v, data, instants); !done) return std::unexpected(done.error());
    return v;
}

// ---------------------------------------------------------------- bare samples

/// "bonsai_256x256x256_uint8" tells everything; so do the options, or an ending such as ".f32".
Result<Volume> fromRaw(Buffer buffer, const std::filesystem::path& path, const OpenOptions& options) {
    Volume v;
    v.source = path.string();
    v.name = stemOf(path);
    v.format = "raw";
    std::string shape = options.rawSize, type = options.rawType;
    const auto stem = path.stem().string();
    if (shape.empty())
        for (const auto part : stem | std::views::split('_')) {
            const std::string_view word(part.begin(), part.end());
            if (std::ranges::count(word, 'x') >= 2 && word.find_first_not_of("0123456789x") == std::string_view::npos) shape = word;
            else if (sampleNamed(word)) type = word;
        }
    if (type.empty()) {
        auto ending = lower(path.extension().string());
        if (!ending.empty()) ending.erase(0, 1);
        if (sampleNamed(ending)) type = ending;
    }
    std::vector<std::size_t> sizes;
    for (const auto part : shape | std::views::split('x')) sizes.push_back(static_cast<std::size_t>(number(std::string_view(part.begin(), part.end())).value_or(0)));
    const auto sample = sampleNamed(type);
    if (sizes.size() < 3 || sizes.size() > 4 || !sample || std::ranges::any_of(sizes, [](auto n) { return n == 0 || n > 1'000'000; }))
        return fail("{} holds bare samples: its name must tell their shape and their type, as in bonsai_256x256x256_uint8.raw, or give them with --size and --type", path.filename().string());
    v.sample = *sample;
    for (std::size_t a = 0; a < 3; ++a) v.size[a] = sizes[a];
    if (const auto at = v.name.find("_" + shape); at != std::string::npos && at > 0) v.name.resize(at);
    if (const auto done = cut(v, buffer, sizes.size() == 4 ? sizes[3] : 1); !done) return std::unexpected(done.error());
    return v;
}

bool isNifti(std::span<const std::byte> bytes) {
    if (bytes.size() < 352) return false;
    std::uint32_t first = 0;
    std::memcpy(&first, bytes.data(), 4);
    if (first == 348 || std::byteswap(first) == 348) return bytes[344] == std::byte{'n'} && (bytes[345] == std::byte{'+'} || bytes[345] == std::byte{'i'}) && bytes[346] == std::byte{'1'};
    return (first == 540 || std::byteswap(first) == 540) && bytes[4] == std::byte{'n'} && bytes[5] == std::byte{'+'} && bytes[6] == std::byte{'2'};
}

Result<Volume> openOne(const std::filesystem::path& path, const OpenOptions& options) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) return fail("{} is not a file", path.string());
    auto mapped = io::mapFile(path);
    if (!mapped) return std::unexpected(mapped.error());
    Buffer buffer = std::move(*mapped);
    auto name = path;
    if (buffer.bytes.size() > 18 && buffer.bytes[0] == std::byte{0x1F} && buffer.bytes[1] == std::byte{0x8B}) {
        if (options.progress) options.progress("decompress", 0);
        auto plain = io::inflate(buffer.bytes, io::Wrapper::gzip);
        if (!plain) return fail("{}: {}", path.filename().string(), plain.error());
        buffer = Buffer::own(std::move(*plain));
        if (lower(name.extension().string()) == ".gz") name.replace_extension();
    }
    const auto ending = lower(name.extension().string());
    const auto bytes = buffer.bytes;
    const auto starts = [&](std::string_view text) { return bytes.size() >= text.size() && std::memcmp(bytes.data(), text.data(), text.size()) == 0; };
    auto read = hdf5::isHdf5(bytes)                                                  ? fromHdf5(std::move(buffer), path, options)
                : starts("NRRD")                                                     ? fromNrrd(std::move(buffer), path, options)
                : isNifti(bytes)                                                     ? fromNifti(std::move(buffer), path)
                : ending == ".mhd" || ending == ".mha" || starts("ObjectType")       ? fromMeta(std::move(buffer), path, options)
                : !options.rawSize.empty() || ending == ".raw" || sampleNamed(ending.empty() ? ending : ending.substr(1)) ? fromRaw(std::move(buffer), name, options)
                : Result<Volume>(fail("{} is of no format that is read: HDF5, NIfTI, NRRD, MetaImage, or bare samples named like bonsai_256x256x256_uint8.raw", path.filename().string()));
    if (read) read->source = path.string();
    return read;
}

/// The names that a pattern with `*` matches, in the order a person expects: 2 before 10.
std::vector<std::filesystem::path> matching(const std::filesystem::path& pattern) {
    const auto name = pattern.filename().string();
    const auto star = name.find('*');
    const auto before = name.substr(0, star), after = name.substr(star + 1);
    std::vector<std::filesystem::path> found;
    std::error_code error;
    const auto directory = pattern.parent_path().empty() ? std::filesystem::path(".") : pattern.parent_path();
    for (const auto& entry : std::filesystem::directory_iterator(directory, error)) {
        const auto candidate = entry.path().filename().string();
        if (candidate.size() >= before.size() + after.size() && candidate.starts_with(before) && candidate.ends_with(after) && entry.is_regular_file(error)) found.push_back(entry.path());
    }
    std::ranges::sort(found, [](const auto& a, const auto& b) {
        const auto x = a.filename().string(), y = b.filename().string();
        return x.size() != y.size() ? x.size() < y.size() : x < y;
    });
    return found;
}

void chunk(std::vector<std::byte>& out, std::string_view kind, std::span<const std::byte> data) {
    const auto put = [&](std::uint32_t value) {
        for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::byte>((value >> shift) & 0xFFU));
    };
    put(static_cast<std::uint32_t>(data.size()));
    const auto start = out.size();
    for (const char c : kind) out.push_back(static_cast<std::byte>(c));
    out.insert(out.end(), data.begin(), data.end());
    put(io::crc32(std::span(out).subspan(start)));
}
}  // namespace

Result<Volume> open(const std::filesystem::path& path, const OpenOptions& options) {
    if (!path.filename().string().contains('*')) return openOne(path, options);
    const auto files = matching(path);
    if (files.empty()) return fail("no file matches {}", path.string());
    Volume all;
    for (std::size_t n = 0; n < files.size(); ++n) {
        auto inner = options;
        inner.progress = {};
        auto one = openOne(files[n], inner);
        if (!one) return one;
        if (n == 0) {
            all = std::move(*one);
            auto name = path.filename().string();
            name.erase(name.find('*'), 1);
            all.name = stemOf(name);
            all.source = path.string();
        } else {
            if (one->size != all.size || one->sample != all.sample) return fail("{} has not the shape of {}", files[n].filename().string(), files[0].filename().string());
            std::ranges::move(one->frames, std::back_inserter(all.frames));
        }
        if (options.progress) options.progress("read", static_cast<double>(n + 1) / static_cast<double>(files.size()));
    }
    return all;
}

Result<std::vector<Entry>> contents(const std::filesystem::path& path) {
    std::vector<Entry> out;
    if (!path.filename().string().contains('*')) {
        auto mapped = io::mapFile(path);
        if (!mapped) return std::unexpected(mapped.error());
        if (hdf5::isHdf5(mapped->bytes)) {
            const auto file = hdf5::File::open(std::move(*mapped));
            if (!file) return std::unexpected(file.error());
            for (const auto& c : candidatesOf(*file)) out.push_back({c.dataset->path, {c.stored[2], c.stored[1], c.stored[0]}, c.instants, std::string(nameOf(c.sample))});
            return out;
        }
    }
    const auto volume = open(path);
    if (!volume) return std::unexpected(volume.error());
    out.push_back({"", volume->size, volume->instants(), std::string(nameOf(volume->sample))});
    return out;
}

bool looksReadable(const std::filesystem::path& path) {
    auto name = lower(path.filename().string());
    if (name.ends_with(".gz")) name.resize(name.size() - 3);
    for (const std::string_view ending : {".h5", ".hdf5", ".hdf", ".perf", ".nii", ".nrrd", ".nhdr", ".mhd", ".mha", ".raw", ".f32", ".mat"})
        if (name.ends_with(ending)) return true;
    return false;
}

Result<void> writeNrrd(const std::filesystem::path& path, const Volume& v) {
    if (const auto fine = v.check(); !fine) return fine;
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return fail("{} cannot be written", path.string());
    static constexpr std::array<std::string_view, 10> types{"uint8", "int8", "uint16", "int16", "uint32", "int32", "uint64", "int64", "float", "double"};
    const bool several = v.instants() > 1;
    std::string header = std::format("NRRD0004\n# Written by VoxelKit\ntype: {}\ndimension: {}\nspace dimension: 3\nsizes: {} {} {}", types[static_cast<std::size_t>(v.sample)], several ? 4 : 3, v.size[0], v.size[1], v.size[2]);
    if (several) header += std::format(" {}", v.instants());
    header += "\nspace directions:";
    for (std::size_t a = 0; a < 3; ++a) {
        const auto d = v.axes[a] * v.spacing[a];
        header += std::format(" ({},{},{})", d.x, d.y, d.z);
    }
    header += std::format("{}\nkinds: domain domain domain{}\nendian: {}\nencoding: raw\nspace origin: ({},{},{})\n\n", several ? " none" : "", several ? " list" : "",
                          std::endian::native == std::endian::big ? "big" : "little", v.origin.x, v.origin.y, v.origin.z);
    file.write(header.data(), static_cast<std::streamsize>(header.size()));
    for (const auto& frame : v.frames) file.write(reinterpret_cast<const char*>(frame.bytes.data()), static_cast<std::streamsize>(frame.bytes.size()));
    if (!file) return fail("{} could not be written whole", path.string());
    return {};
}

Result<void> writePng(const std::filesystem::path& path, std::size_t width, std::size_t height, std::size_t channels, std::span<const std::byte> pixels) {
    if (width == 0 || height == 0 || (channels != 1 && channels != 3 && channels != 4) || pixels.size() < width * height * channels) return fail("the image for {} makes no sense", path.string());
    std::vector<std::byte> out{std::byte{0x89}, std::byte{'P'}, std::byte{'N'}, std::byte{'G'}, std::byte{'\r'}, std::byte{'\n'}, std::byte{0x1A}, std::byte{'\n'}};
    std::array<std::byte, 13> head{};
    for (int i = 0; i < 4; ++i) {
        head[static_cast<std::size_t>(i)] = static_cast<std::byte>((width >> (24 - 8 * i)) & 0xFFU);
        head[static_cast<std::size_t>(4 + i)] = static_cast<std::byte>((height >> (24 - 8 * i)) & 0xFFU);
    }
    head[8] = std::byte{8};
    head[9] = std::byte{static_cast<unsigned char>(channels == 1 ? 0 : channels == 3 ? 2 : 6)};
    chunk(out, "IHDR", head);
    std::vector<std::byte> rows;
    rows.reserve((width * channels + 1) * height);
    for (std::size_t y = 0; y < height; ++y) {
        rows.push_back(std::byte{0});
        const auto row = pixels.subspan(y * width * channels, width * channels);
        rows.insert(rows.end(), row.begin(), row.end());
    }
    chunk(out, "IDAT", io::deflate(rows));
    chunk(out, "IEND", {});
    return io::writeFile(path, out);
}

}  // namespace voxelkit

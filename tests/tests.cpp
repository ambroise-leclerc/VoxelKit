// The tests of the library. No framework: each check says where it failed, and the program returns how many did.
import std;
import voxelkit;

using namespace voxelkit;

namespace {
int failures = 0;
void check(bool condition, std::string_view what, const std::source_location where = std::source_location::current()) {
    if (condition) return;
    ++failures;
    std::println(std::cerr, "{}:{}: {}", where.file_name(), where.line(), what);
}
bool near(double a, double b, double tolerance = 1e-9) { return std::abs(a - b) <= tolerance; }

template <typename T>
void put(std::vector<std::byte>& out, T value) {
    const auto* bytes = reinterpret_cast<const std::byte*>(&value);
    out.insert(out.end(), bytes, bytes + sizeof(T));
}
std::span<const std::byte> bytesOfText(std::string_view text) { return std::as_bytes(std::span(text)); }

/// A volume whose every sample says where it is: i + 10 j + 100 k + 1000 t.
Volume ramp(std::array<std::size_t, 3> size, std::size_t instants) {
    Volume v;
    v.name = "ramp";
    v.size = size;
    v.sample = Sample::i16;
    v.spacing = {0.5, 0.75, 2.0};
    v.unit = "mm";
    for (std::size_t t = 0; t < instants; ++t) {
        std::vector<std::byte> frame;
        for (std::size_t k = 0; k < size[2]; ++k)
            for (std::size_t j = 0; j < size[1]; ++j)
                for (std::size_t i = 0; i < size[0]; ++i) put(frame, static_cast<std::int16_t>(i + 10 * j + 100 * k + 1000 * t));
        v.frames.push_back(Buffer::own(std::move(frame)));
    }
    return v;
}

void compression() {
    std::string text;
    for (int n = 0; n < 4000; ++n) text += std::format("voxel {} of a volume, ", n % 37);
    const auto packed = io::deflate(bytesOfText(text));
    check(packed.size() < text.size() / 2, "deflate does not compress a repetitive text");
    const auto back = io::inflate(packed);
    check(back && back->size() == text.size() && std::memcmp(back->data(), text.data(), text.size()) == 0, "inflate does not give back what deflate took");
    // The check values of the two standards, for the text "123456789".
    check(io::crc32(bytesOfText("123456789")) == 0xCBF43926U, "crc32");
    check(io::adler32(bytesOfText("123456789")) == 0x091E01DEU, "adler32");
    const std::array<std::byte, 4> junk{std::byte{0xFF}, std::byte{0xFF}, std::byte{0xFF}, std::byte{0xFF}};
    check(!io::inflate(junk), "inflate accepts what is not a stream");
}

void geometry() {
    const Quat quarter = Quat::about({0, 0, 1}, std::numbers::pi / 2);
    const Vec3 turned = quarter.rotate({1, 0, 0});
    check(near(turned.x, 0, 1e-12) && near(turned.y, 1, 1e-12) && near(turned.z, 0, 1e-12), "a quarter turn about z takes x to y");
    const Quat half = slerp(Quat{}, quarter, 0.5);
    const Vec3 midway = half.rotate({1, 0, 0});
    check(near(midway.x, std::sqrt(0.5), 1e-12) && near(midway.y, std::sqrt(0.5), 1e-12), "slerp stops midway");
    const Quat frame = Quat::fromAxes({0, 1, 0}, {0, 0, 1}, {1, 0, 0});
    const Vec3 x = frame.rotate({1, 0, 0}), z = frame.rotate({0, 0, 1});
    check(near(x.y, 1, 1e-12) && near(z.x, 1, 1e-12), "fromAxes gives the frame it was asked");
    check(near(length(cross({1, 0, 0}, {0, 1, 0}) - Vec3{0, 0, 1}), 0), "cross");
}

void nrrd(const std::filesystem::path& directory) {
    const auto volume = ramp({5, 4, 3}, 2);
    const auto path = directory / "ramp.nrrd";
    check(static_cast<bool>(writeNrrd(path, volume)), "the NRRD cannot be written");
    const auto read = open(path);
    check(static_cast<bool>(read), "the NRRD written cannot be read");
    if (!read) return;
    check(read->size == volume.size && read->instants() == 2 && read->sample == Sample::i16, "the NRRD changed its shape");
    check(near(read->spacing.x, 0.5) && near(read->spacing.y, 0.75) && near(read->spacing.z, 2.0), "the NRRD changed its spacing");
    check(read->at(4, 3, 2, 1) == 1234 && read->at(1, 0, 0, 0) == 1, "the NRRD changed its samples");
    const auto held = contents(path);
    check(held && held->size() == 1 && (*held)[0].instants == 2, "contents does not describe the NRRD");

    // Time first, as 3D Slicer writes its sequences: the samples of the instants are interleaved.
    std::string header = "NRRD0004\ntype: uint8\ndimension: 4\nsizes: 2 3 2 2\nkinds: list domain domain domain\nencoding: raw\nspace directions: none (1,0,0) (0,1,0) (0,0,3)\n\n";
    std::vector<std::byte> file(bytesOfText(header).begin(), bytesOfText(header).end());
    for (int voxel = 0; voxel < 12; ++voxel)
        for (int t = 0; t < 2; ++t) file.push_back(static_cast<std::byte>(voxel + 100 * t));
    const auto listPath = directory / "list.nrrd";
    check(static_cast<bool>(io::writeFile(listPath, file)), "a file cannot be written");
    const auto list = open(listPath);
    check(list && list->instants() == 2 && list->size == std::array<std::size_t, 3>{3, 2, 2}, "a NRRD with time first is not understood");
    if (list && list->instants() == 2) check(list->at(2, 1, 1, 0) == 11 && list->at(2, 1, 1, 1) == 111 && near(list->spacing.z, 3), "a NRRD with time first is read out of order");
}

void nifti(const std::filesystem::path& directory) {
    // NIfTI-1 in one file: a header of 348 bytes, four of extension, then the samples; four instants of 3 x 2 x 2 floats.
    std::vector<std::byte> file(352, std::byte{0});
    const auto set = [&](std::size_t at, auto value) { std::memcpy(file.data() + at, &value, sizeof(value)); };
    set(0, std::int32_t{348});
    const std::array<std::int16_t, 8> dim{4, 3, 2, 2, 4, 1, 1, 1};
    for (std::size_t n = 0; n < 8; ++n) set(40 + 2 * n, dim[n]);
    set(70, std::int16_t{16});  // float32
    set(72, std::int16_t{32});
    const std::array<float, 8> pixdim{1, 2.0F, 2.0F, 4.0F, 1500.0F, 0, 0, 0};
    for (std::size_t n = 0; n < 8; ++n) set(76 + 4 * n, pixdim[n]);
    set(108, 352.0F);
    set(112, 2.0F);  // slope
    set(116, 1.0F);  // intercept
    file[123] = std::byte{2 | 16};  // millimetres, milliseconds
    std::memcpy(file.data() + 344, "n+1", 4);
    for (int n = 0; n < 48; ++n) put(file, static_cast<float>(n));
    const auto path = directory / "series.nii";
    check(static_cast<bool>(io::writeFile(path, file)), "a file cannot be written");
    const auto read = open(path);
    check(static_cast<bool>(read), "the NIfTI cannot be read");
    if (!read) return;
    check(read->instants() == 4 && read->size == std::array<std::size_t, 3>{3, 2, 2} && read->sample == Sample::f32, "the NIfTI has another shape");
    check(near(read->spacing.z, 4) && read->unit == "mm" && near(read->frameSeconds, 1.5, 1e-6), "the NIfTI has other steps");
    check(near(read->slope, 2) && near(read->intercept, 1) && read->at(1, 1, 1, 3) == 46, "the NIfTI has other samples");

    // The same, compressed: what the public archives hold.
    std::vector<std::byte> gz{std::byte{0x1F}, std::byte{0x8B}, std::byte{8}, std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0xFF}};
    const auto packed = io::deflate(file);
    // deflate() makes a zlib stream: its two first bytes and its four last are zlib's, the rest is the stream gzip wants.
    gz.insert(gz.end(), packed.begin() + 2, packed.end() - 4);
    put(gz, io::crc32(file));
    put(gz, static_cast<std::uint32_t>(file.size()));
    const auto packedPath = directory / "series.nii.gz";
    check(static_cast<bool>(io::writeFile(packedPath, gz)), "a file cannot be written");
    const auto unpacked = open(packedPath);
    check(unpacked && unpacked->instants() == 4 && unpacked->at(2, 0, 0, 0) == 2, "a compressed NIfTI is not read");
}

void metaImage(const std::filesystem::path& directory) {
    const std::string header = "ObjectType = Image\nNDims = 3\nDimSize = 4 3 2\nElementSpacing = 0.5 0.5 1.5\nElementType = MET_USHORT\nElementDataFile = LOCAL\n";
    std::vector<std::byte> file(bytesOfText(header).begin(), bytesOfText(header).end());
    for (int n = 0; n < 24; ++n) put(file, static_cast<std::uint16_t>(n * 3));
    const auto path = directory / "image.mha";
    check(static_cast<bool>(io::writeFile(path, file)), "a file cannot be written");
    const auto read = open(path);
    check(read && read->size == std::array<std::size_t, 3>{4, 3, 2} && read->sample == Sample::u16, "the MetaImage is not read");
    if (read) check(read->at(3, 2, 1) == 69 && near(read->spacing.z, 1.5), "the MetaImage has other samples");
}

void raw(const std::filesystem::path& directory) {
    std::vector<std::byte> file;
    for (int n = 0; n < 60; ++n) file.push_back(static_cast<std::byte>(n));
    const auto path = directory / "block_5x4x3_uint8.raw";
    check(static_cast<bool>(io::writeFile(path, file)), "a file cannot be written");
    const auto read = open(path);
    check(read && read->size == std::array<std::size_t, 3>{5, 4, 3} && read->at(4, 3, 2) == 59, "a raw volume named after its shape is not read");
    check(!open(directory / "nothing.nrrd"), "a file that does not exist is opened");
    check(looksReadable(path) && !looksReadable(directory / "notes.txt"), "looksReadable");
}

void measures() {
    const auto volume = ramp({8, 8, 8}, 1);
    const auto statistics = measure(volume);
    check(near(statistics.lowest, 0) && near(statistics.highest, 777), "measure does not find the range");
    const auto smaller = reduce(volume, {2, 2, 2});
    check(smaller.size == std::array<std::size_t, 3>{4, 4, 4} && near(smaller.spacing.x, 1.0) && near(smaller.spacing.z, 4.0), "reduce does not halve");
    // The mean of the eight samples of a corner: (0 + 1) / 2 + 10 (0 + 1) / 2 + 100 (0 + 1) / 2.
    check(near(smaller.at(0, 0, 0), 55.5, 0.51), "reduce does not average");
    check(static_cast<bool>(volume.check()), "a sound volume fails its own check");
}

void picture(const std::filesystem::path& directory) {
    std::vector<std::byte> pixels(16 * 8 * 3);
    for (std::size_t n = 0; n < pixels.size(); ++n) pixels[n] = static_cast<std::byte>(n * 7);
    const auto path = directory / "image.png";
    check(static_cast<bool>(writePng(path, 16, 8, 3, pixels)), "the PNG cannot be written");
    const auto file = io::readFile(path);
    check(file && file->size() > 57 && std::memcmp(file->data(), "\x89PNG\r\n\x1a\n", 8) == 0, "the PNG does not start as one");
}
}  // namespace

int main() {
    std::error_code error;
    const auto directory = std::filesystem::temp_directory_path() / std::format("voxelkit-tests-{}", std::chrono::steady_clock::now().time_since_epoch().count());
    std::filesystem::create_directories(directory, error);
    compression();
    geometry();
    nrrd(directory);
    nifti(directory);
    metaImage(directory);
    raw(directory);
    measures();
    picture(directory);
    std::filesystem::remove_all(directory, error);
    if (failures) std::println(std::cerr, "{} checks failed", failures);
    else std::println("All checks passed");
    return failures ? 1 : 0;
}

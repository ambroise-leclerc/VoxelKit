#ifdef VOXELKIT_VIEWER
#include <Viewer.hpp>
#endif

import std;
import voxelkit;

using namespace voxelkit;

namespace {
constexpr std::string_view usage = R"(VoxelKit 0.1 - volumes in space and time

  voxelkit [file]                     opens the viewer, on the gallery or on a file
  voxelkit --info <file>              says what a file holds
  voxelkit <file> -o <out.nrrd>       converts to NRRD, every instant kept
  voxelkit <file> --picture <out.png> writes the middle slice, as a quick look

  <file>            HDF5 (.h5, .perf, MATLAB 7.3), NIfTI (.nii, .nii.gz), NRRD (.nrrd, .nhdr), MetaImage (.mhd, .mha),
                    or bare samples named like bonsai_256x256x256_uint8.raw; a name with * is a volume over time
  --dataset <name>  which volume of a file that holds several
  --size WxHxD      the shape of bare samples whose name does not tell, with --type uint8|int16|float32...
  --reduce <n>      with -o: keeps the mean of every n samples along each axis
  --window WxH      the size of the viewer's window (1600x1000)
)";

struct Arguments {
    std::string input, output, picture, window{"1600x1000"}, script, record;
    OpenOptions open;
    std::size_t reduce{1};
    bool info{false}, help{false};
};

void describe(const Volume& v) {
    const auto stats = measure(v);
    std::println("{}", v.name);
    std::println("  format     {}", v.format);
    std::println("  grid       {} x {} x {}{}", v.size[0], v.size[1], v.size[2], v.instants() > 1 ? std::format(" x {} instants", v.instants()) : "");
    std::println("  samples    {}, {:.1f} MiB", nameOf(v.sample), static_cast<double>(v.frameBytes() * v.instants()) / 1048576.0);
    std::println("  spacing    {:.6g} x {:.6g} x {:.6g} {}", v.spacing.x, v.spacing.y, v.spacing.z, v.geometry == Geometry::sector ? "(a sector: angles and depth)" : v.unit);
    if (v.frameSeconds > 0) std::println("  instants   every {:.4g} s", v.frameSeconds);
    std::println("  values     {:.6g} to {:.6g}; most between {:.6g} and {:.6g}", stats.lowest * v.slope + v.intercept, stats.highest * v.slope + v.intercept, stats.low * v.slope + v.intercept,
                 stats.high * v.slope + v.intercept);
    for (const auto& [key, value] : v.facts) std::println("  {:<10} {}", key, value);
}

int picture(const Volume& v, const std::string& path) {
    const auto stats = measure(v);
    const auto k = v.size[2] / 2, t = v.instants() / 2;
    std::vector<std::byte> pixels(v.size[0] * v.size[1]);
    for (std::size_t j = 0; j < v.size[1]; ++j)
        for (std::size_t i = 0; i < v.size[0]; ++i) pixels[j * v.size[0] + i] = static_cast<std::byte>(std::clamp((v.at(i, j, k, t) - stats.low) / (stats.high - stats.low), 0.0, 1.0) * 255);
    if (const auto written = writePng(path, v.size[0], v.size[1], 1, pixels); !written) {
        std::println(std::cerr, "{}", written.error());
        return 1;
    }
    return 0;
}
}  // namespace

int main(int argc, char* argv[]) {
    Arguments a;
    const std::vector<std::string> words(argv + 1, argv + argc);
    for (std::size_t i = 0; i < words.size(); ++i) {
        const auto& word = words[i];
        const auto value = [&](std::string& into) {
            if (i + 1 >= words.size()) {
                std::println(std::cerr, "{} needs a value\n\n{}", word, usage);
                std::exit(2);
            }
            into = words[++i];
        };
        std::string number;
        if (word == "-h" || word == "--help") a.help = true;
        else if (word == "-i" || word == "--info") a.info = true;
        else if (word == "-o" || word == "--output") value(a.output);
        else if (word == "--picture") value(a.picture);
        else if (word == "--dataset") value(a.open.dataset);
        else if (word == "--size") value(a.open.rawSize);
        else if (word == "--type") value(a.open.rawType);
        else if (word == "--window") value(a.window);
        else if (word == "--script") value(a.script);
        else if (word == "--record") value(a.record);
        else if (word == "--reduce") {
            value(number);
            a.reduce = static_cast<std::size_t>(std::clamp(std::atoi(number.c_str()), 1, 64));
        } else if (word.starts_with("-") && word.size() > 1) {
            std::println(std::cerr, "{} is not an option\n\n{}", word, usage);
            return 2;
        } else a.input = word;
    }
    if (a.help) {
        std::print("{}", usage);
        return 0;
    }
    if (!a.info && a.output.empty() && a.picture.empty()) {
#ifdef VOXELKIT_VIEWER
        return viewer::run({.input = a.input, .dataset = a.open.dataset, .rawSize = a.open.rawSize, .rawType = a.open.rawType, .window = a.window, .script = a.script, .recordDirectory = a.record});
#else
        std::print(std::cerr, "This build of VoxelKit has no viewer. Try --info, --picture or -o.\n\n{}", usage);
        return 2;
#endif
    }
    if (a.input.empty()) {
        std::println(std::cerr, "A file is needed\n\n{}", usage);
        return 2;
    }
    if (a.info) {
        const auto held = contents(a.input);
        if (!held) {
            std::println(std::cerr, "{}", held.error());
            return 1;
        }
        if (held->size() > 1 && a.open.dataset.empty()) {
            std::println("{} holds {} volumes:", a.input, held->size());
            for (const auto& e : *held) std::println("  {:<24} {} x {} x {}{}  {}", e.dataset, e.size[0], e.size[1], e.size[2], e.instants > 1 ? std::format(" x {} instants", e.instants) : "", e.type);
            std::println("");
        }
    }
    a.open.progress = [](std::string_view stage, double part) {
        std::print(std::cerr, "\r{} {:3.0f} %", stage, part * 100);
        if (part >= 1) std::print(std::cerr, "\r                    \r");
    };
    auto volume = open(a.input, a.open);
    if (!volume) {
        std::println(std::cerr, "{}", volume.error());
        return 1;
    }
    if (a.info) describe(*volume);
    if (a.reduce > 1) *volume = reduce(*volume, {a.reduce, a.reduce, a.reduce});
    if (!a.picture.empty())
        if (const int status = picture(*volume, a.picture)) return status;
    if (!a.output.empty()) {
        if (const auto written = writeNrrd(a.output, *volume); !written) {
            std::println(std::cerr, "{}", written.error());
            return 1;
        }
        std::println("Wrote {}", a.output);
    }
    return 0;
}

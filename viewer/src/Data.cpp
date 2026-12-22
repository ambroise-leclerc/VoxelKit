module voxelkit.viewer;

import std;
import voxelkit;
import :data;

namespace voxelkit::viewer {

namespace {
const std::string slicerTesting = "https://github.com/Slicer/SlicerTestingData/releases/download/SHA256/";
const std::string slicerStore = "https://github.com/Slicer/SlicerDataStore/releases/download/SHA256/";
const std::string sciVis = "http://klacansky.com/open-scivis-datasets/";
const std::string slicerLicence = "3D Slicer sample data; no licence stated, fetched from its authors";
const std::string sciVisLicence = "Open SciVis Datasets; acknowledgement asked, fetched from its host";

std::vector<Source> build() {
    std::vector<Source> all;
    const auto add = [&](Source s) { all.push_back(std::move(s)); };
    add({.id = "demo:vortex", .title = "Vortex", .place = "Made by VoxelKit", .description = "A column of smoke that winds and breathes: forty-eight instants computed when you open it. Nothing to fetch.",
         .format = "procedural", .licence = "MIT, as the program", .credit = "VoxelKit", .kind = "demo", .modality = "4D flow", .tags = {"4D", "flow"}, .megabytes = 0, .instants = 48});
    add({.id = "demo:fractal", .title = "Julia", .place = "Made by VoxelKit", .description = "A quaternion Julia set, sampled on a grid: a shape with no end of folds to cut through.",
         .format = "procedural", .licence = "MIT, as the program", .credit = "VoxelKit", .kind = "demo", .modality = "shape", .tags = {"3D", "surface"}, .megabytes = 0});

    add({.id = "ct-cardio", .title = "Beating heart", .place = "Cardiac CT, ten phases", .description = "A heart through one beat, gated CT. Play it, then cut through the ventricles while it moves.",
         .format = "NRRD", .licence = slicerLicence, .credit = "3D Slicer sample data (slicer.org)", .kind = "medical", .modality = "CT 4D", .tags = {"4D", "heart"}, .megabytes = 13.1, .instants = 10,
         .url = slicerStore + "d1a1119969acead6c39c7c3ec69223fa2957edc561bc5bf384a203e2284dbc93", .file = "CT-cardio.seq.nrrd"});
    add({.id = "mra-7t", .title = "Arteries of the brain", .place = "7 T time-of-flight angiography", .description = "Arteries at 0.3 mm, without contrast agent. Thicken a cut and take the brightest: the circle of Willis appears.",
         .format = "NIfTI", .licence = "PDDL (studyforrest.org)", .credit = "Hanke et al., Scientific Data 2014, doi:10.1038/sdata.2014.3", .kind = "medical", .modality = "MRA", .tags = {"angiography", "brain"},
         .megabytes = 46, .url = "https://s3.amazonaws.com/openneuro.org/ds000113/sub-01/ses-forrestgump/anat/sub-01_ses-forrestgump_angio.nii.gz", .file = "studyforrest-angio.nii.gz"});
    add({.id = "cta-cardio", .title = "Coronaries", .place = "CT angiography of the chest", .description = "Contrast in the vessels of the heart and the lungs, ribs and spine around them.",
         .format = "NRRD", .licence = slicerLicence, .credit = "3D Slicer sample data (slicer.org)", .kind = "medical", .modality = "CTA", .tags = {"angiography", "heart"}, .megabytes = 64,
         .url = slicerTesting + "3b0d4eb1a7d8ebb0c5a89cc0504640f76a030b4e869e33ff34c564c3d3b88ad2", .file = "CTACardio.nrrd"});
    add({.id = "ctp-cardio", .title = "Perfusion of the heart", .place = "CT perfusion, twenty-six instants", .description = "Contrast arriving in the heart, instant by instant. Outline a region and read its curve over time.",
         .format = "NRRD", .licence = slicerLicence, .credit = "3D Slicer sample data (slicer.org)", .kind = "medical", .modality = "CT 4D", .tags = {"4D", "perfusion"}, .megabytes = 20.5, .instants = 26,
         .url = slicerStore + "7fbb6ad0aed9c00820d66e143c2f037568025ed63db0a8db05ae7f26affeb1c2", .file = "CTP-cardio.seq.nrrd"});
    add({.id = "cta-abdomen", .title = "Abdomen", .place = "CT angiography", .description = "Aorta, kidneys and pelvis with contrast: a classic for thick cuts.",
         .format = "NRRD", .licence = "3D Slicer sample data, from the OsiriX library: research and teaching", .credit = "3D Slicer sample data (slicer.org), OsiriX", .kind = "medical", .modality = "CTA",
         .tags = {"angiography"}, .megabytes = 37, .url = slicerTesting + "146af87511520c500a3706b7b2bfb545f40d5d04dd180be3a7a2c6940e447433", .file = "Panoramix-cropped.nrrd"});
    add({.id = "mr-head", .title = "Head", .place = "MRI, T1", .description = "A head in magnetic resonance: small, quick to fetch, good to learn the cuts.",
         .format = "NRRD", .licence = slicerLicence, .credit = "3D Slicer sample data (slicer.org)", .kind = "medical", .modality = "MRI", .tags = {"brain"}, .megabytes = 6.6,
         .url = slicerTesting + "cc211f0dfd9a05ca3841ce1141b292898b2dd2d3f08286affadf823a7e58df93", .file = "MRHead.nrrd"});
    add({.id = "fmri", .title = "A brain at work", .place = "Functional MRI, three hundred instants", .description = "Ten minutes of a brain during a task, an image every two seconds. Coarse, and alive.",
         .format = "NIfTI", .licence = "CC0 (OpenNeuro ds000001)", .credit = "Schonberg et al. 2012, doi:10.3389/fnins.2012.00080", .kind = "medical", .modality = "fMRI 4D", .tags = {"4D", "brain"},
         .megabytes = 47, .instants = 300, .url = "https://s3.amazonaws.com/openneuro.org/ds000001/sub-01/func/sub-01_task-balloonanalogrisktask_run-01_bold.nii.gz", .file = "ds000001-bold.nii.gz"});
    add({.id = "aneurism", .title = "Aneurysm", .place = "Rotational angiography", .description = "Only the vessels of a head, and the aneurysm on one of them.",
         .format = "raw", .licence = sciVisLicence, .credit = "volvis.org and Philips Research, Hamburg", .kind = "medical", .modality = "angiography", .tags = {"angiography"}, .megabytes = 16.8,
         .url = sciVis + "aneurism/aneurism_256x256x256_uint8.raw", .file = "aneurism_256x256x256_uint8.raw"});
    add({.id = "foot", .title = "Foot", .place = "Rotational X-ray", .description = "The bones of a foot through its skin.",
         .format = "raw", .licence = sciVisLicence, .credit = "volvis.org and Philips Research, Hamburg", .kind = "medical", .modality = "CT", .tags = {"bone"}, .megabytes = 16.8,
         .url = sciVis + "foot/foot_256x256x256_uint8.raw", .file = "foot_256x256x256_uint8.raw"});

    add({.id = "stag-beetle", .title = "Stag beetle", .place = "Industrial CT, TU Wien", .description = "An insect at the scanner: the showpiece of volume rendering, every joint of its legs.",
         .format = "raw", .licence = sciVisLicence, .credit = "Meister Eduard Gröller, Georg Glaeser, Johannes Kastner, 2005", .kind = "science", .modality = "CT", .tags = {"surface"}, .megabytes = 684,
         .url = sciVis + "stag_beetle/stag_beetle_832x832x494_uint16.raw", .file = "stag_beetle_832x832x494_uint16.raw"});
    add({.id = "bonsai", .title = "Bonsai", .place = "CT of a small tree", .description = "Leaves, trunk, pot and soil, each at its own density.",
         .format = "raw", .licence = sciVisLicence, .credit = "volvis.org and S. Roettger, VIS, University of Stuttgart", .kind = "science", .modality = "CT", .tags = {"plant"}, .megabytes = 16.8,
         .url = sciVis + "bonsai/bonsai_256x256x256_uint8.raw", .file = "bonsai_256x256x256_uint8.raw"});
    add({.id = "engine", .title = "Engine block", .place = "Industrial CT", .description = "Two cylinders of an engine, cast metal and its cavities.",
         .format = "raw", .licence = sciVisLicence, .credit = "volvis.org and General Electric", .kind = "science", .modality = "CT", .tags = {"metal"}, .megabytes = 8.4,
         .url = sciVis + "engine/engine_256x256x128_uint8.raw", .file = "engine_256x256x128_uint8.raw"});
    add({.id = "christmas-tree", .title = "Christmas tree", .place = "CT, TU Wien", .description = "A decorated tree at the scanner: needles, baubles and their hooks.",
         .format = "raw", .licence = sciVisLicence, .credit = "Armin Kanitsar, 2002 (Kanitsar et al., IEEE Vis 2002)", .kind = "science", .modality = "CT", .tags = {"plant"}, .megabytes = 262,
         .url = sciVis + "christmas_tree/christmas_tree_512x499x512_uint16.raw", .file = "christmas_tree_512x499x512_uint16.raw"});
    add({.id = "carp", .title = "Carp", .place = "CT of a fish", .description = "The skeleton of a carp, fine as lace.",
         .format = "raw", .licence = sciVisLicence, .credit = "Michael Scheuring, Computer Graphics Group, University of Erlangen", .kind = "science", .modality = "CT", .tags = {"bone"}, .megabytes = 67,
         .url = sciVis + "carp/carp_256x256x512_uint16.raw", .file = "carp_256x256x512_uint16.raw", .spacing = {0.78125, 0.390625, 1}});
    add({.id = "heptane", .title = "Heptane fire", .place = "Simulation of combustion", .description = "A plume of burning heptane, as computed at the University of Utah.",
         .format = "raw", .licence = sciVisLicence, .credit = "University of Utah, CSAFE", .kind = "science", .modality = "simulation", .tags = {"fire"}, .megabytes = 27.5,
         .url = sciVis + "csafe_heptane/csafe_heptane_302x302x302_uint8.raw", .file = "csafe_heptane_302x302x302_uint8.raw"});
    add({.id = "turbulence", .title = "Turbulence", .place = "Simulation of a fluid", .description = "The swirls of an isotropic turbulence: no up, no down, structure at every scale.",
         .format = "raw", .licence = sciVisLicence, .credit = "TACC (Abram, Johnson); simulation by Donzis and Yeung", .kind = "science", .modality = "simulation", .tags = {"flow"}, .megabytes = 67,
         .url = sciVis + "tacc_turbulence/tacc_turbulence_256x256x256_float32.raw", .file = "tacc_turbulence_256x256x256_float32.raw"});
    return all;
}

/// Runs `body(first, last)` over `count` slices, on every core.
void inParallel(std::size_t count, const std::function<void(std::size_t, std::size_t)>& body) {
    const auto threads = std::clamp<std::size_t>(std::thread::hardware_concurrency(), 1, 32);
    const auto each = std::max<std::size_t>(1, (count + threads - 1) / threads);
    std::vector<std::jthread> pool;
    for (std::size_t first = each; first < count; first += each) pool.emplace_back([&body, first, last = std::min(count, first + each)] { body(first, last); });
    body(0, std::min(count, each));
}

/// Smooth noise from a few waves: enough to tear a column of smoke.
double swell(double x, double y, double z, double t) {
    return std::sin(x * 3.1 + t * 1.3) * std::cos(y * 2.7 - t) + std::sin(z * 4.3 + x * 1.7 + t * 0.7) * 0.6 + std::cos((x + y + z) * 6.1 - t * 2.1) * 0.3;
}

Volume vortex(const std::function<void(double)>& progress) {
    constexpr std::size_t side = 112, height = 144, instants = 48;
    Volume v;
    v.name = "Vortex";
    v.source = "demo:vortex";
    v.format = "procedural";
    v.size = {side, side, height};
    v.sample = Sample::u8;
    v.frameSeconds = 1.0 / 16;
    v.facts = {{"made by", "VoxelKit, when opened"}, {"what", "a winding column of smoke, periodic in time"}};
    const double tau = 2 * std::numbers::pi;
    for (std::size_t t = 0; t < instants; ++t) {
        std::vector<std::byte> samples(v.frameBytes());
        const double phase = tau * static_cast<double>(t) / instants;
        inParallel(height, [&](std::size_t first, std::size_t last) {
            for (std::size_t k = first; k < last; ++k) {
                const double z = static_cast<double>(k) / (height - 1);
                // The core of the column winds as it rises, and the winding travels upwards.
                const double wind = 0.05 + 0.20 * z, turn = z * 7.0 - phase;
                const double coreX = wind * std::cos(turn), coreY = wind * std::sin(turn);
                const double wide = 0.035 + 0.16 * z * z + 0.012 * std::sin(phase * 2 + z * 9);
                for (std::size_t j = 0; j < side; ++j)
                    for (std::size_t i = 0; i < side; ++i) {
                        const double x = static_cast<double>(i) / (side - 1) - 0.5, y = static_cast<double>(j) / (side - 1) - 0.5;
                        const double dx = x - coreX, dy = y - coreY, away = std::sqrt(dx * dx + dy * dy);
                        const double angle = std::atan2(dy, dx);
                        // A wall of smoke around a clear eye, torn in arms that turn with the flow.
                        const double wall = std::exp(-std::pow((away - wide) / (0.25 * wide + 0.012), 2.0));
                        const double arms = 0.5 + 0.5 * std::sin(angle * 3 + away * 34 - phase * 3 + z * 11);
                        const double veil = std::exp(-away * away / (wide * wide * 7)) * 0.32 * arms;
                        const double torn = 0.78 + 0.22 * swell(x * 5, y * 5, z * 4 - phase / tau * 4, phase);
                        const double ground = std::exp(-z * 14) * std::exp(-away * away * 30) * 0.5;
                        const double fade = std::min(1.0, z * 14) * std::min(1.0, (1 - z) * 7);
                        const double density = std::clamp((wall * 0.85 + veil) * torn * fade + ground, 0.0, 1.0);
                        samples[(k * side + j) * side + i] = static_cast<std::byte>(static_cast<std::uint8_t>(density * 255));
                    }
            }
        });
        v.frames.push_back(Buffer::own(std::move(samples)));
        if (progress) progress(static_cast<double>(t + 1) / instants);
    }
    return v;
}

Volume fractal(const std::function<void(double)>& progress) {
    constexpr std::size_t side = 224;
    Volume v;
    v.name = "Julia";
    v.source = "demo:fractal";
    v.format = "procedural";
    v.size = {side, side, side};
    v.sample = Sample::u8;
    v.facts = {{"made by", "VoxelKit, when opened"}, {"what", "the quaternion Julia set of c = (-0.2, 0.6, 0.2, 0.2), cut by w = 0"}};
    std::vector<std::byte> samples(v.frameBytes());
    std::atomic<std::size_t> done{0};
    inParallel(side, [&](std::size_t first, std::size_t last) {
        for (std::size_t k = first; k < last; ++k) {
            for (std::size_t j = 0; j < side; ++j)
                for (std::size_t i = 0; i < side; ++i) {
                    double a = (static_cast<double>(i) / (side - 1) - 0.5) * 2.9, b = (static_cast<double>(j) / (side - 1) - 0.5) * 2.9, c = (static_cast<double>(k) / (side - 1) - 0.5) * 2.9, d = 0;
                    double derivative = 1, norm = a * a + b * b + c * c;
                    int n = 0;
                    for (; n < 14 && norm < 16; ++n) {
                        derivative *= 2 * std::sqrt(norm);
                        const double na = a * a - b * b - c * c - d * d - 0.2, nb = 2 * a * b + 0.6, nc = 2 * a * c + 0.2, nd = 2 * a * d + 0.2;
                        a = na, b = nb, c = nc, d = nd;
                        norm = a * a + b * b + c * c + d * d;
                    }
                    // The distance to the set, as a density: full inside, fading over a few samples outside.
                    const double length_ = std::sqrt(norm), away = n < 14 ? 0.5 * length_ * std::log(length_) / derivative : 0.0;
                    const double level = n < 14 ? std::clamp(1.0 - away * 26.0, 0.0, 1.0) * 0.82 : 0.82 + 0.18 * std::clamp(1.0 - norm, 0.0, 1.0);
                    samples[(k * side + j) * side + i] = static_cast<std::byte>(static_cast<std::uint8_t>(level * 255));
                }
            if (progress && first == 0) progress(static_cast<double>(k + 1) / static_cast<double>(last));
        }
        done += last - first;
    });
    v.frames.push_back(Buffer::own(std::move(samples)));
    return v;
}
}  // namespace

const std::vector<Source>& sources() {
    static const std::vector<Source> all = build();
    return all;
}

std::filesystem::path cacheDirectory() {
    std::filesystem::path base;
    if (const char* local = std::getenv("LOCALAPPDATA")) base = std::filesystem::path(local) / "VoxelKit" / "data";
    else if (const char* cache = std::getenv("XDG_CACHE_HOME")) base = std::filesystem::path(cache) / "voxelkit";
    else if (const char* home = std::getenv("HOME")) base = std::filesystem::path(home) / ".cache" / "voxelkit";
    else base = std::filesystem::temp_directory_path() / "voxelkit";
    std::error_code error;
    std::filesystem::create_directories(base, error);
    return base;
}

std::filesystem::path outputDirectory() {
    std::filesystem::path base;
    if (const char* profile = std::getenv("USERPROFILE")) base = std::filesystem::path(profile) / "Documents" / "VoxelKit";
    else if (const char* home = std::getenv("HOME")) base = std::filesystem::path(home) / "VoxelKit";
    else base = std::filesystem::temp_directory_path() / "VoxelKit";
    std::error_code error;
    std::filesystem::create_directories(base, error);
    return base;
}

Result<Volume> makeDemo(std::string_view id, const std::function<void(double)>& progress) {
    if (id == "demo:vortex") return vortex(progress);
    if (id == "demo:fractal") return fractal(progress);
    return fail("{} is not a volume this program makes", id);
}

}  // namespace voxelkit::viewer

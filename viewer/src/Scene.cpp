module;
#include "Backend.hpp"
module voxelkit.viewer;

import std;
import voxelkit;
import :engine;
import :data;
import :grid;
import :scene;

// What is shown and how a person moves through it: one thread draws and owns all of it, everything else posts to it.
namespace voxelkit::viewer {

namespace {
using Clock = std::chrono::steady_clock;
constexpr double tanHalf = 0.2679491924;  // of half the angle of view of the volume in space: 15 degrees
constexpr std::uint32_t mostGathered = 10;

float f(double v) { return static_cast<float>(v); }
Vec4f v4(const Vec3& v, double w = 0) { return {f(v.x), f(v.y), f(v.z), f(w)}; }
struct Vec2 {
    double x{0}, y{0};
};
struct Rect {
    double x{0}, y{0}, w{0}, h{0};
    [[nodiscard]] bool holds(double px, double py) const { return w > 2 && h > 2 && px >= x && py >= y && px < x + w && py < y + h; }
    bool operator==(const Rect&) const = default;
};

// The colours that name the views, the same as in the page: the volume, then the three cuts.
constexpr std::array<std::array<double, 3>, 4> tints{{{0.36, 0.80, 1.00}, {1.00, 0.45, 0.40}, {0.40, 0.92, 0.58}, {0.52, 0.62, 1.00}}};
constexpr std::array<std::array<double, 3>, 6> inks{{{1.00, 0.80, 0.25}, {0.35, 0.90, 1.00}, {1.00, 0.45, 0.62}, {0.60, 1.00, 0.50}, {0.78, 0.62, 1.00}, {1.00, 1.00, 1.00}}};

/// An annotation, in the space of the volume.
struct Note {
    double id{0};
    int kind{0};  ///< 0 a mark, 1 a distance, 2 a note, 3 an ellipse (centre, end of each half axis), 4 an outline
    int colour{0};
    std::string text;
    std::vector<Vec3> points;
    Vec3 right{1, 0, 0}, down{0, 1, 0};  ///< The plane it was drawn on.
    double value{0}, mean{0}, lowest{0}, highest{0}, deviation{0}, samples{0};
    std::vector<float> curve;
    std::uint64_t asked{0};  ///< The measure that is awaited.
};

struct Loaded {
    std::shared_ptr<const Volume> volume;
    Statistics statistics;
    double from{0}, to{1};  ///< Stored values at the two ends of what the card holds.
    double reducedBy{1};
    std::vector<std::string> datasets;
    std::string credit, uri;
    Vec3 spacing;  ///< Forced by the catalogue; zero: what the file says.
    std::string unit;
};

std::string stamp() {
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    return std::format("{:%Y%m%d-%H%M%S}", now);
}
std::string safeName(std::string_view name) {
    std::string out;
    for (const char c : name) out += (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') ? c : '-';
    return out.empty() ? "volume" : out.substr(0, 60);
}
std::string inQuotes(std::string_view text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\', out += c;
        else if (c == '\n') out += "\\n";
        else if (static_cast<unsigned char>(c) < 0x20) out += ' ';
        else out += c;
    }
    return out + '"';
}

class Scene final : public Backend {
   public:
    explicit Scene(std::string& why) {
        why = engine.start();
        if (!why.empty()) return;
        engine.setPalettes(makePalettes(), paletteRows);
        measurer = std::jthread([this](const std::stop_token& stop) { measureLoop(stop); });
    }
    ~Scene() override {
        ++generation;
        if (loader.joinable()) loader.join();
        retired.clear();
        measurer.request_stop();
        wake.notify_all();
    }

    [[nodiscard]] std::string deviceName() const override { return engine.deviceName(); }
    void releaseWindow() override { engine.releaseWindow(); }
    [[nodiscard]] std::vector<SharedFormat> sharedFormats(const std::vector<SharedFormat>& accepted, std::string& why) override { return engine.sharedFormats(accepted, why); }
    [[nodiscard]] bool shareProbe(const SharedFormat& format, SharedProbe& probe, std::string& why) override { return engine.shareProbe(format, probe, why); }

    // ---- from any thread

    void input(const PointerInput& event) override {
        const std::scoped_lock lock{guard};
        if (event.kind == PointerInput::Kind::move && !inputs.empty() && inputs.back().kind == PointerInput::Kind::move && inputs.back().buttons == event.buttons) inputs.back() = event;
        else inputs.push_back(event);
    }
    void modifiers(int down) override { keys = down; }
    void set(const ViewSettings& next) override {
        post([this, next] {
            const auto was = settings_;
            settings_ = next;
            settings_.palette = std::clamp(next.palette, 0, static_cast<int>(paletteRows) - 1);
            settings_.slicePalette = std::clamp(next.slicePalette, 0, static_cast<int>(paletteRows) - 1);
            if (settings_.high <= settings_.low) settings_.high = settings_.low + 1e-4;
            mirror();
            const bool cuts = was.low != next.low || was.high != next.high || was.gamma != next.gamma || was.slicePalette != next.slicePalette;
            for (std::size_t i = 0; i < 3; ++i) stale[i + 1] = stale[i + 1] || cuts || thickness(i, was) != thickness(i, next) || mode(i, was) != mode(i, next);
            stale[0] = true;
        });
    }
    [[nodiscard]] ViewSettings settings() const override {
        const std::scoped_lock lock{guard};
        return mirrored;
    }
    void setPanels(std::vector<PagePanel> next) override {
        post([this, next = std::move(next)]() mutable {
            panels = std::move(next);
            glassMoved = true;
        });
    }
    void setViews(std::vector<PageView> next) override {
        post([this, next = std::move(next)]() mutable { pageViews = std::move(next); });
    }
    void open(const std::string& uri, const std::string& dataset, const std::string& rawSize, const std::string& rawType) override { load(uri, dataset, rawSize, rawType); }
    void fetch(const std::string& id) override { load(id, "", "", ""); }
    void home() override {
        ++generation;
        post([this] { drop(); });
    }
    void viewpoint(const std::string& which) override {
        post([this, name = which] {
            if (!volume) return;
            if (name == "fit" || name == "reset") {
                for (auto& wanted : fitWanted) wanted = true;
                if (name == "reset") glideTo(homeCamera(), homeFrame(), grid.extent * 0.5, 0.7, true);
                else glideTo(homeCamera(), cutFrame, centre, 0.5, true);
                return;
            }
            // Along one of the axes of the cuts: what a radiologist calls axial, coronal and sagittal.
            auto [right, down, forward] = name == "top" ? axesOf(1) : name == "side" ? axesOf(3) : axesOf(2);
            if (name == "top") down = -down, forward = -forward;  // from above, not from below
            glideTo(Quat::fromAxes(right, down, forward), cutFrame, centre, 0.6, true);
        });
    }
    void preset(const std::string& which) override {
        post([this, name = which] {
            auto next = settings_;
            const double slab = length(grid.extent) * 0.12;
            if (name == "scanner") next.thicknessA = next.thicknessB = next.thicknessC = 0, next.modeA = next.modeB = next.modeC = 0, next.slicePalette = 0;
            else if (name == "angio") next.thicknessA = next.thicknessB = next.thicknessC = slab, next.modeA = next.modeB = next.modeC = 1, next.slicePalette = 0, next.render = 1, next.palette = 3;
            else if (name == "volume") next.render = 0, next.clip = 0;
            else if (name == "surface") next.render = 2, next.clip = 0;
            settings_ = next;
            mirror();
            for (auto& s : stale) s = true;
            settingsChanged = true;
        });
    }
    void tool(int chosen) override {
        post([this, chosen] {
            tool_ = std::clamp(chosen, 0, 7);
            draft.reset();
            restroke = true;
        });
    }
    void probe(bool on) override {
        post([this, on] {
            probing = on;
            near = {};
            restroke = true;
            for (auto& s : stale) s = true;
        });
    }
    [[nodiscard]] std::vector<ColormapEntry> colormaps() const override {
        std::vector<ColormapEntry> out;
        for (auto& [name, gradient] : viewer::colormaps()) out.push_back({name, gradient});
        return out;
    }
    void play(bool on) override {
        post([this, on] { playing = on && volume && volume->instants() > 1; });
    }
    void seek(double wanted) override {
        post([this, wanted] {
            if (volume) instant = std::clamp(wanted, 0.0, static_cast<double>(volume->instants() - 1));
        });
    }
    void rate(double perSecond) override {
        post([this, perSecond] { rate_ = std::clamp(perSecond, 0.25, 120.0); });
    }
    void removeAnnotation(double id) override {
        post([this, id] {
            std::erase_if(notes, [&](const Note& n) { return id == 0 || n.id == id; });
            if (id == 0 || selected == id) selected = 0;
            restroke = true;
            tellNotes();
        });
    }
    void editAnnotation(double id, const std::string& text, int colour) override {
        post([this, id, text, colour] {
            for (auto& n : notes)
                if (n.id == id) n.text = text.substr(0, 200), n.colour = std::clamp(colour, 0, static_cast<int>(inks.size()) - 1);
            restroke = true;
            tellNotes();
        });
    }
    void focusAnnotation(double id) override {
        post([this, id] {
            for (const auto& n : notes)
                if (n.id == id && !n.points.empty()) {
                    selected = id;
                    glideTo(camera, cutFrame, n.points[0], 0.5, false);
                }
        });
    }
    [[nodiscard]] std::string exportAnnotations() override {
        const auto path = (outputDirectory() / std::format("{}-annotations-{}.json", safeName(name()), stamp())).string();
        post([this, path] { writeNotes(path); });
        return path;
    }
    [[nodiscard]] std::string takePicture() override {
        const auto path = (outputDirectory() / std::format("{}-{}.png", safeName(name()), stamp())).string();
        post([this, path] { picture = path; });
        return path;
    }
    [[nodiscard]] std::vector<CatalogueEntry> catalogue() const override {
        std::vector<CatalogueEntry> out;
        const auto cache = cacheDirectory();
        std::error_code error;
        for (const auto& s : sources())
            out.push_back({s.id, s.title, s.place, s.description, s.format, s.licence, s.credit, s.kind, s.modality, s.megabytes, s.instants, s.url.empty() || std::filesystem::exists(cache / s.file, error), s.tags});
        return out;
    }
    [[nodiscard]] std::vector<FileEntry> listFiles(const std::string& directory, std::string& absolute) const override {
        std::vector<FileEntry> out;
        std::error_code error;
        if (directory == "drives") {
            absolute = "drives";
            for (char letter = 'A'; letter <= 'Z'; ++letter) {
                const std::string root = std::string(1, letter) + ":\\";
                if (std::filesystem::exists(root, error)) out.push_back({root, root, true, false, 0});
            }
            return out;
        }
        std::filesystem::path where = directory;
        if (directory.empty()) {
            const char* own = std::getenv("USERPROFILE");
            if (!own) own = std::getenv("HOME");
            where = own ? std::filesystem::path(own) : std::filesystem::current_path(error);
        }
        where = std::filesystem::weakly_canonical(where, error);
        absolute = where.string();
        if (where.has_parent_path() && where.parent_path() != where) out.push_back({"..", where.parent_path().string(), true, false, 0});
        else if (where.has_root_name()) out.push_back({"..", "drives", true, false, 0});
        std::vector<FileEntry> found;
        for (std::filesystem::directory_iterator it(where, std::filesystem::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error)) {
            const auto& entry = *it;
            const auto file = entry.path().filename().string();
            if (file.empty() || file.starts_with('.') || file.starts_with('$')) continue;
            std::error_code ignored;
            const bool folder = entry.is_directory(ignored);
            if (!folder && !looksReadable(entry.path())) continue;
            found.push_back({file, entry.path().string(), folder, !folder, folder ? 0.0 : static_cast<double>(entry.file_size(ignored))});
            if (found.size() >= 2000) break;
        }
        std::ranges::sort(found, [](const FileEntry& a, const FileEntry& b) { return a.directory != b.directory ? a.directory : a.name < b.name; });
        std::ranges::move(found, std::back_inserter(out));
        return out;
    }
    [[nodiscard]] bool settled() const override { return quiet.load(); }

    // ---- the thread that draws

    [[nodiscard]] bool frame(std::uint32_t width, std::uint32_t height, double pixelRatio, const Present& present) override {
        const auto now = Clock::now();
        const double elapsed = std::min(std::chrono::duration<double>(now - before).count(), 0.25);
        before = now;
        seconds += elapsed;
        ratio = pixelRatio > 0 ? pixelRatio : 1.0;

        std::vector<std::function<void()>> commands;
        std::vector<PointerInput> events;
        std::optional<Loaded> arrived;
        {
            const std::scoped_lock lock{guard};
            commands.swap(posted);
            events.swap(inputs);
            arrived.swap(pending);
        }
        for (const auto& command : commands) command();
        if (arrived) adopt(std::move(*arrived));
        if (width != lastWidth || height != lastHeight) {
            lastWidth = width;
            lastHeight = height;
            for (auto& s : stale) s = true;
            glassMoved = true;
        }
        place();
        for (const auto& event : events) handle(event);
        animate(elapsed);
        const bool drawn = volume ? draw(width, height, present) : drawEmpty(width, height, present);
        tell(width, height, drawn);
        quiet = !drawn && !loading;
        return drawn;
    }

   private:
    // ---- threads

    void post(std::function<void()> command) {
        const std::scoped_lock lock{guard};
        posted.push_back(std::move(command));
    }
    void mirror() {
        const std::scoped_lock lock{guard};
        mirrored = settings_;
    }
    [[nodiscard]] std::string name() const {
        const std::scoped_lock lock{guard};
        return shownName;
    }

    void load(const std::string& uri, const std::string& dataset, const std::string& rawSize, const std::string& rawType) {
        const std::scoped_lock one{loadGuard};
        const auto mine = ++generation;
        if (loader.joinable()) retired.push_back(std::move(loader));  // it sees that it is no longer wanted and ends by itself
        loading = true;
        loader = std::jthread([this, mine, uri, dataset, rawSize, rawType] {
            const auto current = [&] { return generation.load() == mine; };
            const auto progress = [&](std::string_view stage, double part) {
                if (current() && onProgress) onProgress(std::string(stage), part);
            };
            const auto failed = [&](const std::string& message) {
                if (!current()) return;
                loading = false;
                if (onError) onError(message);
            };
            Loaded loaded;
            loaded.uri = uri;
            Result<Volume> read = fail("nothing to open");
            std::filesystem::path path = uri;
            const auto known = std::ranges::find_if(sources(), [&](const Source& s) { return s.id == uri; });
            if (known != sources().end()) {
                loaded.credit = known->credit;
                loaded.spacing = known->spacing;
                loaded.unit = known->unit;
                if (known->url.empty()) {
                    progress("compute", 0);
                    read = makeDemo(uri, [&](double part) { progress("compute", part); });
                } else {
                    path = cacheDirectory() / known->file;
                    std::error_code error;
                    if (!std::filesystem::exists(path, error)) {
                        progress("fetch", 0);
                        const auto fetched = download(known->url, path, [&](double part) {
                            progress("fetch", part);
                            return current();
                        });
                        if (!fetched) return failed(fetched.error());
                    }
                }
            }
            if (known == sources().end() || !known->url.empty()) {
                progress("read", 0);
                OpenOptions options;
                options.dataset = dataset;
                options.rawSize = rawSize;
                options.rawType = rawType;
                options.progress = [&](std::string_view stage, double part) { progress(stage, part); };
                read = voxelkit::open(path, options);
                if (read && known != sources().end()) read->name = known->title;
                if (const auto inside = contents(path); inside && inside->size() > 1)
                    for (const auto& entry : *inside) loaded.datasets.push_back(entry.dataset);
            }
            if (!read) return failed(read.error());
            if (!current()) return;
            // What the card cannot hold whole is shown as the mean of its neighbours.
            const std::uint64_t room = std::clamp<std::uint64_t>(engine.memory() / 4, std::uint64_t{192} << 20, std::uint64_t{1} << 30);
            std::array<std::size_t, 3> by{1, 1, 1};
            const auto side = [&](std::size_t a) { return (read->size[a] + by[a] - 1) / by[a]; };
            const auto bytes = [&] { return static_cast<std::uint64_t>(side(0)) * side(1) * side(2) * (read->sample == Sample::u8 ? 1 : 2) * (read->instants() > 1 ? 2 : 1); };
            while (bytes() > room || side(0) > engine.largestSide() || side(1) > engine.largestSide() || side(2) > engine.largestSide()) by = {by[0] + 1, by[0] + 1, by[0] + 1};
            if (by != std::array<std::size_t, 3>{1, 1, 1}) {
                progress("reduce", 0);
                *read = reduce(*read, by, [&](double part) { progress("reduce", part); });
                loaded.reducedBy = static_cast<double>(by[0] * by[1] * by[2]);
            }
            if (!current()) return;
            progress("measure", 0);
            loaded.statistics = measure(*read);
            const auto total = static_cast<std::uint64_t>(read->frameBytes()) * read->instants();
            if (total <= (std::uint64_t{3} << 30)) {
                const auto [lowest, highest] = exactRange(*read);
                loaded.from = lowest;
                loaded.to = highest;
            } else {
                loaded.from = loaded.statistics.lowest;
                loaded.to = loaded.statistics.highest;
            }
            loaded.volume = std::make_shared<const Volume>(std::move(*read));
            if (!current()) return;
            const std::scoped_lock lock{guard};
            pending = std::move(loaded);
        });
    }

    // ---- the volume

    void drop() {
        volume.reset();
        notes.clear();
        draft.reset();
        selected = 0;
        playing = false;
        instant = 0;
        held = {-1, -1};
        static_cast<void>(engine.setVolume({0, 0, 0}, false, false));
        for (auto& s : stale) s = true;
        tellNotes();
        {
            const std::scoped_lock lock{guard};
            shownName.clear();
        }
        loading = false;
    }

    void adopt(Loaded loaded) {
        volume = loaded.volume;
        if (loaded.spacing.x > 0) {
            auto described = std::make_shared<Volume>(*volume);  // only its description is copied: the samples are shared
            described->spacing = loaded.spacing;
            if (!loaded.unit.empty()) described->unit = loaded.unit;
            volume = described;
        }
        grid = Grid::of(*volume);
        from = loaded.from;
        to = loaded.to;
        const bool whole = volume->sample != Sample::f32 && volume->sample != Sample::f64;
        direct = volume->sample == Sample::u8;
        sixteen = engine.sixteenBits() && !(whole && to - from <= 255.0);
        if (direct) from = 0, to = 255;
        if (whole && !sixteen && !direct) to = from + 255;  // one level of the card for each value: nothing is rounded
        const std::array<std::uint32_t, 3> size{static_cast<std::uint32_t>(volume->size[0]), static_cast<std::uint32_t>(volume->size[1]), static_cast<std::uint32_t>(volume->size[2])};
        if (const auto made = engine.setVolume(size, sixteen, volume->instants() > 1); !made) {
            const auto why = made.error();
            drop();
            if (onError) onError(why);
            return;
        }
        held = {-1, -1};
        instant = 0;
        playing = volume->instants() > 1;
        // At its own pace when that shows the whole sequence in twenty seconds or less, and never faster than the eye follows.
        const double least = std::max(2.0, static_cast<double>(volume->instants()) / 20.0);
        rate_ = std::clamp(volume->frameSeconds > 0 ? 1.0 / volume->frameSeconds : 12.0, least, std::max(least, 30.0));
        notes.clear();
        draft.reset();
        selected = 0;

        // Where to look from, and how: a sequence of flow is best seen as its brightest, anatomy as a density.
        auto next = ViewSettings{};
        const auto& st = loaded.statistics;
        const double span = std::max(to - from, 1e-300);
        next.low = std::clamp((st.low - from) / span, 0.0, 0.98);
        next.high = std::clamp((st.high - from) / span, next.low + 0.01, 1.0);
        const bool flow = volume->instants() > 1 && volume->geometry == Geometry::sector;
        next.render = flow ? 1 : 0;
        next.palette = flow ? 3 : volume->format == "procedural" && volume->instants() > 1 ? 8 : 2;  // Hot, Plasma, Bone
        if (volume->source == "demo:fractal") next.render = 2, next.surface = 0.5, next.low = 0, next.high = 1;
        if (volume->source == "demo:vortex") next.low = 0.02, next.high = 0.9, next.density = 1.6;
        // A volume that is full of matter shows nothing but its box: it opens on the first cut, to be looked into.
        double shown = 0, all = 0;
        for (std::size_t bar = 0; bar < 256; ++bar) {
            const double value = st.lowest + (static_cast<double>(bar) + 0.5) / 256 * (st.highest - st.lowest);
            all += static_cast<double>(st.histogram[bar]);
            if (value > st.low + 0.25 * (st.high - st.low)) shown += static_cast<double>(st.histogram[bar]);
        }
        if (next.render == 0 && volume->format != "procedural" && shown > 0.3 * all) next.clip = 1;
        settings_ = next;
        mirror();
        cutFrame = homeFrame();
        centre = grid.extent * 0.5;
        camera = homeCamera() * Quat::about({0, 1, 0}, 0.9);
        distance = homeDistance() * 1.9;
        target = grid.extent * 0.5;
        glide = {};
        glideTo(homeCamera(), cutFrame, centre, 1.6, true);
        for (auto& wanted : fitWanted) wanted = true;
        for (auto& s : stale) s = true;
        fluid = 0.7;

        VolumeSummary summary;
        summary.name = volume->name;
        summary.format = volume->format;
        summary.source = loaded.uri;
        summary.unit = grid.unit;
        summary.sample = std::string(nameOf(volume->sample));
        summary.credit = loaded.credit;
        summary.sizeX = static_cast<double>(volume->size[0]);
        summary.sizeY = static_cast<double>(volume->size[1]);
        summary.sizeZ = static_cast<double>(volume->size[2]);
        summary.instants = static_cast<double>(volume->instants());
        summary.spacingX = volume->spacing.x;
        summary.spacingY = volume->spacing.y;
        summary.spacingZ = volume->spacing.z;
        summary.extentX = grid.extent.x;
        summary.extentY = grid.extent.y;
        summary.extentZ = grid.extent.z;
        summary.frameSeconds = volume->frameSeconds;
        summary.lowest = from * volume->slope + volume->intercept;
        summary.highest = to * volume->slope + volume->intercept;
        summary.bytes = static_cast<double>(volume->frameBytes()) * summary.instants;
        summary.reducedBy = loaded.reducedBy;
        summary.sector = grid.sector.on;
        // The histogram, from the range of the statistics to that of the card.
        summary.histogram.assign(256, 0.0F);
        for (std::size_t bar = 0; bar < 256; ++bar) {
            const double value = st.lowest + (static_cast<double>(bar) + 0.5) / 256 * (st.highest - st.lowest);
            const auto slot = static_cast<std::ptrdiff_t>((value - from) / span * 256);
            if (slot >= 0 && slot < 256) summary.histogram[static_cast<std::size_t>(slot)] = std::max(summary.histogram[static_cast<std::size_t>(slot)], st.histogram[bar]);
        }
        summary.facts = volume->facts;
        summary.datasets = loaded.datasets;
        {
            const std::scoped_lock lock{guard};
            shownName = volume->name;
        }
        loading = false;
        if (onVolume) onVolume(summary);
        tellNotes();
        settingsChanged = true;
    }

    /// Puts the instants around `instant` on the card. Returns the weight of the second texture.
    double showInstant() {
        const auto count = volume->instants();
        const auto first = static_cast<int>(std::min(static_cast<std::size_t>(instant), count - 1));
        const double part = instant - first;
        const bool blend = settings_.smooth && count > 1 && part > 1e-3;
        const int second = blend ? static_cast<int>((static_cast<std::size_t>(first) + 1) % count) : -1;
        const auto put = [&](int slot, int which) {
            const auto t = static_cast<std::size_t>(which);
            const auto done = direct ? engine.upload(slot, volume->frames[t].bytes) : engine.upload(slot, texels(*volume, t, sixteen, from, to));
            if (!done && onError) onError(done.error());
            held[static_cast<std::size_t>(slot)] = which;
        };
        // Going forward, the second texture already holds the instant that becomes the first: they exchange their roles.
        int a = held[0] == first ? 0 : held[1] == first ? 1 : -1;
        if (a < 0) {
            a = (second >= 0 && held[0] == second) ? 1 : 0;
            if (count == 1) a = 0;
            put(a, first);
        }
        if (second < 0) {
            swapped = a == 1;
            return 0;
        }
        const int b = 1 - a;
        if (held[static_cast<std::size_t>(b)] != second) put(b, second);
        swapped = a == 1;
        return part;
    }

    // ---- geometry

    [[nodiscard]] double thickness(std::size_t cut, const ViewSettings& s) const { return cut == 0 ? s.thicknessA : cut == 1 ? s.thicknessB : s.thicknessC; }
    [[nodiscard]] int mode(std::size_t cut, const ViewSettings& s) const { return cut == 0 ? s.modeA : cut == 1 ? s.modeB : s.modeC; }
    void setThickness(std::size_t cut, double value) {
        value = std::clamp(value, 0.0, length(grid.extent));
        (cut == 0 ? settings_.thicknessA : cut == 1 ? settings_.thicknessB : settings_.thicknessC) = value < grid.grain * 0.75 ? 0.0 : value;
        mirror();
        settingsChanged = true;
        stale[cut + 1] = stale[0] = true;
    }

    /// Right, down and forward of a view: 0 the volume in space, 1 to 3 the cuts.
    [[nodiscard]] std::array<Vec3, 3> axesOf(std::size_t view) const {
        if (view == 0) return {camera.rotate({1, 0, 0}), camera.rotate({0, 1, 0}), camera.rotate({0, 0, 1})};
        const Vec3 x = cutFrame.rotate({1, 0, 0}), y = cutFrame.rotate({0, 1, 0}), z = cutFrame.rotate({0, 0, 1});
        if (view == 1) return {x, y, z};
        if (view == 2) return {x, -z, y};
        return {y, -z, -x};
    }
    /// How far the eye is: farther in a view taller than wide, so that the volume fits across it too.
    [[nodiscard]] double reach() const { return distance * std::max(1.0, rects[0].h / std::max(rects[0].w, 1.0)); }
    [[nodiscard]] Vec3 originOf(std::size_t view) const {
        const auto [right, down, forward] = axesOf(view);
        if (view == 0) return target - forward * reach();
        return centre + right * pan[view - 1].x + down * pan[view - 1].y;
    }
    /// Where a point of the volume is in a view, in pixels of the window; nothing behind the eye.
    [[nodiscard]] std::optional<Vec2> project(std::size_t view, const Vec3& world) const {
        const auto [right, down, forward] = axesOf(view);
        const Vec3 away = world - originOf(view);
        const auto& r = rects[view];
        if (view > 0) return Vec2{r.x + r.w / 2 + dot(away, right) / scale[view - 1], r.y + r.h / 2 + dot(away, down) / scale[view - 1]};
        const double deep = dot(away, forward);
        if (deep < reach() * 1e-3) return std::nullopt;
        return Vec2{r.x + r.w / 2 * (1 + dot(away, right) / (deep * tanHalf * r.w / r.h)), r.y + r.h / 2 * (1 + dot(away, down) / (deep * tanHalf))};
    }
    /// The point of a cut under a pixel.
    [[nodiscard]] Vec3 onCut(std::size_t view, double px, double py) const {
        const auto [right, down, forward] = axesOf(view);
        const auto& r = rects[view];
        return originOf(view) + right * ((px - r.x - r.w / 2) * scale[view - 1]) + down * ((py - r.y - r.h / 2) * scale[view - 1]);
    }
    [[nodiscard]] Vec3 rayAt(double px, double py) const {
        const auto [right, down, forward] = axesOf(0);
        const auto& r = rects[0];
        const double u = (px - r.x) / r.w * 2 - 1, v = (py - r.y) / r.h * 2 - 1;
        return normalize(forward + right * (u * tanHalf * r.w / r.h) + down * (v * tanHalf));
    }
    [[nodiscard]] double stored(const Vec3& world) const { return valueAt(*volume, grid, world, static_cast<std::size_t>(instant + 0.5) % volume->instants()).value_or(from); }
    [[nodiscard]] double windowed(const Vec3& world) const {
        const double level = (stored(world) - from) / std::max(to - from, 1e-300);
        return std::clamp((level - settings_.low) / std::max(settings_.high - settings_.low, 1e-6), 0.0, 1.0);
    }
    /// What a ray of the volume in space meets first: the brightest sample, or the first that shows.
    [[nodiscard]] std::optional<Vec3> pick(double px, double py) const {
        const Vec3 eye = originOf(0), ray = rayAt(px, py);
        double enter = 0, leave = 1e300;
        for (std::size_t a = 0; a < 3; ++a) {
            const double along = ray[a];
            if (std::abs(along) < 1e-12) {
                if (eye[a] < 0 || eye[a] > grid.extent[a]) return std::nullopt;
                continue;
            }
            const double one = -eye[a] / along, two = (grid.extent[a] - eye[a]) / along;
            enter = std::max(enter, std::min(one, two));
            leave = std::min(leave, std::max(one, two));
        }
        if (leave <= enter) return std::nullopt;
        const double pace = std::max(grid.grain, (leave - enter) / 600);
        const double wanted = settings_.render == 2 ? settings_.surface : 0.25;
        double best = 0.03;
        std::optional<Vec3> found;
        for (double t = enter + pace / 2; t < leave; t += pace) {
            const Vec3 at = eye + ray * t;
            const double level = windowed(at);
            if (settings_.render == 1) {
                if (level > best) best = level, found = at;
            } else if (level >= wanted)
                return at;
        }
        return found;
    }

    [[nodiscard]] Quat homeFrame() const {
        const Vec3 z = grid.up;
        const Vec3 x = std::abs(z.x) > 0.5 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
        return Quat::fromAxes(x, cross(z, x), z);
    }
    [[nodiscard]] Quat homeCamera() const {
        // From the front, a little above and to the side: the top of the volume at the top of the screen.
        const Vec3 up = grid.up, side = std::abs(up.x) > 0.5 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
        const Vec3 front = cross(side, up);
        const Vec3 forward = normalize(front * -1.0 + up * -0.42 + side * -0.55);
        const Vec3 right = normalize(cross(forward, up));
        return Quat::fromAxes(right, cross(forward, right), forward);
    }
    [[nodiscard]] double homeDistance() const { return length(grid.extent) * 0.5 / std::sin(std::atan(tanHalf)) * 0.98; }

    /// Goes smoothly to another view. home: the eye also returns to where the whole volume is seen.
    void glideTo(const Quat& toCamera, const Quat& toFrame, const Vec3& toCentre, double during, bool home_) {
        glide = {.active = true, .at = 0, .during = during, .camera = camera, .cameraTo = toCamera, .frame = cutFrame, .frameTo = toFrame, .centre = centre, .centreTo = toCentre, .distance = distance,
                 .distanceTo = home_ ? homeDistance() : distance, .target = target, .targetTo = home_ ? grid.extent * 0.5 : target};
    }
    /// Moves the point the three cuts share; the images stay where they are, the crosshairs move.
    void moveCentre(const Vec3& by) {
        Vec3 next = centre + by;
        next = {std::clamp(next.x, 0.0, grid.extent.x), std::clamp(next.y, 0.0, grid.extent.y), std::clamp(next.z, 0.0, grid.extent.z)};
        const Vec3 moved = next - centre;
        for (std::size_t view = 1; view <= 3; ++view) {
            const auto [right, down, forward] = axesOf(view);
            pan[view - 1].x -= dot(moved, right);
            pan[view - 1].y -= dot(moved, down);
            if (std::abs(dot(moved, forward)) > 1e-12) stale[view] = true;
        }
        centre = next;
        stale[0] = true;
        restroke = true;
    }
    void turnFrame(const Vec3& axis, double angle) {
        cutFrame = (Quat::about(axis, angle) * cutFrame).normalized();
        for (auto& s : stale) s = true;
    }

    // ---- where the page wants the views

    void place() {
        std::array<Rect, 4> next{};
        for (const auto& v : pageViews) {
            const auto kind = static_cast<std::size_t>(std::clamp(v.kind, 0.0F, 3.0F));
            const auto pixels = [&](float units) { return static_cast<double>(units) * ratio; };
            next[kind] = {std::round(pixels(v.x)), std::round(pixels(v.y)), std::round(pixels(v.width)), std::round(pixels(v.height))};
            radii[kind] = pixels(v.radius);
        }
        for (std::size_t view = 0; view < 4; ++view) {
            if (next[view] == rects[view]) continue;
            const bool resized = next[view].w != rects[view].w || next[view].h != rects[view].h;
            rects[view] = next[view];
            if (resized) stale[view] = true;
            recompose = true;
        }
        if (!volume) return;
        for (std::size_t cut = 0; cut < 3; ++cut) {
            const auto& r = rects[cut + 1];
            if (!fitWanted[cut] || r.w < 8 || r.h < 8) continue;
            const auto [right, down, forward] = axesOf(cut + 1);
            const auto reach = [&](const Vec3& along) { return std::abs(along.x) * grid.extent.x + std::abs(along.y) * grid.extent.y + std::abs(along.z) * grid.extent.z; };
            scale[cut] = std::max(reach(right) / r.w, reach(down) / r.h) * 1.06;
            const Vec3 offset = grid.extent * 0.5 - centre;
            pan[cut] = {dot(offset, right), dot(offset, down)};
            fitWanted[cut] = false;
            stale[cut + 1] = true;
        }
    }
    [[nodiscard]] int viewAt(double px, double py) const {
        for (std::size_t view = 0; view < 4; ++view)
            if (rects[view].holds(px, py)) return static_cast<int>(view);
        return -1;
    }

    // ---- gestures

    enum class Drag { none, orbit, move, window, panCut, centreCut, turnCut, turnInSpace, draw, handle, probeMove, probeTilt, probeTwist };

    void handle(const PointerInput& e) {
        using Kind = PointerInput::Kind;
        if (!volume) return;
        const int over = viewAt(e.x, e.y);
        switch (e.kind) {
            case Kind::down: press(e, over); break;
            case Kind::move:
                if (drag != Drag::none && e.buttons) pull(e);
                else {
                    if (drag != Drag::none) release(e);
                    hover(e, over);
                }
                break;
            case Kind::up:
            case Kind::cancel: release(e); break;
            case Kind::leave:
                hoverView = -1;
                near = {};
                restroke = true;
                break;
            case Kind::wheel: wheel(e, over); break;
            case Kind::pinch:
                if (over == 0) zoomSpace(-e.dx * 900);
                else if (over > 0) zoomCut(static_cast<std::size_t>(over), e.x, e.y, std::exp(-e.dx));
                break;
            default: break;
        }
    }

    /// What of the crosshair of a cut is under the pointer: 1 its centre, 2 one of its lines.
    [[nodiscard]] int crossUnder(std::size_t view, double px, double py) const {
        const auto at = project(view, centre);
        if (!at) return 0;
        const double dx = std::abs(px - at->x), dy = std::abs(py - at->y), reach = 9 * ratio;
        if (dx < reach * 1.6 && dy < reach * 1.6) return 1;
        return dx < reach || dy < reach ? 2 : 0;
    }
    /// How far from the centre of the cut its handles are, in space.
    [[nodiscard]] double handleReach() const { return length(grid.extent) * 0.2; }
    [[nodiscard]] Vec3 tiltHandle() const { return centre + cutFrame.rotate({0, 0, 1}) * (handleSide * handleReach()); }
    [[nodiscard]] Vec3 twistHandle() const { return centre + cutFrame.rotate({1, 0, 0}) * (handleReach() * 1.15); }
    /// Which handle of the probe is under the pointer: 4 its centre, 5 the one that tilts it, 6 the one that turns it.
    [[nodiscard]] int probeUnder(double px, double py) const {
        const auto close = [&](const Vec3& world) {
            const auto at = project(0, world);
            return at && std::hypot(at->x - px, at->y - py) < 12 * ratio;
        };
        return close(tiltHandle()) ? 5 : close(twistHandle()) ? 6 : close(centre) ? 4 : 0;
    }
    /// The handle of an annotation under the pointer, in a view where it shows.
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> handleUnder(std::size_t view, double px, double py) const {
        for (std::size_t n = notes.size(); n-- > 0;) {
            if (!shows(notes[n], view)) continue;
            for (std::size_t p = 0; p < notes[n].points.size(); ++p)
                if (const auto at = project(view, notes[n].points[p]); at && std::hypot(at->x - px, at->y - py) < 10 * ratio) return std::pair{n, p};
        }
        return std::nullopt;
    }
    [[nodiscard]] bool shows(const Note& note, std::size_t view) const {
        if (note.points.empty() || rects[view].w < 4) return false;
        if (view == 0) return true;
        const auto [right, down, forward] = axesOf(view);
        const double reach = std::max(thickness(view - 1, settings_) / 2, grid.grain) + grid.grain * 0.5;
        const std::size_t tested = note.kind == 3 ? 1 : std::min<std::size_t>(note.points.size(), 2);
        for (std::size_t p = 0; p < tested; ++p)
            if (std::abs(dot(note.points[p] - centre, forward)) > reach) return false;
        return true;
    }

    void press(const PointerInput& e, int over) {
        if (over < 0) return;
        const auto view = static_cast<std::size_t>(over);
        dragView = view;
        last = start = {e.x, e.y};
        travelled = 0;
        const bool primary = (e.buttons & 1U) != 0, shift = (keys.load() & 1) != 0;
        glide.active = false;
        if (!primary) {
            drag = view == 0 ? Drag::move : (e.buttons & 2U) ? Drag::window : Drag::panCut;
            return;
        }
        if (tool_ == 1) {
            drag = Drag::window;
            return;
        }
        if (tool_ >= 2 && tool_ <= 6) {
            const auto at = view == 0 ? pick(e.x, e.y) : std::optional<Vec3>(onCut(view, e.x, e.y));
            if (!at || (view == 0 && tool_ >= 5)) {
                drag = view == 0 ? Drag::orbit : Drag::none;
                return;
            }
            Note note;
            note.id = ++lastId;
            note.kind = tool_ == 2 ? 0 : tool_ == 3 ? 1 : tool_ == 4 ? 2 : tool_ == 5 ? 3 : 4;
            note.colour = static_cast<int>(notes.size() % 5);
            const auto [right, down, forward] = axesOf(view);
            note.right = right;
            note.down = down;
            note.points = note.kind == 0 ? std::vector{*at} : note.kind == 3 ? std::vector{*at, *at, *at} : note.kind == 4 ? std::vector{*at} : std::vector{*at, *at};
            draft = std::move(note);
            drag = Drag::draw;
            restroke = true;
            return;
        }
        if (view == 0) {
            const int grabbed = probing && tool_ == 0 ? probeUnder(e.x, e.y) : 0;
            drag = grabbed == 4 ? Drag::probeMove : grabbed == 5 ? Drag::probeTilt : grabbed == 6 ? Drag::probeTwist : tool_ == 7 || shift ? Drag::turnInSpace : Drag::orbit;
            return;
        }
        if (const auto grabbed = handleUnder(view, e.x, e.y); grabbed && tool_ == 0) {
            grip = *grabbed;
            selected = notes[grip.first].id;
            drag = Drag::handle;
            restroke = true;
            return;
        }
        const int cross = tool_ == 7 ? 2 : probing ? 0 : crossUnder(view, e.x, e.y);
        drag = cross == 1 ? Drag::centreCut : cross == 2 ? Drag::turnCut : Drag::panCut;
    }

    void pull(const PointerInput& e) {
        const double dx = e.x - last.x, dy = e.y - last.y;
        travelled += std::hypot(dx, dy);
        const auto view = dragView;
        const auto [right, down, forward] = axesOf(view);
        switch (drag) {
            case Drag::orbit: {
                const double turn = 0.0085 / ratio;
                camera = (camera * Quat::about({0, 1, 0}, dx * turn) * Quat::about({1, 0, 0}, -dy * turn)).normalized();
                stale[0] = true;
                break;
            }
            case Drag::move: {
                const double step = 2 * reach() * tanHalf / std::max(rects[0].h, 1.0);
                target = target - right * (dx * step) - down * (dy * step);
                stale[0] = true;
                break;
            }
            case Drag::turnInSpace: {
                const double turn = 0.0085 / ratio;
                turnFrame(down, dx * turn);
                turnFrame(right, -dy * turn);
                break;
            }
            case Drag::probeMove: {
                // The probe slides: the cut keeps its direction and follows the pointer, at the depth it is.
                const auto [camRight, camDown, camForward] = axesOf(0);
                const double step = 2 * dot(centre - originOf(0), camForward) * tanHalf / std::max(rects[0].h, 1.0);
                moveCentre(camRight * (dx * step) + camDown * (dy * step));
                for (auto& s : stale) s = true;
                break;
            }
            case Drag::probeTilt: {
                // The probe rocks: its handle follows the pointer over a sphere around the centre of the cut.
                const Vec3 eye = originOf(0), ray = rayAt(e.x, e.y), handle = cutFrame.rotate({0, 0, 1}) * handleSide;
                const double radius = handleReach(), along = dot(centre - eye, ray);
                const Vec3 nearest = eye + ray * along;  // of the ray, to the centre
                const double off = length(nearest - centre);
                const Vec3 onSphere = off < radius ? nearest - ray * std::sqrt(radius * radius - off * off) : centre + (nearest - centre) * (radius / off);
                const Vec3 wanted = normalize(onSphere - centre), axis = cross(handle, wanted);
                if (length(axis) > 1e-9) turnFrame(normalize(axis), std::atan2(length(axis), dot(handle, wanted)));
                break;
            }
            case Drag::probeTwist: {
                // The probe turns about its own axis.
                const auto pivot = project(0, centre);
                if (!pivot) break;
                const double was = std::atan2(last.y - pivot->y, last.x - pivot->x), is = std::atan2(e.y - pivot->y, e.x - pivot->x);
                const Vec3 normal = cutFrame.rotate({0, 0, 1});
                turnFrame(normal, std::remainder(is - was, 2 * std::numbers::pi) * (dot(normal, axesOf(0)[2]) > 0 ? 1.0 : -1.0));
                break;
            }
            case Drag::window: {
                // To the right the window widens, downwards it darkens: the habit of radiology.
                const double width = std::clamp((settings_.high - settings_.low) * std::exp(dx * 0.006 / ratio), 0.004, 2.0);
                const double level = std::clamp((settings_.high + settings_.low) / 2 + dy * 0.0016 / ratio * std::max(width, 0.05), -0.5, 1.5);
                settings_.low = level - width / 2;
                settings_.high = level + width / 2;
                mirror();
                settingsChanged = true;
                for (auto& s : stale) s = true;
                break;
            }
            case Drag::panCut:
                pan[view - 1].x -= dx * scale[view - 1];
                pan[view - 1].y -= dy * scale[view - 1];
                stale[view] = true;
                break;
            case Drag::centreCut: moveCentre(right * (dx * scale[view - 1]) + down * (dy * scale[view - 1])); break;
            case Drag::turnCut: {
                const auto pivot = project(view, centre);
                if (!pivot) break;
                const double was = std::atan2(last.y - pivot->y, last.x - pivot->x), is = std::atan2(e.y - pivot->y, e.x - pivot->x);
                turnFrame(forward, std::remainder(is - was, 2 * std::numbers::pi) * -1.0);
                break;
            }
            case Drag::draw: {
                if (!draft) break;
                const auto at = view == 0 ? pick(e.x, e.y) : std::optional<Vec3>(onCut(view, e.x, e.y));
                if (!at) break;
                auto& points = draft->points;
                if (draft->kind == 0) points[0] = *at;
                else if (draft->kind == 3) {
                    // The pointer drags a corner of the box that holds the ellipse; the press was the opposite one.
                    const Vec3 corner = onCut(view, start.x, start.y), across = *at - corner;
                    points[0] = corner + across * 0.5;
                    points[1] = points[0] + draft->right * (dot(across, draft->right) * 0.5);
                    points[2] = points[0] + draft->down * (dot(across, draft->down) * 0.5);
                } else if (draft->kind == 4) {
                    if (const auto back = project(view, points.back()); back && std::hypot(back->x - e.x, back->y - e.y) > 3 * ratio && points.size() < 1500) points.push_back(*at);
                } else
                    points[1] = *at;
                restroke = true;
                break;
            }
            case Drag::handle: {
                if (grip.first >= notes.size()) break;
                auto& note = notes[grip.first];
                const Vec3 by = right * (dx * scale[view - 1]) + down * (dy * scale[view - 1]);
                if (note.kind == 4 || (note.kind == 3 && grip.second == 0))
                    for (auto& p : note.points) p += by;
                else note.points[grip.second] += by;
                describe(note);
                restroke = true;
                break;
            }
            default: break;
        }
        last = {e.x, e.y};
    }

    void release(const PointerInput& e) {
        const auto was = drag;
        drag = Drag::none;
        if (was == Drag::draw && draft) {
            auto note = std::move(*draft);
            draft.reset();
            const bool small = travelled < 5 * ratio;
            const bool kept = note.kind == 0 || (!small && (note.kind != 4 || note.points.size() >= 3));
            if (kept) {
                describe(note);
                selected = note.id;
                notes.push_back(std::move(note));
                ask(notes.back());
                tellNotes();
            }
            restroke = true;
        } else if (was == Drag::handle && grip.first < notes.size()) {
            ask(notes[grip.first]);
            tellNotes();
        } else if (was == Drag::orbit && probing && travelled < 4 * ratio && tool_ == 0) {
            // A click on what shows of the volume: the probe goes there.
            if (const auto hit = pick(e.x, e.y))
                glide = {.active = true, .at = 0, .during = 0.35, .camera = camera, .cameraTo = camera, .frame = cutFrame, .frameTo = cutFrame, .centre = centre, .centreTo = *hit, .distance = distance,
                         .distanceTo = distance, .target = target, .targetTo = target};
        } else if (was == Drag::panCut && travelled < 4 * ratio && dragView > 0 && tool_ == 0) {
            // A click without a drag: the three cuts meet there.
            const Vec3 wanted = onCut(dragView, e.x, e.y);
            glide = {.active = true, .at = 0, .during = 0.28, .camera = camera, .cameraTo = camera, .frame = cutFrame, .frameTo = cutFrame, .centre = centre, .centreTo = wanted, .distance = distance,
                     .distanceTo = distance, .target = target, .targetTo = target};
        }
    }

    void hover(const PointerInput& e, int over) {
        const int before_ = near.what;
        const double beforeNote = near.note;
        near = {};
        if (over != hoverView) recompose = true;
        hoverView = over;
        pointer = {e.x, e.y};
        cursor = 0;
        if (over > 0) {
            const auto view = static_cast<std::size_t>(over);
            hoverAt = onCut(view, e.x, e.y);
            if (tool_ == 0) {
                if (const auto grabbed = handleUnder(view, e.x, e.y)) near = {.what = 3, .view = over, .note = notes[grabbed->first].id}, cursor = 1;
                else if (const int cross = probing ? 0 : crossUnder(view, e.x, e.y)) near = {.what = cross, .view = over, .note = 0}, cursor = cross == 1 ? 2 : 3;
            } else
                cursor = tool_ == 1 ? 0 : tool_ == 7 ? 3 : 4;
        } else if (over == 0) {
            cursor = tool_ >= 2 && tool_ <= 4 ? 4 : 1;
            if (const int grabbed = probing && tool_ == 0 ? probeUnder(e.x, e.y) : 0) near = {.what = grabbed, .view = 0, .note = 0}, cursor = grabbed == 4 ? 2 : 3;
        }
        if (near.what != before_ || near.note != beforeNote) restroke = true;
    }

    void zoomSpace(double amount) {
        distance = std::clamp(distance * std::exp(amount * 0.0011), length(grid.extent) * 0.05, length(grid.extent) * 20);
        stale[0] = true;
    }
    void zoomCut(std::size_t view, double px, double py, double by) {
        const auto& r = rects[view];
        const double was = scale[view - 1], next = std::clamp(was * by, grid.grain / 40, length(grid.extent) / 40);
        pan[view - 1].x += (px - r.x - r.w / 2) * (was - next);
        pan[view - 1].y += (py - r.y - r.h / 2) * (was - next);
        scale[view - 1] = next;
        stale[view] = true;
    }
    void wheel(const PointerInput& e, int over) {
        if (over < 0) return;
        const auto view = static_cast<std::size_t>(over);
        const int held_ = keys.load();
        const double notches = std::clamp(e.dy / 100.0, -6.0, 6.0);
        glide.active = false;
        if (view == 0) {
            if (held_ & 1) moveCentre(cutFrame.rotate({0, 0, 1}) * (-notches * std::max(grid.grain, settings_.thicknessA / 4)));
            else if (probing && (held_ & 2)) {
                auto& asked = askedThickness[0];
                if (std::abs(asked - settings_.thicknessA) > grid.grain) asked = settings_.thicknessA;
                asked = std::clamp(asked - notches * std::max(grid.grain, asked * 0.15), 0.0, length(grid.extent));
                setThickness(0, asked);
            }
            else zoomSpace(e.dy);
            return;
        }
        if (held_ & 2) zoomCut(view, e.x, e.y, std::exp(notches * 0.16));
        else if (held_ & 1) {
            // Less than a sample is no thickness at all: what the wheel asked for is kept apart, so that small steps add up.
            auto& asked = askedThickness[view - 1];
            if (std::abs(asked - thickness(view - 1, settings_)) > grid.grain) asked = thickness(view - 1, settings_);
            asked = std::clamp(asked - notches * std::max(grid.grain, asked * 0.15), 0.0, length(grid.extent));
            setThickness(view - 1, asked);
        }
        else {
            const auto [right, down, forward] = axesOf(view);
            moveCentre(forward * (notches * std::max(grid.grain, thickness(view - 1, settings_) / 4)));
        }
    }

    // ---- time

    void animate(double elapsed) {
        if (!volume) return;
        if (glide.active) {
            glide.at = std::min(1.0, glide.at + elapsed / std::max(glide.during, 1e-3));
            const double t = 1 - std::pow(1 - glide.at, 3.0);
            camera = slerp(glide.camera, glide.cameraTo, t);
            distance = std::lerp(glide.distance, glide.distanceTo, t);
            target = glide.target + (glide.targetTo - glide.target) * t;
            const Quat turned = slerp(glide.frame, glide.frameTo, t);
            if (turned.w != cutFrame.w || turned.x != cutFrame.x || turned.y != cutFrame.y || turned.z != cutFrame.z) {
                cutFrame = turned;
                for (auto& s : stale) s = true;
            }
            const Vec3 wanted = glide.centre + (glide.centreTo - glide.centre) * t;
            if (!(wanted == centre)) moveCentre(wanted - centre);
            stale[0] = true;
            if (glide.at >= 1) glide.active = false;
        }
        if (playing && volume->instants() > 1) {
            instant = std::fmod(instant + elapsed * rate_, static_cast<double>(volume->instants()));
            for (auto& s : stale) s = true;
        }
        if (instant != shownInstant) {
            shownInstant = instant;
            for (auto& s : stale) s = true;
        }
    }

    // ---- strokes over the views

    void line(std::size_t view, Vec2 a, Vec2 b, const std::array<double, 3>& colour, double opacity, double width, double dash = 0, double gap = 0) {
        const auto& r = rects[view];
        strokes.push_back({{f(a.x), f(a.y), f(b.x), f(b.y)}, {f(colour[0]), f(colour[1]), f(colour[2]), f(opacity)}, {0, f(width * ratio), f(dash * ratio), f(gap * ratio)}, {f(r.x), f(r.y), f(r.x + r.w), f(r.y + r.h)}});
    }
    void ring(std::size_t view, Vec2 at, double radius, const std::array<double, 3>& colour, double opacity, double width, bool filled) {
        const auto& r = rects[view];
        strokes.push_back({{f(at.x), f(at.y), f(radius * ratio), 0}, {f(colour[0]), f(colour[1]), f(colour[2]), f(opacity)}, {filled ? 2.0F : 1.0F, f(width * ratio), 0, 0}, {f(r.x), f(r.y), f(r.x + r.w), f(r.y + r.h)}});
    }
    /// A segment of the volume in a view; in space it is cut where it passes behind the eye.
    void edge(std::size_t view, Vec3 a, Vec3 b, const std::array<double, 3>& colour, double opacity, double width, double dash = 0, double gap = 0) {
        if (view == 0) {
            const auto [right, down, forward] = axesOf(0);
            const Vec3 eye = originOf(0);
            const double least = reach() * 0.02, da = dot(a - eye, forward), db = dot(b - eye, forward);
            if (da < least && db < least) return;
            if (da < least) a = a + (b - a) * ((least - da) / (db - da));
            if (db < least) b = b + (a - b) * ((least - db) / (da - db));
        }
        const auto one = project(view, a), other = project(view, b);
        if (one && other) line(view, *one, *other, colour, opacity, width, dash, gap);
    }

    void drawNote(const Note& note, std::size_t view, bool lit) {
        const auto& ink = inks[static_cast<std::size_t>(note.colour) % inks.size()];
        const double width = lit ? 2.4 : 1.6;
        const auto dot_ = [&](const Vec3& p, double radius) {
            if (const auto at = project(view, p)) ring(view, *at, radius, ink, 1, 1, true);
        };
        if (note.kind == 0) {
            if (const auto at = project(view, note.points[0])) {
                ring(view, *at, lit ? 11 : 8.5, ink, 0.95, lit ? 2.2 : 1.5, false);
                ring(view, *at, 2.6, ink, 1, 1, true);
            }
        } else if (note.kind == 1 || note.kind == 2) {
            edge(view, note.points[0], note.points[1], ink, 0.95, width);
            dot_(note.points[0], 3.2);
            if (note.kind == 1) dot_(note.points[1], 3.2);
            else if (const auto tip = project(view, note.points[1]), tail = project(view, note.points[0]); tip && tail) {
                // The head of the arrow, on the screen.
                const double along = std::atan2(tail->y - tip->y, tail->x - tip->x);
                for (const double side : {-0.45, 0.45}) line(view, *tip, {tip->x + std::cos(along + side) * 12 * ratio, tip->y + std::sin(along + side) * 12 * ratio}, ink, 0.95, width);
            }
        } else if (note.kind == 3) {
            const Vec3 c = note.points[0], a = note.points[1] - c, b = note.points[2] - c;
            constexpr int parts = 56;
            for (int n = 0; n < parts; ++n) {
                const double one = 2 * std::numbers::pi * n / parts, two = 2 * std::numbers::pi * (n + 1) / parts;
                edge(view, c + a * std::cos(one) + b * std::sin(one), c + a * std::cos(two) + b * std::sin(two), ink, 0.95, width);
            }
            if (lit)
                for (const auto& p : note.points) dot_(p, 3.2);
        } else {
            for (std::size_t p = 0; p + 1 < note.points.size(); ++p) edge(view, note.points[p], note.points[p + 1], ink, 0.95, width);
            if (note.points.size() > 2) edge(view, note.points.back(), note.points.front(), ink, &note == (draft ? &*draft : nullptr) ? 0.4 : 0.95, width, &note == (draft ? &*draft : nullptr) ? 4 : 0, 4);
        }
    }

    void stroke() {
        strokes.clear();
        labels.clear();
        if (!volume) return;
        const std::array<double, 3> white{1, 1, 1};
        // In space: the box of the volume, and where each cut crosses it.
        if (rects[0].w > 4) {
            const Vec3 e = grid.extent;
            const auto corner = [&](int n) { return Vec3{(n & 1) ? e.x : 0.0, (n & 2) ? e.y : 0.0, (n & 4) ? e.z : 0.0}; };
            for (int a = 0; a < 8; ++a)
                for (const int bit : {1, 2, 4})
                    if (!(a & bit)) edge(0, corner(a), corner(a | bit), white, 0.13, 1);
            // The polygon where a plane meets the box: its corners are on the edges of the box, in order around the normal.
            const auto meeting = [&](const Vec3& through, const Vec3& right, const Vec3& down, const Vec3& forward) {
                std::vector<Vec3> met;
                for (int a = 0; a < 8; ++a)
                    for (const int bit : {1, 2, 4}) {
                        if (a & bit) continue;
                        const Vec3 p = corner(a), q = corner(a | bit);
                        const double dp = dot(p - through, forward), dq = dot(q - through, forward);
                        if ((dp < 0) != (dq < 0)) met.push_back(p + (q - p) * (dp / (dp - dq)));
                    }
                if (met.size() < 3) return std::vector<Vec3>{};
                Vec3 middle;
                for (const auto& p : met) middle += p;
                middle = middle / static_cast<double>(met.size());
                std::ranges::sort(met, [&](const Vec3& p, const Vec3& q) { return std::atan2(dot(p - middle, down), dot(p - middle, right)) < std::atan2(dot(q - middle, down), dot(q - middle, right)); });
                return met;
            };
            const auto outline = [&](const std::vector<Vec3>& met, const std::array<double, 3>& colour, double opacity, double width, double dash = 0) {
                for (std::size_t p = 0; p < met.size(); ++p) edge(0, met[p], met[(p + 1) % met.size()], colour, opacity, width, dash, dash);
            };
            if (probing) {
                // The probe: the volume its cut takes, between its two faces, and the handles that move it.
                const auto [right, down, forward] = axesOf(1);
                const auto& tint = tints[1];
                const double half = settings_.thicknessA / 2;
                if (half > grid.grain * 0.4) {
                    for (const double side : {-half, half}) outline(meeting(centre + forward * side, right, down, forward), tint, 0.95, 1.6);
                    // What joins the two faces, where the middle of the slab leaves the box.
                    for (const auto& p : meeting(centre, right, down, forward)) edge(0, p - forward * half, p + forward * half, tint, 0.5, 1);
                    outline(meeting(centre, right, down, forward), tint, 0.45, 1, 4);
                } else
                    outline(meeting(centre, right, down, forward), tint, 0.95, 1.8);
                if (drag != Drag::probeTilt) handleSide = dot(forward, axesOf(0)[2]) > 0 ? -1.0 : 1.0;
                const Vec3 tilt = tiltHandle(), twist = twistHandle();
                const bool moving = drag == Drag::probeMove || near.what == 4, tilting = drag == Drag::probeTilt || near.what == 5, twisting = drag == Drag::probeTwist || near.what == 6;
                edge(0, centre, tilt, white, tilting ? 1.0 : 0.75, tilting ? 2.2 : 1.5);
                edge(0, centre, twist, tint, twisting ? 1.0 : 0.7, twisting ? 2.0 : 1.3, 3, 3);
                if (const auto at = project(0, tilt)) ring(0, *at, tilting ? 8 : 6.5, white, 1, 1, true);
                if (const auto at = project(0, twist)) {
                    ring(0, *at, twisting ? 8.5 : 7, tint, 1, 2, false);
                    ring(0, *at, 2.4, tint, 1, 1, true);
                }
                if (const auto at = project(0, centre)) {
                    ring(0, *at, moving ? 10 : 8, white, 1, 2, false);
                    ring(0, *at, 3.2, tint, 1, 1, true);
                }
            } else if (settings_.planes)
                for (std::size_t cut = 0; cut < 3; ++cut) {
                    const auto [right, down, forward] = axesOf(cut + 1);
                    const bool lit = near.view == static_cast<int>(cut + 1) || (drag != Drag::none && dragView == cut + 1);
                    outline(meeting(centre, right, down, forward), tints[cut + 1], lit ? 1.0 : 0.75, lit ? 2.2 : 1.4);
                }
        }
        // In each cut: the two others, as a crosshair open at its centre, and their thickness as dashes. The probe is alone: only
        // where its centre is.
        constexpr std::array<std::array<std::size_t, 2>, 3> others{{{2, 3}, {1, 3}, {1, 2}}};  // the cut seen as the horizontal line, then the vertical
        for (std::size_t view = 1; view <= 3; ++view) {
            const auto& r = rects[view];
            if (r.w < 4) continue;
            const auto at = project(view, centre);
            if (!at) continue;
            if (probing) {
                ring(view, *at, 8, white, 0.8, 1.5, false);
                ring(view, *at, 2.4, tints[1], 1, 1, true);
                continue;
            }
            const bool lit = near.view == static_cast<int>(view) && (near.what == 1 || near.what == 2);
            const double hole = 13 * ratio, opacity = lit ? 0.95 : 0.6, width = lit ? 1.8 : 1.2;
            const auto& across = tints[others[view - 1][0]];
            const auto& upright = tints[others[view - 1][1]];
            line(view, {r.x, at->y}, {at->x - hole, at->y}, across, opacity, width);
            line(view, {at->x + hole, at->y}, {r.x + r.w, at->y}, across, opacity, width);
            line(view, {at->x, r.y}, {at->x, at->y - hole}, upright, opacity, width);
            line(view, {at->x, at->y + hole}, {at->x, r.y + r.h}, upright, opacity, width);
            if (near.what == 1 && near.view == static_cast<int>(view)) ring(view, *at, 9, white, 0.9, 1.5, false);
            const double flat = thickness(others[view - 1][0] - 1, settings_) / 2 / scale[view - 1], tall = thickness(others[view - 1][1] - 1, settings_) / 2 / scale[view - 1];
            if (flat > 1.5)
                for (const double side : {-flat, flat}) line(view, {r.x, at->y + side}, {r.x + r.w, at->y + side}, across, 0.5, 1, 5, 5);
            if (tall > 1.5)
                for (const double side : {-tall, tall}) line(view, {at->x + side, r.y}, {at->x + side, r.y + r.h}, upright, 0.5, 1, 5, 5);
        }        const auto withLabel = [&](const Note& note, std::size_t view) {
            const Vec3 anchor = note.kind == 1 ? (note.points[0] + note.points[1]) * 0.5 : note.kind == 3 ? note.points[0] - (note.points[2] - note.points[0]) : note.points[0];
            if (const auto at = project(view, anchor); at && rects[view].holds(at->x, at->y) && labels.size() < 96) labels.push_back({at->x / ratio, at->y / ratio, 1, note.id, static_cast<double>(view)});
        };
        for (const auto& note : notes)
            for (std::size_t view = 0; view < 4; ++view)
                if (shows(note, view)) {
                    drawNote(note, view, note.id == selected || note.id == near.note);
                    withLabel(note, view);
                }
        if (draft)
            for (std::size_t view = 0; view < 4; ++view)
                if (shows(*draft, view)) drawNote(*draft, view, true);
    }

    // ---- measures of the annotations

    /// What needs no sample: a length, an area.
    void describe(Note& note) const {
        if (note.kind == 1 || note.kind == 2) note.value = length(note.points[1] - note.points[0]);
        else if (note.kind == 3) note.value = std::numbers::pi * length(note.points[1] - note.points[0]) * length(note.points[2] - note.points[0]);
        else if (note.kind == 4) {
            double twice = 0;
            for (std::size_t p = 0; p < note.points.size(); ++p) {
                const Vec3 a = note.points[p] - note.points[0], b = note.points[(p + 1) % note.points.size()] - note.points[0];
                twice += dot(a, note.right) * dot(b, note.down) - dot(b, note.right) * dot(a, note.down);
            }
            note.value = std::abs(twice) / 2;
        }
    }
    /// The places of the volume an annotation covers.
    [[nodiscard]] std::vector<Vec3> covered(const Note& note) const {
        std::vector<Vec3> places;
        if (note.kind == 0) places.push_back(note.points[0]);
        else if (note.kind == 3) {
            const Vec3 c = note.points[0], a = note.points[1] - c, b = note.points[2] - c;
            const double pace = std::max({grid.grain / std::max(length(a), 1e-12), grid.grain / std::max(length(b), 1e-12), 1.0 / 40});
            for (double v = -1; v <= 1; v += pace)
                for (double u = -1; u <= 1; u += pace)
                    if (u * u + v * v <= 1) places.push_back(c + a * u + b * v);
        } else if (note.kind == 4 && note.points.size() >= 3) {
            std::vector<Vec2> outline;
            Vec2 low{1e300, 1e300}, high{-1e300, -1e300};
            for (const auto& p : note.points) {
                const Vec2 q{dot(p - note.points[0], note.right), dot(p - note.points[0], note.down)};
                outline.push_back(q);
                low = {std::min(low.x, q.x), std::min(low.y, q.y)};
                high = {std::max(high.x, q.x), std::max(high.y, q.y)};
            }
            const double pace = std::max({grid.grain, (high.x - low.x) / 90, (high.y - low.y) / 90});
            for (double y = low.y + pace / 2; y < high.y; y += pace)
                for (double x = low.x + pace / 2; x < high.x; x += pace) {
                    bool inside = false;
                    for (std::size_t p = 0, q = outline.size() - 1; p < outline.size(); q = p++)
                        if ((outline[p].y > y) != (outline[q].y > y) && x < (outline[q].x - outline[p].x) * (y - outline[p].y) / (outline[q].y - outline[p].y) + outline[p].x) inside = !inside;
                    if (inside) places.push_back(note.points[0] + note.right * x + note.down * y);
                }
        }
        return places;
    }
    struct Job {
        double id{0};
        std::uint64_t asked{0};
        std::shared_ptr<const Volume> volume;
        Grid grid;
        std::vector<Vec3> places;
        std::size_t instant{0};
    };
    void ask(Note& note) {
        auto places = covered(note);
        if (places.empty()) return;
        note.asked = ++lastAsked;
        {
            const std::scoped_lock lock{guard};
            jobs.push_back({note.id, note.asked, volume, grid, std::move(places), static_cast<std::size_t>(instant + 0.5) % volume->instants()});
        }
        wake.notify_one();
    }
    void measureLoop(const std::stop_token& stop) {
        for (;;) {
            Job job;
            {
                std::unique_lock lock{guard};
                wake.wait(lock, [&] { return stop.stop_requested() || !jobs.empty(); });
                if (stop.stop_requested()) return;
                job = std::move(jobs.front());
                jobs.pop_front();
            }
            const auto& v = *job.volume;
            std::vector<float> curve(v.instants());
            double lowest = 0, highest = 0, deviation = 0, count = 0;
            for (std::size_t t = 0; t < v.instants() && !stop.stop_requested(); ++t) {
                double sum = 0, squares = 0, least = 1e300, most = -1e300, met = 0;
                for (const auto& place_ : job.places)
                    if (const auto value = valueAt(v, job.grid, place_, t)) {
                        const double real = *value * v.slope + v.intercept;
                        sum += real;
                        squares += real * real;
                        least = std::min(least, real);
                        most = std::max(most, real);
                        ++met;
                    }
                curve[t] = met > 0 ? static_cast<float>(sum / met) : 0.0F;
                if (t == job.instant && met > 0) {
                    lowest = least;
                    highest = most;
                    count = met;
                    deviation = std::sqrt(std::max(0.0, squares / met - (sum / met) * (sum / met)));
                }
            }
            post([this, job = std::move(job), curve = std::move(curve), lowest, highest, deviation, count]() mutable {
                for (auto& note : notes)
                    if (note.id == job.id && note.asked == job.asked) {
                        note.mean = curve[std::min(job.instant, curve.size() - 1)];
                        note.lowest = lowest;
                        note.highest = highest;
                        note.deviation = deviation;
                        note.samples = count;
                        note.curve = std::move(curve);
                        tellNotes();
                        return;
                    }
            });
        }
    }
    void tellNotes() {
        if (!onAnnotations) return;
        std::vector<Annotation> out;
        for (const auto& n : notes) {
            const Vec3 p = n.points.empty() ? Vec3{} : n.points[0];
            out.push_back({n.id, n.kind, n.colour, n.text, n.value, n.mean, n.lowest, n.highest, n.deviation, n.samples, p.x, p.y, p.z, n.curve});
        }
        onAnnotations(out);
    }
    void writeNotes(const std::string& path) const {
        std::string out = "{\n  \"volume\": " + inQuotes(volume ? volume->name : "") + ",\n  \"source\": " + inQuotes(volume ? volume->source : "") + ",\n  \"unit\": " + inQuotes(grid.unit) + ",\n";
        out += "  \"space\": \"the box of the volume, from its first corner, in its unit\",\n  \"annotations\": [";
        static constexpr std::array<std::string_view, 5> kinds{"mark", "distance", "note", "ellipse", "outline"};
        for (std::size_t n = 0; n < notes.size(); ++n) {
            const auto& note = notes[n];
            out += std::format("{}\n    {{\"id\": {}, \"kind\": \"{}\", \"text\": {}, \"value\": {:.6g}, \"mean\": {:.6g}, \"lowest\": {:.6g}, \"highest\": {:.6g}, \"deviation\": {:.6g}, \"samples\": {},\n      \"points\": [",
                               n ? "," : "", note.id, kinds[static_cast<std::size_t>(note.kind)], inQuotes(note.text), note.value, note.mean, note.lowest, note.highest, note.deviation, note.samples);
            for (std::size_t p = 0; p < note.points.size(); ++p) out += std::format("{}[{:.6g}, {:.6g}, {:.6g}]", p ? ", " : "", note.points[p].x, note.points[p].y, note.points[p].z);
            out += "],\n      \"meanOverTime\": [";
            for (std::size_t t = 0; t < note.curve.size(); ++t) out += std::format("{}{:.6g}", t ? ", " : "", note.curve[t]);
            out += "]}";
        }
        out += "\n  ]\n}\n";
        if (const auto written = io::writeFile(path, std::as_bytes(std::span(out))); !written && onError) onError(written.error());
    }

    // ---- a frame

    [[nodiscard]] FrameData describeFrame(std::uint32_t width, std::uint32_t height) const {
        FrameData d;
        d.size = {f(width), f(height), 1.0F / f(width), 1.0F / f(height)};
        // Which cuts show in space (one bit each), the colormap of the cuts, pixels for a CSS pixel, how much a cut veils what is behind.
        d.flags = {probing ? 1.0F : settings_.planes ? 7.0F : 0.0F, f(settings_.slicePalette), f(ratio), probing ? 0.1F : 0.05F};
        d.counts = {4, f(static_cast<double>(std::min<std::size_t>(panels.size(), 16))), 0, 0};
        d.blend[1] = f(seconds);
        d.blend[2] = f(static_cast<double>(number % 4096));
        for (std::size_t p = 0; p < std::min<std::size_t>(panels.size(), 16); ++p) {
            const auto& g = panels[p];
            d.panels[p * 3] = {g.x, g.y, g.width, g.height};
            d.panels[p * 3 + 1] = {g.radius, g.blur, g.refraction, g.opacity};
            d.panels[p * 3 + 2] = {g.red, g.green, g.blue, g.strength};
        }
        for (std::size_t view = 0; view < 4; ++view) {
            auto& v = d.views[view];
            const auto& r = rects[view];
            v.rect = {f(r.x), f(r.y), f(r.w), f(r.h)};
            v.shape = {f(radii[view]), view == 0 ? 0.0F : 1.0F, 1, 0};
            const bool lit = hoverView == static_cast<int>(view) || (drag != Drag::none && dragView == view);
            v.tint = {f(tints[view][0]), f(tints[view][1]), f(tints[view][2]), lit ? 1.0F : 0.0F};
        }
        return d;
    }

    [[nodiscard]] bool drawEmpty(std::uint32_t width, std::uint32_t height, const Present& present) {
        // No volume: the page shows its gallery over the background, which breathes slowly.
        if (!glassMoved && !recompose && seconds - emptyAt < 1.0 / 30) return false;
        emptyAt = seconds;
        Draw d;
        d.frame = describeFrame(width, height);
        d.frame.counts[0] = 0;
        d.compose = true;
        glassMoved = recompose = false;
        ++number;
        if (const auto done = engine.render(d, width, height, present); !done) report(done.error());
        return true;
    }

    [[nodiscard]] bool draw(std::uint32_t width, std::uint32_t height, const Present& present) {
        const double weight = showInstant();
        // The volume in space: coarse while something moves, then finer and finer once it rests.
        const bool moving = stale[0];
        bool refine = false;
        if (moving) {
            gathered = 0;
            rested = seconds;
        } else if (gathered < mostGathered && seconds - rested > 0.12 && rects[0].w > 4)
            refine = true;
        const bool cuts = stale[1] || stale[2] || stale[3];
        if (restroke || moving || cuts || recompose) stroke();
        const bool strokesChanged = strokes.size() != lastStrokes.size() || (!strokes.empty() && std::memcmp(strokes.data(), lastStrokes.data(), strokes.size() * sizeof(Stroke)) != 0);
        const bool composed = moving || refine || cuts || recompose || strokesChanged;
        if (!composed && !glassMoved && picture.empty()) {
            restroke = false;
            return false;
        }

        Draw d;
        d.frame = describeFrame(width, height);
        auto& fd = d.frame;
        fd.extent = v4(grid.extent, grid.grain);
        fd.window = {f(settings_.low), f(settings_.high), f(std::clamp(settings_.gamma, 0.2, 5.0)), f(settings_.palette)};
        fd.look = {f(settings_.render), f(settings_.density), f(settings_.shade), f(settings_.surface)};
        fd.blend[0] = f(swapped ? 1 - weight : weight);
        if (swapped && weight <= 0) fd.blend[0] = 1;
        fd.blend[3] = f(settings_.clip);
        fd.cutCentre = v4(centre);
        fd.cutX = v4(cutFrame.rotate({1, 0, 0}), settings_.thicknessC);
        fd.cutY = v4(cutFrame.rotate({0, 1, 0}), settings_.thicknessB);
        fd.cutZ = v4(cutFrame.rotate({0, 0, 1}), settings_.thicknessA);
        if (grid.sector.on) {
            const auto& s = grid.sector;
            fd.sector = {1, f(s.nearest), f(s.farthest), s.depthFirst ? 1.0F : 0.0F};
            fd.angles = {f(s.firstAcross), f(1 / s.sweepAcross), f(s.firstAlong), f(1 / s.sweepAlong)};
            fd.apex = v4(s.apex);
        }
        for (std::size_t view = 0; view < 4; ++view) {
            auto& v = fd.views[view];
            const auto [right, down, forward] = axesOf(view);
            v.origin = v4(originOf(view), view == 0 ? tanHalf : scale[view - 1]);
            v.right = v4(right, view == 0 ? 0.0 : thickness(view - 1, settings_));
            v.down = v4(down, view == 0 ? 0.0 : mode(view - 1, settings_));
            v.forward = v4(forward);
            d.render[view] = rects[view].w > 4 && (view == 0 ? (moving || refine) : stale[view]);
        }
        const double part = moving ? fluid : 1.0;
        fd.views[0].shape[2] = f(part);
        fd.views[0].shape[3] = refine ? static_cast<float>(gathered) : 0.0F;
        d.compose = composed;
        d.strokes = strokes;
        ++number;
        const auto done = engine.render(d, width, height, present);
        if (!done) report(done.error());
        if (moving) {
            // The pace of a gesture decides how fine the volume is drawn while it lasts.
            const double took = engine.lastMs();
            if (took > 28) fluid = std::max(0.22, fluid * 0.8);
            else if (took < 15) fluid = std::min(1.0, fluid * 1.07);
        } else if (refine)
            ++gathered;
        lastStrokes = strokes;
        for (auto& s : stale) s = false;
        restroke = recompose = glassMoved = false;
        shownPart = part;
        if (!picture.empty() && ((!moving && gathered >= 3) || playing || rects[0].w <= 4)) {
            std::uint32_t w = 0, h = 0;
            const auto pixels = engine.readImage(w, h);
            if (pixels.empty()) report("the picture could not be read back from the card");
            else if (const auto written = writePng(picture, w, h, 4, std::as_bytes(std::span(pixels))); !written) report(written.error());
            picture.clear();
        }
        return true;
    }

    void report(const std::string& message) {
        if (message == lastError && seconds - lastErrorAt < 5) return;
        lastError = message;
        lastErrorAt = seconds;
        if (onError) onError(message);
    }

    void tell(std::uint32_t width, std::uint32_t height, bool drawn) {
        if (drawn) {
            ++drawnFrames;
            if (seconds - rateSince >= 0.5) {
                framesPerSecond = drawnFrames / (seconds - rateSince);
                drawnFrames = 0;
                rateSince = seconds;
            }
        } else if (seconds - rateSince > 1.5) {
            framesPerSecond = 0;
            drawnFrames = 0;
            rateSince = seconds;
        }
        Telemetry t;
        t.time = seconds;
        t.framesPerSecond = framesPerSecond;
        t.gpuMs = engine.lastMs();
        t.width = width / ratio;
        t.height = height / ratio;
        t.state = volume ? 2 : loading ? 1 : 0;
        t.instant = instant;
        t.instants = volume ? static_cast<double>(volume->instants()) : 1;
        t.playing = playing ? 1 : 0;
        t.rate = rate_;
        t.hoverView = hoverView;
        t.cursor = drag == Drag::none ? cursor : drag == Drag::turnCut || drag == Drag::turnInSpace ? 3 : drag == Drag::draw ? 4 : 2;
        if (volume && hoverView > 0 && drag == Drag::none) {
            const auto at = grid.place(hoverAt);
            if (const auto value = valueAt(*volume, grid, hoverAt, static_cast<std::size_t>(instant + 0.5) % volume->instants())) {
                t.hoverValid = 1;
                t.hoverValue = *value * volume->slope + volume->intercept;
                t.hoverI = std::floor(at.x * static_cast<double>(volume->size[0]));
                t.hoverJ = std::floor(at.y * static_cast<double>(volume->size[1]));
                t.hoverK = std::floor(at.z * static_cast<double>(volume->size[2]));
                t.hoverX = hoverAt.x;
                t.hoverY = hoverAt.y;
                t.hoverZ = hoverAt.z;
            }
        }
        t.scaleA = scale[0] * ratio;
        t.scaleB = scale[1] * ratio;
        t.scaleC = scale[2] * ratio;
        t.resolution = shownPart;
        t.samples = gathered;
        t.presented = static_cast<double>(number);
        t.tool = tool_;
        t.selected = selected;
        t.low = settings_.low;
        t.high = settings_.high;
        // The page is told what moved, and now and then that nothing did.
        const bool changed = drawn || settingsChanged || hoverView != toldView || pointer.x != toldPointer.x || pointer.y != toldPointer.y || t.state != toldState;
        if (!changed && seconds - toldAt < 0.25) return;
        toldAt = seconds;
        toldView = hoverView;
        toldPointer = pointer;
        toldState = t.state;
        settingsChanged = false;
        if (onFrame) onFrame(t, labels);
    }

    struct Glide {
        bool active{false};
        double at{0}, during{0.5};
        Quat camera, cameraTo, frame, frameTo;
        Vec3 centre, centreTo;
        double distance{1}, distanceTo{1};
        Vec3 target, targetTo;
    };
    struct Near {
        int what{0};  ///< 1 the centre of a crosshair, 2 one of its lines, 3 a handle of an annotation
        int view{-1};
        double note{0};
    };

    Engine engine;
    mutable std::mutex guard;
    std::condition_variable wake;
    std::vector<std::function<void()>> posted;
    std::vector<PointerInput> inputs;
    std::optional<Loaded> pending;
    std::deque<Job> jobs;
    ViewSettings mirrored;
    std::string shownName;
    std::atomic<int> keys{0};
    std::atomic<std::uint64_t> generation{0};
    std::atomic<bool> loading{false}, quiet{false};
    std::mutex loadGuard;
    std::vector<std::jthread> retired;
    std::jthread loader, measurer;

    // Owned by the thread that draws.
    std::shared_ptr<const Volume> volume;
    Grid grid;
    double from{0}, to{1};
    bool sixteen{false}, direct{false}, swapped{false};
    std::array<int, 2> held{-1, -1};
    ViewSettings settings_;
    Quat camera, cutFrame;
    double distance{1};
    Vec3 target, centre;
    std::array<Vec2, 3> pan{};
    std::array<double, 3> scale{1, 1, 1};
    std::array<bool, 3> fitWanted{true, true, true};
    std::array<double, 3> askedThickness{};
    Glide glide;
    std::vector<PageView> pageViews;
    std::vector<PagePanel> panels;
    std::array<Rect, 4> rects{};
    std::array<double, 4> radii{};
    std::array<bool, 4> stale{true, true, true, true};
    bool recompose{true}, restroke{true}, glassMoved{true}, settingsChanged{false};
    double ratio{1}, seconds{0}, rested{0}, emptyAt{-1};
    Clock::time_point before{Clock::now()};
    std::uint32_t lastWidth{0}, lastHeight{0}, gathered{0};
    std::uint64_t number{0};
    double fluid{0.7}, shownPart{1};
    double instant{0}, shownInstant{-1}, rate_{12};
    bool playing{false};
    int tool_{0};
    bool probing{false};   ///< One cut, moved in space by its handles.
    double handleSide{1};  ///< Of the handle that tilts the cut: on the side of its plane that faces the eye.
    Drag drag{Drag::none};
    std::size_t dragView{0};
    Vec2 last, start, pointer, toldPointer;
    double travelled{0};
    std::pair<std::size_t, std::size_t> grip{0, 0};
    int hoverView{-1}, toldView{-1}, cursor{0};
    double toldState{-1}, toldAt{-1};
    Vec3 hoverAt;
    Near near;
    std::vector<Note> notes;
    std::optional<Note> draft;
    double lastId{0}, selected{0};
    std::uint64_t lastAsked{0};
    std::vector<Stroke> strokes, lastStrokes;
    std::vector<Label> labels;
    std::string picture, lastError;
    double lastErrorAt{-10}, framesPerSecond{0}, rateSince{0};
    int drawnFrames{0};
};
}  // namespace

std::unique_ptr<Backend> makeBackend(std::string& why) { return std::make_unique<Scene>(why); }

}  // namespace voxelkit::viewer

// The window of the viewer: it lends its surface to the engine through WebFront, and the page is drawn over it. What depends on
// the system is in DeskWin32.hpp and in DeskGtk.hpp.
// This unit includes WebFront and knows nothing of the modules: see Backend.hpp.
#include "../Viewer.hpp"
#include "Backend.hpp"
#include "Interface.hpp"

#ifdef _WIN32
#include "DeskWin32.hpp"
#else
#include "DeskGtk.hpp"
#endif

#include <webfront/Callers.hpp>
#include <webfront/WebFront.hpp>
#include <webfront/components/graphics/Desktop.hpp>
#include <webfront/components/graphics/RegionChannel.hpp>
#include <webfront/components/graphics/Session.hpp>
#include <webfront/services/preferences/PreferencesService.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

namespace vv = voxelkit::viewer;

// What crosses the bridge, described field by field: in the page each is an array in this order, which `wf check` verifies.
template <>
struct webfront::bridge::Struct<vv::CatalogueEntry> {
    static constexpr std::string_view name = "CatalogueEntry";
    static constexpr auto fields = std::tuple{field("id", &vv::CatalogueEntry::id),           field("title", &vv::CatalogueEntry::title),       field("place", &vv::CatalogueEntry::place),
                                              field("description", &vv::CatalogueEntry::description), field("format", &vv::CatalogueEntry::format), field("licence", &vv::CatalogueEntry::licence),
                                              field("credit", &vv::CatalogueEntry::credit),   field("kind", &vv::CatalogueEntry::kind),         field("modality", &vv::CatalogueEntry::modality),
                                              field("megabytes", &vv::CatalogueEntry::megabytes), field("instants", &vv::CatalogueEntry::instants), field("here", &vv::CatalogueEntry::here),
                                              field("tags", &vv::CatalogueEntry::tags)};
};
template <>
struct webfront::bridge::Struct<vv::FileEntry> {
    static constexpr std::string_view name = "FileEntry";
    static constexpr auto fields = std::tuple{field("name", &vv::FileEntry::name), field("path", &vv::FileEntry::path), field("directory", &vv::FileEntry::directory),
                                              field("volume", &vv::FileEntry::volume), field("size", &vv::FileEntry::size)};
};
template <>
struct webfront::bridge::Struct<vv::ViewSettings> {
    static constexpr std::string_view name = "ViewSettings";
    static constexpr auto fields =
        std::tuple{field("render", &vv::ViewSettings::render, 0, 2),          field("palette", &vv::ViewSettings::palette, 0, 13),      field("clip", &vv::ViewSettings::clip, 0, 2),
                   field("slicePalette", &vv::ViewSettings::slicePalette, 0, 13), field("low", &vv::ViewSettings::low, -1.0, 2.0),          field("high", &vv::ViewSettings::high, -1.0, 3.0),
                   field("gamma", &vv::ViewSettings::gamma, 0.2, 5.0),        field("density", &vv::ViewSettings::density, 0.02, 20.0), field("shade", &vv::ViewSettings::shade, 0.0, 1.0),
                   field("surface", &vv::ViewSettings::surface, 0.0, 1.0),    field("thicknessA", &vv::ViewSettings::thicknessA, 0.0, 1e9), field("thicknessB", &vv::ViewSettings::thicknessB, 0.0, 1e9),
                   field("thicknessC", &vv::ViewSettings::thicknessC, 0.0, 1e9), field("modeA", &vv::ViewSettings::modeA, 0, 2),         field("modeB", &vv::ViewSettings::modeB, 0, 2),
                   field("modeC", &vv::ViewSettings::modeC, 0, 2),            field("planes", &vv::ViewSettings::planes),               field("smooth", &vv::ViewSettings::smooth)};
};
template <>
struct webfront::bridge::Struct<vv::VolumeSummary> {
    static constexpr std::string_view name = "VolumeSummary";
    static constexpr auto fields =
        std::tuple{field("name", &vv::VolumeSummary::name),           field("format", &vv::VolumeSummary::format),       field("source", &vv::VolumeSummary::source),
                   field("unit", &vv::VolumeSummary::unit),           field("sample", &vv::VolumeSummary::sample),       field("credit", &vv::VolumeSummary::credit),
                   field("sizeX", &vv::VolumeSummary::sizeX),         field("sizeY", &vv::VolumeSummary::sizeY),         field("sizeZ", &vv::VolumeSummary::sizeZ),
                   field("instants", &vv::VolumeSummary::instants),   field("spacingX", &vv::VolumeSummary::spacingX),   field("spacingY", &vv::VolumeSummary::spacingY),
                   field("spacingZ", &vv::VolumeSummary::spacingZ),   field("frameSeconds", &vv::VolumeSummary::frameSeconds), field("extentX", &vv::VolumeSummary::extentX),
                   field("extentY", &vv::VolumeSummary::extentY),     field("extentZ", &vv::VolumeSummary::extentZ),     field("lowest", &vv::VolumeSummary::lowest),
                   field("highest", &vv::VolumeSummary::highest),     field("bytes", &vv::VolumeSummary::bytes),         field("reducedBy", &vv::VolumeSummary::reducedBy),
                   field("sector", &vv::VolumeSummary::sector),       field("histogram", &vv::VolumeSummary::histogram), field("facts", &vv::VolumeSummary::facts),
                   field("datasets", &vv::VolumeSummary::datasets)};
};
template <>
struct webfront::bridge::Struct<vv::ColormapEntry> {
    static constexpr std::string_view name = "ColormapEntry";
    static constexpr auto fields = std::tuple{field("name", &vv::ColormapEntry::name), field("gradient", &vv::ColormapEntry::gradient)};
};
template <>
struct webfront::bridge::Struct<vv::Annotation> {
    static constexpr std::string_view name = "Annotation";
    static constexpr auto fields = std::tuple{field("id", &vv::Annotation::id),         field("kind", &vv::Annotation::kind),       field("colour", &vv::Annotation::colour),
                                              field("text", &vv::Annotation::text),     field("value", &vv::Annotation::value),     field("mean", &vv::Annotation::mean),
                                              field("lowest", &vv::Annotation::lowest), field("highest", &vv::Annotation::highest), field("deviation", &vv::Annotation::deviation),
                                              field("samples", &vv::Annotation::samples), field("x", &vv::Annotation::x),           field("y", &vv::Annotation::y),
                                              field("z", &vv::Annotation::z),           field("curve", &vv::Annotation::curve)};
};

namespace voxelkit::viewer {

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

/// The application only serves the page: the window belongs to this program.
struct ServerOnly {
    static constexpr webfront::frontend::Action action = webfront::frontend::Action::keepServerRunning;
    static void initialize() {}
    static void open(std::string_view, std::string_view) {}
    static void launch(std::string_view, std::string_view port, std::string_view) {
        const std::scoped_lock lock{mutex};
        bound = std::string(port);
    }
    static std::string port() {
        const std::scoped_lock lock{mutex};
        return bound;
    }
    static inline std::mutex mutex;
    static inline std::string bound;
};
using App = webfront::BasicWF<webfront::NetProvider, webfront::fs::DefaultFSWith<VoxelKitUI>, webfront::http::DefaultBuffersPolicy, ServerOnly>;

void pumpFor(Window& window, std::chrono::milliseconds duration) {
    for (const auto until = Clock::now() + duration; Clock::now() < until;)
        if (!window.pump()) std::this_thread::sleep_for(1ms);
}

PointerInput translate(const gfx::SceneInput& input) {
    using Kind = PointerInput::Kind;
    PointerInput out;
    const auto place = [&](const gfx::ScenePoint& at) {
        out.x = at.pixelX;
        out.y = at.pixelY;
    };
    if (const auto* pointer = std::get_if<gfx::ScenePointer>(&input)) {
        const auto& e = pointer->event;
        place(pointer->at);
        out.contact = e.contact;
        out.buttons = e.buttons;
        out.touch = e.type == gfx::PointerType::touch;
        switch (e.phase) {
            case gfx::PointerPhase::began: out.kind = Kind::down; break;
            case gfx::PointerPhase::ended: out.kind = Kind::up; break;
            case gfx::PointerPhase::cancelled: out.kind = Kind::cancel; break;
            case gfx::PointerPhase::left: out.kind = Kind::leave; break;
            default: out.kind = Kind::move; break;
        }
    } else if (const auto* wheel = std::get_if<gfx::SceneWheel>(&input)) {
        place(wheel->at);
        out.kind = Kind::wheel;
        out.dx = wheel->event.deltaX;
        out.dy = wheel->event.deltaY;
    } else if (const auto* gesture = std::get_if<gfx::SceneGesture>(&input)) {
        place(gesture->at);
        out.kind = gesture->event.kind == gfx::GestureKind::magnify ? Kind::pinch : Kind::twist;
        out.dx = gesture->event.delta;
    }
    return out;
}

/// The keys held with an input, as the engine counts them: 1 shift, 2 control, 4 alt.
int heldWith(const gfx::SceneInput& input) {
    const auto held = std::visit([](const auto& of) { return of.event.modifiers; }, input);
    return ((held & gfx::modifier::shift) ? 1 : 0) | ((held & gfx::modifier::control) ? 2 : 0) | ((held & gfx::modifier::alt) ? 4 : 0);
}

/// The thread of the engine: it borrows the surface, draws and waits for nothing of the page.
class Loop {
   public:
    /// readKeys: false when a scenario plays, which says itself which keys are held.
    Loop(gfx::Surface s, Backend& b, gfx::SceneInputQueue& q, const Desk& d, bool readKeys)
        : surface(std::move(s)), backend(b), queue(q), desk(d), keys(readKeys), worker([this](const std::stop_token& stop) { run(stop); }) {}
    void stop() {
        worker.request_stop();
        if (worker.joinable()) worker.join();
    }

   private:
    void run(const std::stop_token& stop) {
        Desk::drawingThread();
        std::uint64_t seen = 0;
        auto next = Clock::now();
        while (!stop.stop_requested()) {
            auto lease = surface.borrow();
            if (!lease || !lease->current()) {
                backend.releaseWindow();  // while the lease, if any, still keeps the window's surface
                const auto state = surface.wait(seen, 50ms);
                seen = state.revision;
                if (state.state == gfx::SurfaceState::detached) return;
                continue;
            }
            const auto geometry = surface.snapshot().geometry;
            const auto pixels = geometry ? geometry->pixels() : gfx::PixelRect{};
            // Where the pointers and wheels of the scene come without the keys held with them, they are read from the keyboard itself.
            if (keys && Desk::readsKeys) backend.modifiers(Desk::heldKeys(lease->native()));
            for (const auto& input : queue.drain()) {
                if (keys && !Desk::readsKeys) backend.modifiers(heldWith(input));
                backend.input(translate(input));
            }
            const Present present = desk.present(lease->native());
            if (pixels.width > 0 && pixels.height > 0)
                static_cast<void>(backend.frame(static_cast<std::uint32_t>(pixels.width), static_cast<std::uint32_t>(pixels.height), geometry->scale, present));
            lease->release();
            const double rate = geometry && geometry->refreshHz ? std::clamp(*geometry->refreshHz, 30.0, 360.0) : 60.0;
            next += std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1 / rate));
            if (const auto now = Clock::now(); next < now) next = now;
            std::this_thread::sleep_until(next);
        }
        backend.releaseWindow();
    }

    gfx::Surface surface;
    Backend& backend;
    gfx::SceneInputQueue& queue;
    const Desk& desk;
    bool keys;
    std::jthread worker;
};

/// What the pages are told, whichever thread it comes from: the page of the window, and those of the panels that left it for a
/// window of their own.
class Page {
   public:
    /// The page of the window. A volume named on the command line may be read before the page is there: it is told of it now.
    void attach(App::UI next) {
        std::optional<VolumeSummary> shown;
        std::vector<Annotation> drawn;
        {
            const std::scoped_lock lock{mutex};
            ui = next;
            shown = volume;
            drawn = annotations;
        }
        if (!shown) return;
        send(next, "voxelkit.onVolume", *shown);
        send(next, "voxelkit.onAnnotations", drawn);
    }
    /// The page of a panel in its own window: it is told what the volume is, as the page of the window was.
    void join(const App::UI& next) {
        std::optional<VolumeSummary> shown;
        std::vector<Annotation> drawn;
        {
            const std::scoped_lock lock{mutex};
            std::erase_if(panels, [&](const App::UI& known) { return known == next || !known.isEmbeddedView(); });
            panels.push_back(next);
            shown = volume;
            drawn = annotations;
        }
        if (!shown) return;
        send(next, "voxelkit.onVolume", *shown);
        send(next, "voxelkit.onAnnotations", drawn);
    }
    /// To the page of the window.
    template <typename... Arguments>
    void call(const char* function, const Arguments&... arguments) {
        std::optional<App::UI> target;
        {
            const std::scoped_lock lock{mutex};
            target = ui;
        }
        if (target) send(*target, function, arguments...);
    }
    /// To every page.
    template <typename... Arguments>
    void tell(const char* function, const Arguments&... arguments) {
        for (const auto& target : everyPage()) send(target, function, arguments...);
    }
    /// To every page but the one that says it.
    template <typename... Arguments>
    void relay(const App::UI& from, const char* function, const Arguments&... arguments) {
        for (const auto& target : everyPage())
            if (!(target == from)) send(target, function, arguments...);
    }
    void keep(const VolumeSummary& shown) {
        const std::scoped_lock lock{mutex};
        volume = shown;
        annotations.clear();
    }
    void keep(const std::vector<Annotation>& drawn) {
        const std::scoped_lock lock{mutex};
        annotations = drawn;
    }

   private:
    template <typename... Arguments>
    static void send(const App::UI& target, const char* function, const Arguments&... arguments) {
        try {
            target.jsFunction(function)(arguments...);
        } catch (...) {
            // A page that closed has nothing to receive; the engine goes on.
        }
    }
    std::vector<App::UI> everyPage() {
        const std::scoped_lock lock{mutex};
        std::vector<App::UI> all = panels;
        if (ui) all.push_back(*ui);
        return all;
    }

    std::mutex mutex;
    std::optional<App::UI> ui;
    std::vector<App::UI> panels;
    std::optional<VolumeSummary> volume;  ///< What a page that comes later is told.
    std::vector<Annotation> annotations;
};

struct Shared {
    std::mutex mutex;
    std::shared_ptr<gfx::Session> session;
    std::shared_ptr<gfx::Session> get() {
        const std::scoped_lock lock{mutex};
        return session;
    }
};

/// The windows of the panels that left the application's: each shows the page with one panel alone. A page asks from the thread
/// of the server; the windows are made, served and ended on the thread of the interface, by `service()`.
class Satellites {
   public:
    Satellites(App& a, const Desk& d, Page& p) : app(a), desk(d), page(p) {}

    /// Where the page is served, once it is.
    void serveFrom(std::string origin) { address = std::move(origin); }
    void open(std::string panel, std::string title, int width, int height) {
        const std::scoped_lock lock{mutex};
        orders.push_back({std::move(panel), std::move(title), width, height, true});
    }
    void close(std::string panel) {
        const std::scoped_lock lock{mutex};
        orders.push_back({std::move(panel), {}, 0, 0, false});
    }
    /// Thread of the interface: does what the pages asked, and tells the page of the window of each panel whose window closed.
    void service() {
        std::vector<Order> asked;
        {
            const std::scoped_lock lock{mutex};
            asked.swap(orders);
        }
        for (const auto& order : asked) {
            const auto known = std::ranges::find(windows, order.panel, &Shown::panel);
            if (!order.open) {
                if (known != windows.end()) known->window->close();
            } else if (known == windows.end())
                show(order);
        }
        for (auto shown = windows.begin(); shown != windows.end();) {
            if (shown->attaching.valid() && shown->attaching.wait_for(0s) == std::future_status::ready) {
                if (auto attached = shown->attaching.get()) shown->session = std::make_shared<gfx::Session>(std::move(*attached));
                else {
                    std::cerr << "voxelkit: the window of a panel shows no page: " << attached.error().message << '\n';
                    shown->window->close();
                }
            }
            if (shown->window->closed()) {
                const auto panel = shown->panel;
                shown = windows.erase(shown);
                page.call("voxelkit.onDocked", panel);
            } else
                ++shown;
        }
    }
    /// Thread of the interface, before the application's window ends.
    void end() {
        for (auto& shown : windows) shown.window->close();
        windows.clear();
    }

   private:
    struct Order {
        std::string panel, title;
        int width, height;
        bool open;
    };
    struct Shown {
        std::string panel;
        std::shared_ptr<Window> window;
        std::future<gfx::DesktopAttachment> attaching;
        std::shared_ptr<gfx::Session> session;  ///< Ends before its window: the members are destroyed in reverse.
    };

    void show(const Order& order) {
        try {
            auto made = desk.satellite(order.title, order.width, order.height);
            if (!made) throw std::runtime_error("here the panels stay in the window");
            gfx::AttachOptions attach;
            attach.capabilities = Desk::satelliteRequest();
            attach.url = address + "/index.html?panel=" + order.panel;
            attach.proofs = app.viewProofs();
            made->show();
            auto attaching = gfx::attachDesktop(made->interfaceLoop().executor(), made, std::move(attach));
            windows.push_back({order.panel, std::move(made), std::move(attaching), nullptr});
        } catch (const std::exception& error) {
            std::cerr << "voxelkit: no window for a panel: " << error.what() << '\n';
            page.call("voxelkit.onDocked", order.panel);
        }
    }

    App& app;
    const Desk& desk;
    Page& page;
    std::string address;
    std::mutex mutex;
    std::vector<Order> orders;
    std::vector<Shown> windows;
};

void installCommands(App& app, Backend& backend, Page& page, Shared& shared, Satellites& satellites, const std::function<void(bool)>& fullscreen, const std::function<void()>& ready) {
    // Only the view of this window may command the engine: a page of the browser that finds the port proves nothing.
    const auto own = webfront::callers::localClient;
    app.cppFunction("viewer.attach", [&, ready](App::UI ui) {
        page.attach(ui);
        ready();  // the page is there: what covered the window while it came can go
        return backend.deviceName();
    }, own);
    // The page of a panel that has a window of its own.
    app.cppFunction("viewer.join", [&](App::UI ui) {
        page.join(ui);
        page.call("voxelkit.onJoined");  // the page of the window says what the pages share: the language, the views
        return backend.deviceName();
    }, own);
    app.cppFunction("viewer.detaches", [] { return Desk::detaches; }, own);
    app.cppFunction("viewer.detach", [&](std::string panel, std::string title, int width, int height) {
        // The panel names a page of the application, never an address.
        if (panel != "inspector" && panel != "help") throw std::invalid_argument("no such panel");
        if (title.size() > 96 || std::ranges::any_of(title, [](unsigned char c) { return c < 0x20; })) throw std::invalid_argument("a title is one short line");
        satellites.open(std::move(panel), std::move(title), std::clamp(width, 280, 1600), std::clamp(height, 240, 1600));
    }, own);
    app.cppFunction("viewer.dock", [&](std::string panel) { satellites.close(std::move(panel)); }, own);
    // What the pages share and the engine does not hold: one says it, the others hear it.
    app.cppFunction("viewer.share", [&](App::UI ui, std::string state) {
        if (state.size() > 4096) throw std::invalid_argument("too much to share");
        page.relay(ui, "voxelkit.onShared", state);
    }, own);
    app.cppFunction("viewer.catalogue", [&] { return backend.catalogue(); }, own);
    app.cppFunction("viewer.open", [&](std::string uri, std::string dataset) { backend.open(uri, dataset); }, own);
    app.cppFunction("viewer.fetch", [&](std::string id) { backend.fetch(id); }, own);
    app.cppFunction("viewer.home", [&] { backend.home(); }, own);
    app.cppFunction("viewer.files", [&](std::string directory) {
        std::string absolute;
        auto files = backend.listFiles(directory, absolute);
        return std::tuple{absolute, std::move(files)};
    }, own);
    app.cppFunction("viewer.settings", [&] { return backend.settings(); }, own);
    app.cppFunction("viewer.set", [&](const ViewSettings& settings) { backend.set(settings); }, own);
    app.cppFunction("viewer.panels", [&](std::vector<float> values) {
        // x, y, width, height, radius, blur, refraction, opacity, red, green, blue, strength: numbers of a typed array.
        if (values.size() % 12 != 0 || values.size() > 12 * 16) throw std::invalid_argument("each panel takes twelve numbers");
        std::vector<PagePanel> panels;
        for (std::size_t i = 0; i < values.size(); i += 12) {
            const auto* v = values.data() + i;
            if (!std::all_of(v, v + 12, [](float f) { return std::isfinite(f); })) throw std::invalid_argument("a panel is not finite");
            panels.push_back({v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10], v[11]});
        }
        backend.setPanels(std::move(panels));
    }, own);
    app.cppFunction("viewer.views", [&](std::vector<float> values) {
        // kind, x, y, width, height, radius.
        if (values.size() % 6 != 0 || values.size() > 6 * 4) throw std::invalid_argument("each view takes six numbers");
        std::vector<PageView> views;
        for (std::size_t i = 0; i < values.size(); i += 6) {
            const auto* v = values.data() + i;
            if (!std::all_of(v, v + 6, [](float f) { return std::isfinite(f); })) throw std::invalid_argument("a view is not finite");
            views.push_back({v[0], v[1], v[2], v[3], v[4], v[5]});
        }
        backend.setViews(std::move(views));
    }, own);
    app.cppFunction("viewer.viewpoint", [&](std::string name) { backend.viewpoint(name); }, own);
    app.cppFunction("viewer.preset", [&](std::string name) { backend.preset(name); }, own);
    app.cppFunction("viewer.tool", [&](int tool) { backend.tool(tool); }, own);
    app.cppFunction("viewer.modifiers", [&](int held) { backend.modifiers(held); }, own);
    app.cppFunction("viewer.probe", [&](bool on) { backend.probe(on); }, own);
    app.cppFunction("viewer.colormaps", [&] { return backend.colormaps(); }, own);
    app.cppFunction("viewer.play", [&](bool playing) { backend.play(playing); }, own);
    app.cppFunction("viewer.seek", [&](double instant) { backend.seek(instant); }, own);
    app.cppFunction("viewer.rate", [&](double perSecond) { backend.rate(perSecond); }, own);
    app.cppFunction("viewer.removeAnnotation", [&](double id) { backend.removeAnnotation(id); }, own);
    app.cppFunction("viewer.editAnnotation", [&](double id, std::string text, int colour) { backend.editAnnotation(id, text, colour); }, own);
    app.cppFunction("viewer.focusAnnotation", [&](double id) { backend.focusAnnotation(id); }, own);
    app.cppFunction("viewer.exportAnnotations", [&] { return backend.exportAnnotations(); }, own);
    app.cppFunction("viewer.picture", [&] { return backend.takePicture(); }, own);
    app.cppFunction("viewer.fullscreen", [&shared, fullscreen](App::UI ui, bool on) {
        if (const auto session = shared.get()) static_cast<void>(session->defer(ui.viewGrant(), [fullscreen, on] { fullscreen(on); }));
    }, own);

    backend.onFrame = [&page](const Telemetry& t, const std::vector<Label>& labels) {
        static_assert(sizeof(Telemetry) % sizeof(double) == 0);
        std::vector<double> values(sizeof(Telemetry) / sizeof(double));
        std::memcpy(values.data(), &t, sizeof(t));
        for (const auto& l : labels) values.insert(values.end(), {l.x, l.y, l.visible, l.id, l.view});
        page.call("voxelkit.onFrame", values);
    };
    backend.onVolume = [&page](const VolumeSummary& volume) {
        page.keep(volume);
        page.tell("voxelkit.onVolume", volume);
    };
    backend.onAnnotations = [&page](const std::vector<Annotation>& annotations) {
        page.keep(annotations);
        page.tell("voxelkit.onAnnotations", annotations);
    };
    backend.onProgress = [&page](const std::string& stage, double fraction) { page.tell("voxelkit.onProgress", stage, fraction); };
    backend.onError = [&page](const std::string& message) {
        std::cerr << "voxelkit: " << message << '\n';
        page.tell("voxelkit.onError", message);
    };
}

/// Plays a scenario and records the window, page included, as the screen shows it (docs/CAPTURE.md). The gestures enter where
/// those of the window do; a ring on the page shows where the finger is.
class Scenario {
   public:
    /// `serve` is called while the window lives, for what else the thread of the interface has to do.
    Scenario(Window& w, const Desk& d, Backend& b, std::string directory, std::function<void()> serve)
        : window(w), desk(d), backend(b), output(std::move(directory)), service(std::move(serve)) {
        std::filesystem::create_directories(output);
    }

    int play(const std::string& path) {
        std::ifstream file(path);
        if (!file) {
            std::cerr << path << ": cannot be read\n";
            return 1;
        }
        int number = 0;
        for (std::string line; std::getline(file, line) && !window.closed();) {
            ++number;
            std::istringstream words(line);
            std::string command, rest;
            if (!(words >> command) || command.starts_with('#')) continue;
            std::getline(words >> std::ws, rest);
            if (!run(command, rest)) {
                std::cerr << path << ':' << number << ": '" << line << "' failed\n";
                return 1;
            }
        }
        finish();
        return failed ? 1 : 0;
    }

   private:
    using Kind = PointerInput::Kind;

    bool run(const std::string& command, const std::string& rest) {
        std::istringstream words(rest);
        std::vector<double> n;
        if (command != "js" && command != "open" && command != "shot" && command != "begin" && command != "print" && command != "expect")
            for (double v; words >> v;) n.push_back(v);
        const auto given = [&](std::size_t count) { return n.size() >= count; };
        if (command == "open") backend.open(rest, "");
        else if (command == "js") {
            const auto answer = window.evaluate("(() => { " + rest + " })(); 1");
            if (!answer) std::cerr << "the page refused: " << rest << '\n';
        } else if (command == "print") {
            std::printf("%s\n", window.evaluate("String(" + rest + ")").value_or("no answer").c_str());
            std::fflush(stdout);
        } else if (command == "expect") {  // what the scenario proves: a failure ends it
            const auto answer = window.evaluate("String(Boolean(" + rest + "))");
            if (answer.value_or("") != "true") {
                std::cerr << "not true: " << rest << '\n';
                return false;
            }
        } else if (command == "wait" && given(1)) idle(n[0]);
        else if (command == "settle" && given(1)) {
            idle(0.3);
            for (const auto limit = Clock::now() + std::chrono::duration<double>(n[0]); Clock::now() < limit && !backend.settled();) idle(0.05);
        } else if (command == "shot") return shoot(rest + ".png");
        else if (command == "begin") {
            std::string name;
            words >> name >> rate;
            recording = name;
            images = 0;
            started = Clock::now();
            std::filesystem::create_directories(std::filesystem::path(output) / name);
        } else if (command == "end") finish();
        else if (command == "hover" && given(2)) finger(Kind::move, n[0], n[1], 0);
        else if (command == "click" && given(2)) {
            finger(Kind::move, n[0], n[1], 0);
            idle(0.12);
            finger(Kind::down, n[0], n[1], 1);
            idle(0.06);
            finger(Kind::up, n[0], n[1], 0);
        } else if (command == "drag" && given(5)) {  // x0 y0 x1 y1 seconds [button]
            const std::uint32_t button = n.size() > 5 ? static_cast<std::uint32_t>(n[5]) : 1U;
            finger(Kind::move, n[0], n[1], 0);
            idle(0.10);
            finger(Kind::down, n[0], n[1], button);
            glide(n[4], [&](double t) { finger(Kind::move, std::lerp(n[0], n[2], t), std::lerp(n[1], n[3], t), button); });
            finger(Kind::up, n[2], n[3], 0);
        } else if (command == "wheel" && given(4)) {  // x y amount seconds
            finger(Kind::move, n[0], n[1], 0);
            double before = 0;
            glide(n[3], [&](double t) {
                backend.input({.kind = Kind::wheel, .x = n[0] * ratio(), .y = n[1] * ratio(), .dy = (t - before) * n[2]});
                before = t;
            });
        } else return false;
        return !failed;
    }

    [[nodiscard]] double ratio() { return window.publishedGeometry() ? window.publishedGeometry()->scale : 1.0; }
    void finger(Kind kind, double x, double y, std::uint32_t buttons) {
        backend.input({.kind = kind, .contact = 1, .x = x * ratio(), .y = y * ratio(), .buttons = buttons});
        if (recording.empty()) return;  // the ring is for a film: a still image shows the page as a person sees it
        char script[512];
        std::snprintf(script, sizeof(script),
                      "{let f=document.getElementById('finger');if(!f){f=document.createElement('div');f.id='finger';f.style.cssText='position:fixed;left:-17px;top:-17px;width:34px;height:34px;"
                      "border-radius:50%%;border:2px solid #fff;background:rgba(255,255,255,.22);box-shadow:0 2px 14px rgba(0,0,0,.45);z-index:99;pointer-events:none;transition:scale .18s';document.body.append(f);}"
                      "f.style.transform='translate(%.1fpx,%.1fpx)';f.style.scale='%s';}1",
                      x, y, buttons ? "0.72" : "1");
        static_cast<void>(window.evaluate(script));
    }
    /// `body` with a progress that starts and ends gently.
    template <typename Body>
    void glide(double seconds, Body&& body) {
        const auto start = Clock::now();
        for (double t = 0; t < 1;) {
            t = std::min(1.0, std::chrono::duration<double>(Clock::now() - start).count() / std::max(seconds, 1e-3));
            body(t * t * (3 - 2 * t));
            idle(0.012);
        }
    }
    /// Serves the window, and takes the images that are due: in real time, at the pace the window has.
    void idle(double seconds) {
        const auto until = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(seconds));
        do {
            if (!recording.empty() && Clock::now() >= started + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(images / rate))) {
                char file[64];
                std::snprintf(file, sizeof(file), "/%05d.png", images++);
                failed = !shoot(recording + file) || failed;
            }
            if (!window.pump()) std::this_thread::sleep_for(1ms);
            service();
        } while (Clock::now() < until && !window.closed());
    }
    void finish() {
        if (recording.empty()) return;
        const double took = std::chrono::duration<double>(Clock::now() - started).count();
        std::printf("%s: %d images in %.1f s\n", recording.c_str(), images, took);
        recording.clear();
        static_cast<void>(window.evaluate("document.getElementById('finger')?.remove(); 1"));
    }
    bool shoot(const std::string& name) {
        int width = 0, height = 0;
        std::string rgb;
        if (const auto taken = desk.picture(width, height, rgb); !taken) {
            std::cerr << "no image: " << taken.error() << '\n';
            return false;
        }
        if (const auto why = savePicture((std::filesystem::path(output) / name).string(), width, height, rgb); !why.empty()) {
            std::cerr << why << '\n';
            return false;
        }
        return true;
    }

    Window& window;
    const Desk& desk;
    Backend& backend;
    std::string output, recording;
    std::function<void()> service;
    double rate{30};
    int images{0};
    Clock::time_point started;
    bool failed{false};
};
}  // namespace

int run(const Options& options) {
    int width = 0, height = 0;
    if (std::sscanf(options.window.c_str(), "%dx%d", &width, &height) != 2 || width < 320 || height < 240) {
        std::cerr << "--window expects a width and a height, as 1600x1000\n";
        return 2;
    }
    std::shared_ptr<Window> window;
    try {
        window = Desk::create("VoxelKit", width, height);
    } catch (const std::exception& error) {
        std::cerr << "The viewer cannot open a window: " << error.what() << '\n';
        return 77;
    }
    // The window first, under its cover: the user sees the application before anything is measured or made.
    Desk desk{window};
    desk.cover();
    std::string why;
    const auto backend = Backend::create(why);
    if (!why.empty()) {
        std::cerr << "The viewer cannot start: " << why << ".\n";
        return 77;
    }
    if (why = desk.prepare(*backend); !why.empty()) {
        std::cerr << "This display cannot draw the interface over the scene: " << why << '\n';
        return 77;
    }

    // Before the application, which outlives nothing of what its callbacks use.
    Page page;
    Shared shared;
    auto queue = std::make_shared<gfx::SceneInputQueue>(512);
    gfx::InputRouter router{queue};
    App app{webfront::WebFrontConfig{.port = "0"}};
    gfx::RegionChannel<App> regions{router, [&shared] { return shared.get(); }};
    regions.install(app);
    // What the page keeps from one session to the next: its language, its colour, where its panels are. A scenario starts from
    // nothing, and keeps what it changes beside its images.
    webfront::services::PreferencesOptions kept;
    kept.name = "voxelkit";
    if (!options.script.empty()) {
        kept.directory = std::filesystem::path(options.recordDirectory.empty() ? "." : options.recordDirectory) / "state";
        std::error_code ignored;
        std::filesystem::remove(kept.directory / "voxelkit.preferences.json", ignored);
    }
    const webfront::services::Preferences<App> preferences{app, std::move(kept)};
    Satellites satellites{app, desk, page};
    installCommands(app, *backend, page, shared, satellites, [&desk](bool on) { desk.fullscreen(on); }, [&desk] { desk.uncover(); });
    app.start();
    const auto port = ServerOnly::port();
    if (port.empty()) {
        std::cerr << "The interface could not be served.\n";
        return 1;
    }

    gfx::AttachOptions attach;
    attach.capabilities = desk.request();
    satellites.serveFrom("http://127.0.0.1:" + port);
    attach.url = "http://127.0.0.1:" + port + "/index.html";
    attach.proofs = app.viewProofs();
    auto attaching = gfx::attachDesktop(window->interfaceLoop().executor(), window, std::move(attach));
    while (attaching.wait_for(0s) != std::future_status::ready) pumpFor(*window, 5ms);
    auto attached = attaching.get();
    if (!attached) {
        std::cerr << "The window lends no surface: " << attached.error().message << '\n';
        return 1;
    }
    const auto session = std::make_shared<gfx::Session>(std::move(*attached));
    desk.granted(session->selection().configuration);
    {
        const std::scoped_lock lock{shared.mutex};
        shared.session = session;
    }
    window->routeInputs({.router = &router, .synchronize = [&regions] { return regions.synchronize(); }});
    if (!options.input.empty()) backend->open(options.input, options.dataset, options.rawSize, options.rawType);

    int status = 0;
    {
        Loop loop{session->surface(), *backend, *queue, desk, options.script.empty()};
        if (!options.script.empty())
            status = Scenario{*window, desk, *backend, options.recordDirectory.empty() ? "." : options.recordDirectory, [&satellites] { satellites.service(); }}.play(options.script);
        else
            while (!window->closed()) {
                pumpFor(*window, 20ms);
                satellites.service();
            }
        satellites.end();
        window->routeInputs({});
        window->close();
        window->pump();
        loop.stop();
    }
    app.shutdown();
    {
        const std::scoped_lock lock{shared.mutex};
        shared.session.reset();
    }
    static_cast<void>(session->awaitIdle(3s));
    return status;
}

}  // namespace voxelkit::viewer

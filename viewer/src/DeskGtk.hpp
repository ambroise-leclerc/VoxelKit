#pragma once
// The window on Linux: GTK 4 and WebKitGTK 6, through WebFront. GTK has no widget that a swapchain presents into: the window shows
// the images the engine hands it, shared as DMA-BUF without a copy when the display proves it imports them, copied otherwise. The
// page is drawn over them.
#include "Backend.hpp"

#include <webfront/components/graphics/Desktop.hpp>
#include <webfront/components/graphics/ImageSink.hpp>
#include <webfront/components/graphics/Session.hpp>
#include <webfront/frontend/WebKitGTKSurface.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace voxelkit::viewer {

namespace gfx = webfront::graphics;
using Window = webfront::frontend::gtksurface::Window;

class Desk {
   public:
    /// The keys held come with each input of the scene: nothing reads the keyboard.
    static constexpr bool readsKeys = false;
    static int heldKeys(void*) { return 0; }
    /// Nothing to tell the system of the thread that draws.
    static void drawingThread() {}

    /// Throws when no window can be made.
    static std::shared_ptr<Window> create(const std::string& title, int width, int height) {
        webfront::frontend::gtksurface::Options options;
        options.title = title;
        options.width = width;
        options.height = height;
        options.layout = webfront::frontend::gtksurface::Layout::overlay;
        options.darkTheme = true;  // the application is dark, and so are its title bar and what the page is told
        return Window::create(options);
    }
    explicit Desk(std::shared_ptr<Window> w) : window(std::move(w)) {}

    /// The panels of the page stay in the window: one of their own is not made here yet.
    static constexpr bool detaches = false;
    [[nodiscard]] static gfx::Request satelliteRequest() { return {}; }
    [[nodiscard]] static std::shared_ptr<Window> satellite(const std::string&, int, int) { return nullptr; }

    /// GTK keeps the window all but transparent while `prepare()` proves the display: there is nothing to cover.
    void cover() const {}
    void uncover() const {}

    /// Shows the window, proves that the display imports the images of the engine and that the page lets the scene through.
    /// Not empty: why the viewer cannot run here. A display that does not import the images is not a reason: they are copied.
    std::string prepare(Backend& backend) {
        using namespace std::chrono_literals;
        window->holdSurface(true);  // the surface is made once the presentation is chosen
        window->show();
        // GTK has its renderer once the window has drawn.
        for (const auto limit = Clock::now() + 10s; Clock::now() < limit && !window->closed() && (window->pictureSize().first <= 0 || window->environment().renderer.empty());) settle(20ms);
        if (const auto why = proveSharing(backend); !why.empty()) std::cerr << "voxelkit: the images are copied to the window, not shared with it: " << why << '\n';
        const auto proof = window->qualifyOverlay();
        if (!proof) return proof.error();
        window->holdSurface(false);
        return {};
    }
    [[nodiscard]] gfx::Request request() const {
        const gfx::Configuration copied{gfx::Composition::overlay, gfx::Presentation::cpuImageCopy, gfx::InputRouting::regions};
        if (!shares) return {.preferred = copied, .fallbacks = {}};
        return {.preferred = {gfx::Composition::overlay, gfx::Presentation::imageImport, gfx::InputRouting::regions}, .fallbacks = {copied}};
    }
    /// What the session granted of `request()`.
    void granted(const gfx::Configuration& configuration) { shares = configuration.presentation == gfx::Presentation::imageImport; }

    /// Where the engine puts a frame, from what the window lent (its sink of images): the thread that draws calls this.
    [[nodiscard]] Present present(void* handle) const {
        auto* sink = static_cast<gfx::ImageSink*>(handle);
        Present out;
        if (shares)
            out.share = [sink](const SharedImage& image, std::function<void()> released) {
                gfx::DmabufImage given{.width = image.width, .height = image.height, .fourcc = image.format.fourcc, .modifier = image.format.modifier, .planes = {}, .premultiplied = true};
                for (const auto& plane : image.planes) given.planes.push_back({plane.descriptor, plane.offset, plane.stride});
                return sink->presentDmabuf(given, std::move(released)).has_value();
            };
        else
            out.copy = [sink](std::uint32_t width, std::uint32_t height, std::size_t stride, const std::uint8_t* pixels) {
                return sink->presentCpu({.width = width, .height = height, .stride = stride, .pixels = pixels}).has_value();
            };
        return out;
    }

    void fullscreen(bool on) { window->setFullscreen(on); }

    /// What the window shows, page included, as its renderer composes it: R G B.
    std::expected<void, std::string> picture(int& width, int& height, std::string& rgb) const {
        const auto content = window->renderContent(std::chrono::seconds(2));
        if (!content) return std::unexpected(content.error());
        width = content->width;
        height = content->height;
        const auto count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
        if (count == 0 || content->pixels.size() < count * 4) return std::unexpected(std::string("the window is empty"));
        rgb.resize(count * 3);
        for (std::size_t n = 0; n < count; ++n) {
            rgb[n * 3] = static_cast<char>(content->pixels[n * 4 + 2]);
            rgb[n * 3 + 1] = static_cast<char>(content->pixels[n * 4 + 1]);
            rgb[n * 3 + 2] = static_cast<char>(content->pixels[n * 4]);
        }
        return {};
    }

   private:
    using Clock = std::chrono::steady_clock;

    void settle(std::chrono::milliseconds during) const {
        for (const auto until = Clock::now() + during; Clock::now() < until;)
            if (!window->pump()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    /// Has the engine draw a small image in each format it has in common with the display, until GTK imports one and shows
    /// what the engine wrote. Empty: the frames are shared in that format. Else why they are not.
    std::string proveSharing(Backend& backend) {
        std::string why;
        for (std::size_t choice = 0;; ++choice) {
            bool more = false;
            const auto proved = window->validateImport([&](const std::vector<gfx::DmabufFormat>& accepted) -> std::expected<Window::Probe, std::string> {
                std::vector<SharedFormat> offered;
                for (const auto& format : accepted) offered.push_back({format.fourcc, format.modifier});
                std::string refusal;
                const auto formats = backend.sharedFormats(offered, refusal);
                if (choice >= formats.size()) return std::unexpected(refusal.empty() ? std::string("the card and the display have no other layout of image in common") : refusal);
                more = choice + 1 < formats.size();
                SharedProbe drawn;
                if (!backend.shareProbe(formats[choice], drawn, refusal)) return std::unexpected(refusal);
                Window::Probe probe;
                probe.image = {.width = drawn.image.width, .height = drawn.image.height, .fourcc = drawn.image.format.fourcc, .modifier = drawn.image.format.modifier, .planes = {}, .premultiplied = true};
                for (const auto& plane : drawn.image.planes) probe.image.planes.push_back({plane.descriptor, plane.offset, plane.stride});
                probe.centre = drawn.colour;
                probe.released = std::move(drawn.released);
                return probe;
            });
            if (proved) {
                shares = true;
                return {};
            }
            why = proved.error();
            if (!more) return why;
        }
    }

    std::shared_ptr<Window> window;
    bool shares{false};  ///< The frames are shared with the window; else their pixels are copied.
};

}  // namespace voxelkit::viewer

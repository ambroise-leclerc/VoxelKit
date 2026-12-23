#pragma once
// The window on Windows: Win32 and WebView2, through WebFront. The window lends itself (an HWND): the engine presents into it with a
// Vulkan swapchain, and the page is composed over it.
#include "Backend.hpp"

#include <webfront/components/graphics/Desktop.hpp>
#include <webfront/components/graphics/Session.hpp>
#include <webfront/frontend/WebView2Surface.hpp>

#include <chrono>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace voxelkit::viewer {

namespace gfx = webfront::graphics;
using Window = webfront::frontend::win32surface::Window;

class Desk {
   public:
    /// Throws when no window can be made. `title` is ASCII.
    static std::shared_ptr<Window> create(const std::string& title, int width, int height) {
        webfront::frontend::win32surface::Options options;
        options.title.assign(title.begin(), title.end());
        options.width = width;
        options.height = height;
        options.layout = webfront::frontend::win32surface::Layout::overlay;
        options.background = 0x070910;  // of the page, so that the window is the application's from its first image
        return Window::create(options);
    }
    explicit Desk(std::shared_ptr<Window> w) : window(std::move(w)) {}

    /// Shows the window and proves that the page lets the scene through. Not empty: why the viewer cannot run here.
    /// WebFront measures it on the screen, in a few pixels: the rest of the window keeps the background asked for.
    std::string prepare() {
        using Clock = std::chrono::steady_clock;
        window->holdSurface(true);
        window->show();
        for (const auto until = Clock::now() + std::chrono::milliseconds(150); Clock::now() < until;)
            if (!window->pump()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (const auto proof = window->qualifyOverlay(); !proof) return proof.error();
        window->holdSurface(false);
        return {};
    }
    [[nodiscard]] static gfx::Request request() { return {.preferred = {gfx::Composition::overlay, gfx::Presentation::nativeTarget, gfx::InputRouting::regions}, .fallbacks = {}}; }
    /// Where the engine puts a frame, from what the window lent: its thread calls this.
    static Present present(void* handle) {
        Present out;
        out.window = handle;
        return out;
    }

    void fullscreen(bool on) {
        const HWND handle = window->nativeWindow();
        if (!handle || on == full) return;
        if (on) {
            MONITORINFO monitor{};
            monitor.cbSize = sizeof(MONITORINFO);
            if (!GetWindowPlacement(handle, &placement) || !GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor)) return;
            style = GetWindowLongPtrW(handle, GWL_STYLE);
            SetWindowLongPtrW(handle, GWL_STYLE, style & ~static_cast<LONG_PTR>(WS_OVERLAPPEDWINDOW));
            const RECT& r = monitor.rcMonitor;
            SetWindowPos(handle, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        } else {
            SetWindowLongPtrW(handle, GWL_STYLE, style);
            SetWindowPlacement(handle, &placement);
            SetWindowPos(handle, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
        full = on;
    }
    /// What the window shows, page included, as the screen has it: R G B. The window must be visible and uncovered.
    std::expected<void, std::string> picture(int& width, int& height, std::string& rgb) const {
        const HWND handle = window->nativeWindow();
        RECT client{};
        POINT corner{0, 0};
        // In pixels of the screen, whatever the scale this thread was given.
        const auto before_ = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        const bool placed = handle && GetClientRect(handle, &client) && ClientToScreen(handle, &corner);
        if (!placed) {
            SetThreadDpiAwarenessContext(before_);
            return std::unexpected(std::string("the window has no surface to read"));
        }
        width = client.right;
        height = client.bottom;
        if (width <= 0 || height <= 0) {
            SetThreadDpiAwarenessContext(before_);
            return std::unexpected(std::string("the window is empty"));
        }
        const HDC screen = GetDC(nullptr);
        const HDC memory = CreateCompatibleDC(screen);
        const HBITMAP bitmap = CreateCompatibleBitmap(screen, width, height);
        const HGDIOBJ before = SelectObject(memory, bitmap);
        const bool copied = BitBlt(memory, 0, 0, width, height, screen, corner.x, corner.y, SRCCOPY | CAPTUREBLT) != 0;
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = width;
        info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        std::vector<unsigned char> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
        SelectObject(memory, before);
        const bool read = copied && GetDIBits(screen, bitmap, 0, static_cast<UINT>(height), pixels.data(), &info, DIB_RGB_COLORS) != 0;
        DeleteObject(bitmap);
        DeleteDC(memory);
        ReleaseDC(nullptr, screen);
        SetThreadDpiAwarenessContext(before_);
        if (!read) return std::unexpected(std::string("the screen cannot be read"));
        rgb.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
        for (std::size_t n = 0, count = rgb.size() / 3; n < count; ++n) {
            rgb[n * 3] = static_cast<char>(pixels[n * 4 + 2]);
            rgb[n * 3 + 1] = static_cast<char>(pixels[n * 4 + 1]);
            rgb[n * 3 + 2] = static_cast<char>(pixels[n * 4]);
        }
        return {};
    }

   private:
    std::shared_ptr<Window> window;
    bool full{false};
    LONG_PTR style{0};
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
};

}  // namespace voxelkit::viewer

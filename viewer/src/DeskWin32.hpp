#pragma once
// The window on Windows: Win32 and WebView2, through WebFront. The window lends itself (an HWND): the engine presents into it with a
// Vulkan swapchain, and the page is composed over it.
#include "Backend.hpp"

#include <webfront/components/graphics/Desktop.hpp>
#include <webfront/components/graphics/Session.hpp>
#include <webfront/frontend/WebView2Surface.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <expected>
#include <filesystem>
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
    /// The pointers and wheels of the scene come without the keys held with them: they are read from the keyboard itself.
    static constexpr bool readsKeys = true;
    /// 1 shift, 2 control, 4 alt; none when the window that lent `native` is not the one the user types in.
    static int heldKeys(void* native) {
        if (GetForegroundWindow() != GetAncestor(static_cast<HWND>(native), GA_ROOT)) return 0;
        const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
        return (down(VK_SHIFT) ? 1 : 0) | (down(VK_CONTROL) ? 2 : 0) | (down(VK_MENU) ? 4 : 0);
    }
    /// The window counts in pixels of its monitor; a thread that does not is given a surface of another size, stretched to fit.
    static void drawingThread() { SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); }

    /// Throws when no window can be made. `title` is ASCII.
    static std::shared_ptr<Window> create(const std::string& title, int width, int height) {
        webfront::frontend::win32surface::Options options;
        options.title.assign(title.begin(), title.end());
        options.width = width;
        options.height = height;
        options.layout = webfront::frontend::win32surface::Layout::overlay;
        options.background = 0x070910;  // of the page, so that the window is the application's from its first image
        // A folder that stays: WebFront keeps there the proof of `qualifyOverlay()`, and the next starts measure nothing.
        wchar_t local[MAX_PATH]{};
        if (const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH); length > 0 && length < MAX_PATH)
            options.profileFolder = std::filesystem::path(local) / "VoxelKit" / "WebView2";
        return Window::create(options);
    }
    explicit Desk(std::shared_ptr<Window> w) : window(std::move(w)) {}

    ~Desk() {
        if (const HWND cover = covering.exchange(nullptr)) DestroyWindow(cover);
    }
    Desk(const Desk&) = delete;
    Desk& operator=(const Desk&) = delete;

    /// Shows the window and proves that the page lets the scene through. Not empty: why the viewer cannot run here.
    /// WebFront proves it once for a configuration of the machine, by painting small squares of test colours in the window and
    /// reading two points of them on the screen. They are not for the user to see: `cover()` hides them. The next starts take
    /// the proof back from the profile folder, and nothing is painted.
    std::string prepare(Backend&) {
        window->holdSurface(true);
        window->show();
        settle(std::chrono::milliseconds(60));
        auto proof = window->qualifyOverlay();
        if (!proof && covering.load()) {
            // The measure may read elsewhere than this cover expects: once more, in plain sight.
            DestroyWindow(covering.exchange(nullptr));
            settle(std::chrono::milliseconds(300));
            proof = window->qualifyOverlay();
        }
        if (!proof) return proof.error();
        window->holdSurface(false);
        return {};
    }
    /// The page is drawn: the cover fades. Any thread.
    void uncover() const {
        if (const HWND cover = covering.load()) PostMessageW(cover, fadeMessage, 0, 0);
    }
    [[nodiscard]] static gfx::Request request() { return {.preferred = {gfx::Composition::overlay, gfx::Presentation::nativeTarget, gfx::InputRouting::regions}, .fallbacks = {}}; }
    /// What the session granted of `request()`: there is one way to present here.
    static void granted(const gfx::Configuration&) {}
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

    /// Shows the window under a cover of the colour of the application, with its name: what the user sees from the first instant
    /// until the page is drawn. It is open only at the two points qualifyOverlay() reads, three pixels wide.
    void cover() {
        window->show();
        coverWindow();
    }

   private:
    static constexpr UINT fadeMessage = WM_APP + 71;
    static constexpr UINT_PTR fadeTimer = 1, lateTimer = 2;

    void settle(std::chrono::milliseconds during) const {
        using Clock = std::chrono::steady_clock;
        for (const auto until = Clock::now() + during; Clock::now() < until;)
            if (!window->pump()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    static LRESULT CALLBACK coverProcedure(HWND handle, UINT message, WPARAM wParam, LPARAM lParam) {
        switch (message) {
            case WM_PAINT: {
                PAINTSTRUCT paint{};
                const HDC context = BeginPaint(handle, &paint);
                RECT all{};
                GetClientRect(handle, &all);
                const HBRUSH back = CreateSolidBrush(RGB(7, 9, 16));
                FillRect(context, &all, back);
                DeleteObject(back);
                const int height = static_cast<int>(GetDpiForWindow(handle)) * 30 / 96;
                const HFONT font = CreateFontW(-height, 0, 0, 0, FW_LIGHT, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
                const HGDIOBJ before = SelectObject(context, font);
                SetBkMode(context, TRANSPARENT);
                SetTextColor(context, RGB(150, 162, 186));
                DrawTextW(context, L"VoxelKit", -1, &all, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
                SelectObject(context, before);
                DeleteObject(font);
                EndPaint(handle, &paint);
                return 0;
            }
            case WM_ERASEBKGND: return 1;
            case WM_NCHITTEST: return HTTRANSPARENT;
            case fadeMessage:
                SetTimer(handle, fadeTimer, 16, nullptr);
                return 0;
            case WM_TIMER: {
                if (wParam == lateTimer) {  // nothing came to lift it
                    KillTimer(handle, lateTimer);
                    SetTimer(handle, fadeTimer, 16, nullptr);
                    return 0;
                }
                const auto left = static_cast<int>(GetWindowLongPtrW(handle, GWLP_USERDATA)) - 24;
                if (left <= 0) {
                    KillTimer(handle, fadeTimer);
                    DestroyWindow(handle);
                    return 0;
                }
                SetWindowLongPtrW(handle, GWLP_USERDATA, left);
                SetLayeredWindowAttributes(handle, 0, static_cast<BYTE>(left), LWA_ALPHA);
                return 0;
            }
            default: return DefWindowProcW(handle, message, wParam, lParam);
        }
    }
    /// A window over the client area, owned by the application's so that it stays above it, open where `qualifyOverlay()` reads
    /// the screen: 30 logical units from the top left corner, and 60 from the right edge at mid height.
    void coverWindow() {
        const HWND top = window->nativeWindow();
        if (!top) return;
        const auto before = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        static const ATOM registered = [] {
            WNDCLASSEXW kind{};
            kind.cbSize = sizeof kind;
            kind.lpfnWndProc = coverProcedure;
            kind.hInstance = GetModuleHandleW(nullptr);
            kind.lpszClassName = L"VoxelKitCover";
            return RegisterClassExW(&kind);
        }();
        RECT client{};
        POINT corner{0, 0};
        if (registered && GetClientRect(top, &client) && ClientToScreen(top, &corner) && client.right > 0 && client.bottom > 0) {
            const HWND handle = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"VoxelKitCover", L"", WS_POPUP, corner.x, corner.y, client.right, client.bottom, top, nullptr,
                                                GetModuleHandleW(nullptr), nullptr);
            if (handle) {
                const double scale = static_cast<double>(GetDpiForWindow(top)) / 96.0;
                const int controlAt = static_cast<int>(30 * scale), sceneX = (std::max)(20, static_cast<int>(client.right) - static_cast<int>(60 * scale)), sceneY = static_cast<int>(client.bottom) / 2;
                const HRGN shape = CreateRectRgn(0, 0, client.right, client.bottom);
                for (const auto& [x, y] : {std::pair{controlAt, controlAt}, std::pair{sceneX, sceneY}}) {
                    const HRGN hole = CreateRectRgn(x - 1, y - 1, x + 2, y + 2);
                    CombineRgn(shape, shape, hole, RGN_DIFF);
                    DeleteObject(hole);
                }
                SetWindowRgn(handle, shape, FALSE);  // the window owns the region from here
                SetWindowLongPtrW(handle, GWLP_USERDATA, 255);
                SetLayeredWindowAttributes(handle, 0, 255, LWA_ALPHA);
                SetTimer(handle, lateTimer, 12000, nullptr);
                ShowWindow(handle, SW_SHOWNOACTIVATE);
                UpdateWindow(handle);
                covering = handle;
            }
        }
        SetThreadDpiAwarenessContext(before);
    }

    std::shared_ptr<Window> window;
    mutable std::atomic<HWND> covering{nullptr};
    bool full{false};
    LONG_PTR style{0};
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
};

}  // namespace voxelkit::viewer
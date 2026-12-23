module;
#include "Backend.hpp"
export module voxelkit.viewer:engine;

import std;

export namespace voxelkit::viewer {

using Vec4f = std::array<float, 4>;

/// The same structures as in shaders/frame.glsl (std140, only vectors of four).
struct GpuView {
    Vec4f rect{}, shape{}, origin{}, right{}, down{}, forward{}, tint{};
};
struct FrameData {
    Vec4f size{}, extent{}, window{}, look{}, blend{}, cutCentre{}, cutX{}, cutY{}, cutZ{}, flags{}, counts{}, sector{}, angles{}, apex{};
    std::array<GpuView, 4> views{};
    std::array<Vec4f, 48> panels{};
};
/// One stroke over the views: see shaders/paint.comp.
struct Stroke {
    Vec4f a{}, colour{}, c{}, clip{};
};

/// What a frame is made of. A view whose image is still right is not drawn again.
struct Draw {
    FrameData frame;
    std::array<bool, 4> render{};
    bool compose{true};  ///< The views moved or one was drawn: the scene under the glass is put together again.
    std::span<const Stroke> strokes;
};

/// The Vulkan device and the passes of a frame. One thread uses it.
class Engine {
   public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    /// Empty when the engine can run, else why it cannot.
    [[nodiscard]] std::string start();
    [[nodiscard]] std::string deviceName() const;
    [[nodiscard]] std::uint64_t memory() const;      ///< Bytes of the largest heap of the card.
    [[nodiscard]] std::uint32_t largestSide() const;  ///< Of a texture of three dimensions.
    [[nodiscard]] bool sixteenBits() const;           ///< Samples of 16 bits can be shown smoothly.

    /// Makes room for a volume: one texture, or two when it has several instants. The samples are one or two bytes each.
    [[nodiscard]] std::expected<void, std::string> setVolume(std::array<std::uint32_t, 3> size, bool sixteen, bool two);
    /// The samples of one instant, into the first or the second texture.
    [[nodiscard]] std::expected<void, std::string> upload(int slot, std::span<const std::byte> texels);
    void setPalettes(std::span<const std::uint32_t> colours, std::uint32_t rows);  ///< Rows of 256 colours, R G B A.
    void releaseWindow();
    /// For a window that shows the images it is handed: see `Backend::sharedFormats` and `Backend::shareProbe`.
    [[nodiscard]] std::vector<SharedFormat> sharedFormats(const std::vector<SharedFormat>& accepted, std::string& why);
    [[nodiscard]] bool shareProbe(const SharedFormat& format, SharedProbe& probe, std::string& why);

    /// Draws and shows the image; waits for the card. An error is a reason to show, not the end.
    [[nodiscard]] std::expected<void, std::string> render(const Draw& draw, std::uint32_t width, std::uint32_t height, const Present& present);
    /// The last image without the page, R G B A.
    [[nodiscard]] std::vector<std::uint8_t> readImage(std::uint32_t& width, std::uint32_t& height);
    [[nodiscard]] double lastMs() const;  ///< What the card took for the last frame.

   private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}  // namespace voxelkit::viewer

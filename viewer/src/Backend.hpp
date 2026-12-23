#pragma once
// What the window and the interface see of the engine: ordinary C++, without a module. The unit that includes WebFront is
// compiled apart from the modules, and this header is the only bridge.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace voxelkit::viewer {

/// A format in which an image is shared with the window: a fourcc of DRM and its modifier.
struct SharedFormat {
    std::uint32_t fourcc{0};
    std::uint64_t modifier{0};
};

/// An image of the engine that the window shows without a copy: a DMA-BUF. The descriptors stay the engine's.
struct SharedImage {
    struct Plane {
        int descriptor{-1};
        std::uint32_t offset{0}, stride{0};
    };
    std::uint32_t width{0}, height{0};
    SharedFormat format;
    std::vector<Plane> planes;
};

/// A small image of one colour, drawn by the engine for a window that proves it can show a shared image.
struct SharedProbe {
    SharedImage image;
    std::uint32_t colour{0};         ///< Of every pixel: B G R A, in the bytes of a word.
    std::function<void()> released;  ///< To call once, when nothing reads the image any more.
};

/// Where a frame goes. On Windows the window lends itself: the engine presents into `window` (an HWND) with a swapchain. On
/// Linux the window shows the images it is handed: `share` takes one without a copy and calls `released` when it no longer reads
/// it, `copy` takes pixels (B G R A) that it copies. Both say whether the window took the image.
struct Present {
    void* window{nullptr};
    std::function<bool(const SharedImage& image, std::function<void()> released)> share;
    std::function<bool(std::uint32_t width, std::uint32_t height, std::size_t stride, const std::uint8_t* pixels)> copy;
};

struct PointerInput {
    enum class Kind { down, move, up, cancel, wheel, pinch, twist, leave } kind{Kind::move};
    std::uint64_t contact{0};
    double x{0}, y{0};    ///< Pixels.
    double dx{0}, dy{0};  ///< Of a wheel; `dx` is the growth of a pinch.
    std::uint32_t buttons{0};
    bool touch{false};
};

/// A panel of the page under which the scene shows through glass; in CSS pixels.
struct PagePanel {
    float x{0}, y{0}, width{0}, height{0}, radius{0}, blur{1}, refraction{18}, opacity{1};
    float red{0}, green{0}, blue{0}, strength{0};
};

/// Where the page wants a view of the volume; in CSS pixels. `kind` 0 is the volume in space, 1 to 3 the three cuts.
struct PageView {
    float kind{0}, x{0}, y{0}, width{0}, height{0}, radius{0};
};

struct VolumeSummary {
    std::string name, format, source, unit, sample, credit;
    double sizeX{0}, sizeY{0}, sizeZ{0}, instants{1};
    double spacingX{1}, spacingY{1}, spacingZ{1}, frameSeconds{0};
    double extentX{1}, extentY{1}, extentZ{1};  ///< Of the box that holds it, in its unit.
    double lowest{0}, highest{1};  ///< Physical values at the two ends of the window's range.
    double bytes{0}, reducedBy{1};
    bool sector{false};
    std::vector<float> histogram;
    std::vector<std::pair<std::string, std::string>> facts;
    std::vector<std::string> datasets;  ///< The other volumes of the same file.
};

struct CatalogueEntry {
    std::string id, title, place, description, format, licence, credit, kind, modality;
    double megabytes{0}, instants{1};
    bool here{false};  ///< Already on this machine, or made by the program.
    std::vector<std::string> tags;
};

struct FileEntry {
    std::string name, path;
    bool directory{false}, volume{false};
    double size{0};
};

struct ViewSettings {
    int render{0};          ///< Of the volume in space: 0 density, 1 the brightest along the ray, 2 a surface
    int palette{0};         ///< The colormap of the volume in space: a row of `Backend::colormaps()`.
    int clip{0};            ///< 0 the whole volume, 1 cut open by the first plane, 2 only its slab
    int slicePalette{0};    ///< The colormap of the cuts, which is not that of the volume in space: a row, as `palette`.
    double low{0}, high{1};  ///< The window, as parts of the range of the samples.
    double gamma{1}, density{1}, shade{0.6}, surface{0.35};
    double thicknessA{0}, thicknessB{0}, thicknessC{0};  ///< Of each cut, in the unit of the volume; 0 is one sample.
    int modeA{0}, modeB{0}, modeC{0};                    ///< 0 the mean, 1 the brightest, 2 the darkest
    bool planes{true};      ///< Show the cuts in the volume.
    bool smooth{true};      ///< Between two instants.
};

/// What changes at every frame, sent to the page as one array of numbers, in this order.
struct Telemetry {
    double time{0}, framesPerSecond{0}, gpuMs{0}, width{0}, height{0}, state{0}, progress{1};
    double instant{0}, instants{1}, playing{0}, rate{0};
    double hoverView{-1}, hoverValid{0}, hoverValue{0}, hoverI{0}, hoverJ{0}, hoverK{0}, hoverX{0}, hoverY{0}, hoverZ{0};
    double cursor{0};  ///< 0 an arrow, 1 a hand, 2 moving, 3 turning, 4 a cross
    double scaleA{1}, scaleB{1}, scaleC{1};  ///< Units of the volume for one CSS pixel of each cut.
    double resolution{1}, samples{0}, presented{0}, tool{0}, selected{0}, low{0}, high{1};
};

/// A colormap to choose: its name and the CSS gradient that shows it.
struct ColormapEntry {
    std::string name, gradient;
};

/// Texts of the annotations: where they are on the screen, in CSS pixels.
struct Label {
    double x{0}, y{0}, visible{0}, id{0}, view{0};
};

struct Annotation {
    double id{0};
    int kind{0};  ///< 0 a mark, 1 a distance, 2 a note, 3 an ellipse, 4 an outline
    int colour{0};
    std::string text;
    double value{0};  ///< A length or an area, in the unit of the volume.
    double mean{0}, lowest{0}, highest{0}, deviation{0}, samples{0};
    double x{0}, y{0}, z{0};  ///< Of its first point, in the unit of the volume.
    std::vector<float> curve;  ///< The mean inside at each instant.
};

/// Writes an image of 8 bits a channel, R G B, as PNG; not empty: why it could not.
[[nodiscard]] std::string savePicture(const std::string& path, int width, int height, const std::string& rgb);

class Backend {
   public:
    virtual ~Backend() = default;
    /// Never null; `why` is not empty when no engine can run.
    [[nodiscard]] static std::unique_ptr<Backend> create(std::string& why);

    // Before the first frame, from the thread that made the engine.
    /// The formats of `accepted` in which the engine can share its images with the window, the best first. Empty: it cannot, and
    /// `why` says so.
    [[nodiscard]] virtual std::vector<SharedFormat> sharedFormats(const std::vector<SharedFormat>& accepted, std::string& why) = 0;
    /// Draws the probe of `format`. The frames are shared in the format of the last probe drawn. False: `why` says what failed.
    [[nodiscard]] virtual bool shareProbe(const SharedFormat& format, SharedProbe& probe, std::string& why) = 0;

    // From the thread that draws.
    [[nodiscard]] virtual std::string deviceName() const = 0;
    virtual void releaseWindow() = 0;
    /// Draws a frame if something changed; false when the image on screen is still right.
    [[nodiscard]] virtual bool frame(std::uint32_t width, std::uint32_t height, double pixelRatio, const Present& present) = 0;

    // From any thread.
    virtual void input(const PointerInput& event) = 0;
    virtual void modifiers(int held) = 0;  ///< 1 shift, 2 control, 4 alt
    virtual void open(const std::string& uri, const std::string& dataset, const std::string& rawSize = {}, const std::string& rawType = {}) = 0;
    virtual void home() = 0;
    virtual void set(const ViewSettings& settings) = 0;
    [[nodiscard]] virtual ViewSettings settings() const = 0;
    virtual void setPanels(std::vector<PagePanel> panels) = 0;
    virtual void setViews(std::vector<PageView> views) = 0;
    virtual void viewpoint(const std::string& name) = 0;  ///< "reset", "front", "side", "top", "fit"
    virtual void preset(const std::string& name) = 0;     ///< "scanner", "angio", "volume", "surface"
    virtual void tool(int tool) = 0;  ///< 0 navigate, 1 window, 2 mark, 3 distance, 4 note, 5 ellipse, 6 outline, 7 turn the cut
    /// The probe: one cut only, placed and turned by hand in the volume in space, as an ultrasound probe is on a body.
    virtual void probe(bool on) = 0;
    [[nodiscard]] virtual std::vector<ColormapEntry> colormaps() const = 0;
    virtual void play(bool playing) = 0;
    virtual void seek(double instant) = 0;
    virtual void rate(double instantsPerSecond) = 0;
    virtual void removeAnnotation(double id) = 0;  ///< 0: all of them.
    virtual void editAnnotation(double id, const std::string& text, int colour) = 0;
    virtual void focusAnnotation(double id) = 0;
    [[nodiscard]] virtual std::string exportAnnotations() = 0;  ///< The path written.
    [[nodiscard]] virtual std::string takePicture() = 0;
    [[nodiscard]] virtual std::vector<CatalogueEntry> catalogue() const = 0;
    virtual void fetch(const std::string& id) = 0;  ///< Brings a volume of the catalogue to this machine if needed, then opens it.
    [[nodiscard]] virtual std::vector<FileEntry> listFiles(const std::string& directory, std::string& absolute) const = 0;
    [[nodiscard]] virtual bool settled() const = 0;

    // Told from the thread that draws, or from a worker.
    std::function<void(const Telemetry&, const std::vector<Label>&)> onFrame;
    std::function<void(const VolumeSummary&)> onVolume;
    std::function<void(const std::vector<Annotation>&)> onAnnotations;
    std::function<void(const std::string& stage, double fraction)> onProgress;
    std::function<void(const std::string& message)> onError;
};

}  // namespace voxelkit::viewer

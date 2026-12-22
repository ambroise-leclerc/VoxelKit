/** @brief Files seen as bytes: a read-only mapping, and a cursor that never reads past the end. */
export module voxelkit:bytes;

import std;
import :core;

export namespace voxelkit::io {

/** @brief Maps a whole file, read-only. A file of several gigabytes costs no memory until its pages are touched. */
[[nodiscard]] Result<Buffer> mapFile(const std::filesystem::path& path);
/** @brief Reads a whole file into memory. */
[[nodiscard]] Result<std::vector<std::byte>> readFile(const std::filesystem::path& path);
[[nodiscard]] Result<void> writeFile(const std::filesystem::path& path, std::span<const std::byte> bytes);

/**
 * @brief Reads integers of either byte order from a span
 *
 * Every access is checked. After a read past the end, `ok()` is false, what was read is zero, and the reader says so
 * once, when it is done: files come from anywhere.
 */
class Cursor {
   public:
    explicit Cursor(std::span<const std::byte> bytes, std::size_t at = 0, bool big = false) : data(bytes), position(at), bigEndian(big) {
        if (at > bytes.size()) good = false;
    }

    [[nodiscard]] bool ok() const { return good; }
    [[nodiscard]] std::size_t at() const { return position; }
    [[nodiscard]] std::size_t left() const { return good ? data.size() - position : 0; }
    void seek(std::size_t to) {
        if (to > data.size()) good = false;
        else position = to;
    }
    void skip(std::size_t count) {
        if (count > left()) good = false;
        else position += count;
    }
    /** @brief Moves forward to a multiple of `alignment`, counted from `base`. */
    void align(std::size_t alignment, std::size_t base = 0) {
        const auto past = (position - base) % alignment;
        if (past) skip(alignment - past);
    }
    [[nodiscard]] std::span<const std::byte> take(std::size_t count) {
        if (count > left()) {
            good = false;
            return {};
        }
        const auto part = data.subspan(position, count);
        position += count;
        return part;
    }
    /** @brief An unsigned integer of 1 to 8 bytes. */
    [[nodiscard]] std::uint64_t uint(std::size_t bytes) {
        const auto part = take(bytes);
        if (part.size() != bytes || bytes > 8) {
            good = false;
            return 0;
        }
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < bytes; ++i) {
            const auto b = static_cast<std::uint64_t>(part[bigEndian ? bytes - 1 - i : i]);
            value |= b << (8 * i);
        }
        return value;
    }
    [[nodiscard]] std::uint8_t u8() { return static_cast<std::uint8_t>(uint(1)); }
    [[nodiscard]] std::uint16_t u16() { return static_cast<std::uint16_t>(uint(2)); }
    [[nodiscard]] std::uint32_t u32() { return static_cast<std::uint32_t>(uint(4)); }
    [[nodiscard]] std::uint64_t u64() { return uint(8); }
    [[nodiscard]] std::int16_t i16() { return static_cast<std::int16_t>(u16()); }
    [[nodiscard]] std::int32_t i32() { return static_cast<std::int32_t>(u32()); }
    [[nodiscard]] std::int64_t i64() { return static_cast<std::int64_t>(u64()); }
    [[nodiscard]] float f32() { return std::bit_cast<float>(u32()); }
    [[nodiscard]] double f64() { return std::bit_cast<double>(u64()); }
    /** @brief `count` characters, cut at the first zero. */
    [[nodiscard]] std::string text(std::size_t count) {
        const auto part = take(count);
        std::string out(reinterpret_cast<const char*>(part.data()), part.size());
        if (const auto end = out.find('\0'); end != std::string::npos) out.resize(end);
        return out;
    }
    /** @brief Characters up to a zero, which is consumed. */
    [[nodiscard]] std::string cstring() {
        std::string out;
        while (left() > 0) {
            const auto c = static_cast<char>(u8());
            if (c == '\0') return out;
            out.push_back(c);
        }
        good = false;
        return out;
    }

   private:
    std::span<const std::byte> data;
    std::size_t position{0};
    bool bigEndian{false};
    bool good{true};
};

/** @brief Reverses the bytes of each element of `size` bytes, in place. */
inline void swapBytes(std::span<std::byte> data, std::size_t size) {
    if (size < 2) return;
    for (std::size_t i = 0; i + size <= data.size(); i += size) std::reverse(data.begin() + static_cast<std::ptrdiff_t>(i), data.begin() + static_cast<std::ptrdiff_t>(i + size));
}

}  // namespace voxelkit::io

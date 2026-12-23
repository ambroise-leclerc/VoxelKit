/** @brief What every part of VoxelKit shares: results, bytes that may belong to a mapped file, and a little geometry. */
export module voxelkit:core;

import std;

export namespace voxelkit {

/** @brief Readers return their failure as a sentence; nothing is thrown by the library. */
template <typename T>
using Result = std::expected<T, std::string>;

template <typename... Arguments>
[[nodiscard]] std::unexpected<std::string> fail(std::format_string<Arguments...> text, Arguments&&... arguments) {
    return std::unexpected(std::format(text, std::forward<Arguments>(arguments)...));
}

/**
 * @brief Bytes and what keeps them alive
 *
 * A reader hands the samples of a volume either as a part of a mapped file, which costs no memory and no time, or as a
 * vector it decoded. Both are seen the same way.
 */
struct Buffer {
    std::shared_ptr<const void> owner;
    std::span<const std::byte> bytes;

    [[nodiscard]] static Buffer own(std::vector<std::byte> data) {
        // Not make_shared: GCC 16 takes its control block for another type once it is seen as a `const void`, and warns of it.
        const std::shared_ptr<const std::vector<std::byte>> held(new std::vector<std::byte>(std::move(data)));
        return {held, std::span<const std::byte>(*held)};
    }
};

struct Vec3 {
    double x{0}, y{0}, z{0};
    constexpr Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec3 operator*(double k) const { return {x * k, y * k, z * k}; }
    constexpr Vec3 operator/(double k) const { return {x / k, y / k, z / k}; }
    constexpr Vec3 operator-() const { return {-x, -y, -z}; }
    constexpr Vec3& operator+=(const Vec3& o) { return *this = *this + o; }
    constexpr bool operator==(const Vec3&) const = default;
    [[nodiscard]] constexpr double operator[](std::size_t i) const { return i == 0 ? x : i == 1 ? y : z; }
};
[[nodiscard]] constexpr double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
[[nodiscard]] constexpr Vec3 cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
[[nodiscard]] inline double length(const Vec3& a) { return std::sqrt(dot(a, a)); }
[[nodiscard]] inline Vec3 normalize(const Vec3& a) {
    const double l = length(a);
    return l > 0 ? a / l : Vec3{0, 0, 1};
}
[[nodiscard]] constexpr Vec3 scale(const Vec3& a, const Vec3& b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }

/** @brief A rotation. `rotate` turns a vector; the product applies the right-hand side first. */
struct Quat {
    double w{1}, x{0}, y{0}, z{0};

    [[nodiscard]] static Quat about(const Vec3& axis, double angle) {
        const auto a = normalize(axis);
        const double s = std::sin(angle / 2);
        return {std::cos(angle / 2), a.x * s, a.y * s, a.z * s};
    }
    [[nodiscard]] constexpr Quat operator*(const Quat& o) const {
        return {w * o.w - x * o.x - y * o.y - z * o.z, w * o.x + x * o.w + y * o.z - z * o.y, w * o.y - x * o.z + y * o.w + z * o.x, w * o.z + x * o.y - y * o.x + z * o.w};
    }
    [[nodiscard]] constexpr Quat conjugate() const { return {w, -x, -y, -z}; }
    [[nodiscard]] constexpr Vec3 rotate(const Vec3& v) const {
        const Vec3 u{x, y, z};
        const Vec3 t = cross(u, v) * 2.0;
        return v + t * w + cross(u, t);
    }
    [[nodiscard]] Quat normalized() const {
        const double l = std::sqrt(w * w + x * x + y * y + z * z);
        return l > 0 ? Quat{w / l, x / l, y / l, z / l} : Quat{};
    }
    /** @brief The rotation whose columns are the three axes, which must be orthonormal and right-handed. */
    [[nodiscard]] static Quat fromAxes(const Vec3& a, const Vec3& b, const Vec3& c) {
        const double trace = a.x + b.y + c.z;
        Quat q;
        if (trace > 0) {
            const double s = std::sqrt(trace + 1) * 2;
            q = {s / 4, (b.z - c.y) / s, (c.x - a.z) / s, (a.y - b.x) / s};
        } else if (a.x > b.y && a.x > c.z) {
            const double s = std::sqrt(1 + a.x - b.y - c.z) * 2;
            q = {(b.z - c.y) / s, s / 4, (b.x + a.y) / s, (c.x + a.z) / s};
        } else if (b.y > c.z) {
            const double s = std::sqrt(1 + b.y - a.x - c.z) * 2;
            q = {(c.x - a.z) / s, (b.x + a.y) / s, s / 4, (c.y + b.z) / s};
        } else {
            const double s = std::sqrt(1 + c.z - a.x - b.y) * 2;
            q = {(a.y - b.x) / s, (c.x + a.z) / s, (c.y + b.z) / s, s / 4};
        }
        return q.normalized();
    }
};
/** @brief The shortest way from one rotation to another, `t` of it. */
[[nodiscard]] inline Quat slerp(const Quat& from, Quat to, double t) {
    double c = from.w * to.w + from.x * to.x + from.y * to.y + from.z * to.z;
    if (c < 0) to = {-to.w, -to.x, -to.y, -to.z}, c = -c;
    if (c > 0.9995) return Quat{std::lerp(from.w, to.w, t), std::lerp(from.x, to.x, t), std::lerp(from.y, to.y, t), std::lerp(from.z, to.z, t)}.normalized();
    const double angle = std::acos(c), s = std::sin(angle);
    const double a = std::sin((1 - t) * angle) / s, b = std::sin(t * angle) / s;
    return {from.w * a + to.w * b, from.x * a + to.x * b, from.y * a + to.y * b, from.z * a + to.z * b};
}

}  // namespace voxelkit

module voxelkit;

import std;
import :core;
import :deflate;

namespace voxelkit::io {

namespace {
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

constexpr std::array<u16, 29> lengthBase{3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr std::array<u8, 29> lengthExtra{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::array<u16, 30> distanceBase{1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr std::array<u8, 30> distanceExtra{0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

constexpr auto crcTable = [] {
    std::array<u32, 256> table{};
    for (u32 n = 0; n < 256; ++n) {
        u32 c = n;
        for (int k = 0; k < 8; ++k) c = (c & 1U) ? 0xEDB88320U ^ (c >> 1) : c >> 1;
        table[n] = c;
    }
    return table;
}();

constexpr u32 reverseBits(u32 code, u32 length) {
    u32 out = 0;
    for (u32 i = 0; i < length; ++i) out |= ((code >> i) & 1U) << (length - 1 - i);
    return out;
}

/// The bits of the stream, least significant first.
class Bits {
   public:
    explicit Bits(std::span<const std::byte> input) : data(input) {}

    /// At least `count` bits in the buffer; past the end they are zeros, and `overrun` remembers it.
    void need(u32 count) {
        while (filled < count) {
            if (position < data.size()) buffer |= static_cast<u64>(data[position++]) << filled;
            else ++missing;
            filled += 8;
        }
    }
    [[nodiscard]] u32 peek(u32 count) {
        need(count);
        return static_cast<u32>(buffer & ((u64{1} << count) - 1));
    }
    void drop(u32 count) {
        buffer >>= count;
        filled -= count;
    }
    [[nodiscard]] u32 take(u32 count) {
        if (count == 0) return 0;
        const u32 value = peek(count);
        drop(count);
        return value;
    }
    void toByte() { drop(filled % 8); }
    /// True when more bits were asked for than the input holds.
    [[nodiscard]] bool overrun() const { return missing * 8 > filled; }
    /// Where the next whole byte is, once the buffer is given back.
    [[nodiscard]] std::size_t bytePosition() const { return position - std::min<std::size_t>(position, (filled / 8) - std::min<u32>(filled / 8, missing)); }
    void seekBytes(std::size_t to) {
        position = std::min(to, data.size());
        buffer = 0;
        filled = 0;
        missing = 0;
    }
    [[nodiscard]] std::span<const std::byte> all() const { return data; }

   private:
    std::span<const std::byte> data;
    std::size_t position{0};
    u64 buffer{0};
    u32 filled{0};
    u32 missing{0};
};

constexpr u32 fastBits = 10;

struct Huffman {
    std::array<u16, 16> count{};
    std::array<u16, 288> symbol{};
    std::array<u32, 1U << fastBits> fast{};  ///< length << 16 | symbol; zero when the code is longer than the table.

    [[nodiscard]] bool build(std::span<const u8> lengths) {
        count.fill(0);
        fast.fill(0);
        for (const auto l : lengths) ++count[l];
        count[0] = 0;
        int left = 1;
        for (std::size_t l = 1; l < 16; ++l) {
            left = left * 2 - count[l];
            if (left < 0) return false;  // more codes than the lengths allow
        }
        std::array<u16, 16> offset{};
        for (std::size_t l = 1; l < 15; ++l) offset[l + 1] = static_cast<u16>(offset[l] + count[l]);
        for (std::size_t s = 0; s < lengths.size(); ++s)
            if (lengths[s]) symbol[offset[lengths[s]]++] = static_cast<u16>(s);
        u32 code = 0;
        std::size_t index = 0;
        for (u32 l = 1; l <= fastBits; ++l) {
            for (u32 i = 0; i < count[l]; ++i, ++code, ++index) {
                const u32 entry = (l << 16) | symbol[index];
                for (u32 at = reverseBits(code, l); at < (1U << fastBits); at += 1U << l) fast[at] = entry;
            }
            code <<= 1;
        }
        return true;
    }

    /// The next symbol, or -1 when the bits are no code.
    [[nodiscard]] int decode(Bits& bits) const {
        if (const u32 entry = fast[bits.peek(fastBits)]) {
            bits.drop(entry >> 16);
            return static_cast<int>(entry & 0xFFFFU);
        }
        int code = 0, first = 0, index = 0;
        for (std::size_t l = 1; l < 16; ++l) {
            code |= static_cast<int>(bits.take(1));
            const int here = count[l];
            if (code - here < first) return symbol[static_cast<std::size_t>(index + (code - first))];
            index += here;
            first += here;
            first <<= 1;
            code <<= 1;
        }
        return -1;
    }
};

struct Output {
    std::vector<std::byte> data;
    std::size_t size{0};
    std::size_t limit{0};

    [[nodiscard]] bool room(std::size_t more) {
        if (size + more > limit) return false;
        if (size + more > data.size()) data.resize(std::max(size + more, data.size() + data.size() / 2 + 65536));
        return true;
    }
};

Result<void> inflateBlocks(Bits& bits, Output& out) {
    static const auto fixed = [] {
        std::pair<Huffman, Huffman> tables;
        std::array<u8, 288> lengths{};
        for (std::size_t s = 0; s < 288; ++s) lengths[s] = s < 144 ? 8 : s < 256 ? 9 : s < 280 ? 7 : 8;
        static_cast<void>(tables.first.build(lengths));
        std::array<u8, 30> distances{};
        distances.fill(5);
        static_cast<void>(tables.second.build(distances));
        return tables;
    }();
    Huffman dynamicLengths, dynamicDistances;
    for (bool last = false; !last;) {
        last = bits.take(1) != 0;
        const u32 type = bits.take(2);
        if (type == 0) {
            bits.toByte();
            const u32 length = bits.take(16), check = bits.take(16);
            if (bits.overrun() || (length ^ 0xFFFFU) != check) return fail("a stored block of the compressed data is damaged");
            if (!out.room(length)) return fail("the compressed data hold more than expected");
            for (u32 i = 0; i < length; ++i) out.data[out.size++] = static_cast<std::byte>(bits.take(8));
            if (bits.overrun()) return fail("the compressed data stop early");
            continue;
        }
        if (type == 3) return fail("the compressed data are damaged");
        const Huffman* lengths = &fixed.first;
        const Huffman* distances = &fixed.second;
        if (type == 2) {
            const u32 literals = bits.take(5) + 257, distancesCount = bits.take(5) + 1, codes = bits.take(4) + 4;
            if (literals > 286 || distancesCount > 30) return fail("the compressed data are damaged");
            static constexpr std::array<u8, 19> order{16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            std::array<u8, 19> codeLengths{};
            for (u32 i = 0; i < codes; ++i) codeLengths[order[i]] = static_cast<u8>(bits.take(3));
            Huffman codeTable;
            if (!codeTable.build(codeLengths)) return fail("the compressed data are damaged");
            std::array<u8, 286 + 30> all{};
            for (u32 i = 0; i < literals + distancesCount;) {
                const int s = codeTable.decode(bits);
                if (s < 0 || bits.overrun()) return fail("the compressed data are damaged");
                if (s < 16) {
                    all[i++] = static_cast<u8>(s);
                    continue;
                }
                u8 value = 0;
                u32 repeat = 0;
                if (s == 16) {
                    if (i == 0) return fail("the compressed data are damaged");
                    value = all[i - 1];
                    repeat = 3 + bits.take(2);
                } else if (s == 17) repeat = 3 + bits.take(3);
                else repeat = 11 + bits.take(7);
                if (i + repeat > literals + distancesCount) return fail("the compressed data are damaged");
                while (repeat--) all[i++] = value;
            }
            if (all[256] == 0) return fail("the compressed data are damaged");
            if (!dynamicLengths.build(std::span(all).first(literals)) || !dynamicDistances.build(std::span(all).subspan(literals, distancesCount)))
                return fail("the compressed data are damaged");
            lengths = &dynamicLengths;
            distances = &dynamicDistances;
        }
        for (;;) {
            const int s = lengths->decode(bits);
            if (s < 0) return fail("the compressed data are damaged");
            if (bits.overrun()) return fail("the compressed data stop early");
            if (s < 256) {
                if (out.size == out.data.size() && !out.room(1)) return fail("the compressed data hold more than expected");
                out.data[out.size++] = static_cast<std::byte>(s);
                continue;
            }
            if (s == 256) break;
            if (s > 285) return fail("the compressed data are damaged");
            const auto l = static_cast<std::size_t>(s - 257);
            const std::size_t length = lengthBase[l] + bits.take(lengthExtra[l]);
            const int d = distances->decode(bits);
            if (d < 0 || d > 29) return fail("the compressed data are damaged");
            const std::size_t distance = distanceBase[static_cast<std::size_t>(d)] + bits.take(distanceExtra[static_cast<std::size_t>(d)]);
            if (distance > out.size) return fail("the compressed data refer to what comes before their start");
            if (!out.room(length)) return fail("the compressed data hold more than expected");
            auto* to = out.data.data() + out.size;
            const auto* from = to - distance;
            if (distance >= length) std::memcpy(to, from, length);
            else
                for (std::size_t i = 0; i < length; ++i) to[i] = from[i];
            out.size += length;
        }
        if (bits.overrun()) return fail("the compressed data stop early");
    }
    return {};
}

/// The bits of the result, least significant first.
class BitWriter {
   public:
    explicit BitWriter(std::vector<std::byte>& target) : out(target) {}
    void put(u32 value, u32 count) {
        buffer |= static_cast<u64>(value) << filled;
        filled += count;
        while (filled >= 8) {
            out.push_back(static_cast<std::byte>(buffer & 0xFFU));
            buffer >>= 8;
            filled -= 8;
        }
    }
    void code(u32 value, u32 count) { put(reverseBits(value, count), count); }
    void flush() {
        if (filled) out.push_back(static_cast<std::byte>(buffer & 0xFFU));
        buffer = 0;
        filled = 0;
    }

   private:
    std::vector<std::byte>& out;
    u64 buffer{0};
    u32 filled{0};
};
}  // namespace

std::uint32_t crc32(std::span<const std::byte> data, std::uint32_t seed) {
    u32 c = ~seed;
    for (const auto b : data) c = crcTable[(c ^ static_cast<u32>(b)) & 0xFFU] ^ (c >> 8);
    return ~c;
}

std::uint32_t adler32(std::span<const std::byte> data, std::uint32_t seed) {
    u32 a = seed & 0xFFFFU, b = seed >> 16;
    for (std::size_t i = 0; i < data.size();) {
        const std::size_t end = std::min(data.size(), i + 5552);
        for (; i < end; ++i) {
            a += static_cast<u32>(data[i]);
            b += a;
        }
        a %= 65521;
        b %= 65521;
    }
    return (b << 16) | a;
}

Result<std::vector<std::byte>> inflate(std::span<const std::byte> input, Wrapper wrapper, std::size_t expected, std::size_t limit) {
    if (wrapper == Wrapper::automatic) {
        if (input.size() >= 2 && input[0] == std::byte{0x1F} && input[1] == std::byte{0x8B}) wrapper = Wrapper::gzip;
        else wrapper = Wrapper::zlib;
    }
    Output out;
    out.limit = limit;
    if (wrapper == Wrapper::gzip && expected == 0 && input.size() >= 18) {
        // The last four bytes say the size, modulo 4 GiB: a hint, checked against what the stream really holds.
        u32 said = 0;
        std::memcpy(&said, input.data() + input.size() - 4, 4);
        if constexpr (std::endian::native == std::endian::big) said = std::byteswap(said);
        expected = said;
    }
    out.data.resize(std::min(expected, limit));
    Bits bits(input);
    if (wrapper == Wrapper::zlib) {
        const u32 method = bits.take(8), flags = bits.take(8);
        if ((method & 0x0FU) != 8 || ((method << 8) | flags) % 31 != 0 || (flags & 0x20U)) return fail("the data are not a zlib stream");
    }
    if (wrapper != Wrapper::gzip) {
        if (const auto done = inflateBlocks(bits, out); !done) return std::unexpected(done.error());
        if (wrapper == Wrapper::zlib) {
            bits.toByte();
            u32 stored = 0;
            for (int i = 0; i < 4; ++i) stored = (stored << 8) | bits.take(8);
            if (!bits.overrun() && stored != adler32(std::span(out.data).first(out.size))) return fail("the checksum of the compressed data does not match");
        }
        out.data.resize(out.size);
        return std::move(out.data);
    }
    for (bool first = true;; first = false) {
        const std::size_t memberStart = out.size;
        if (bits.take(8) != 0x1F || bits.take(8) != 0x8B) {
            if (first) return fail("the data are not a gzip stream");
            break;  // padding after the last member
        }
        const u32 method = bits.take(8), flags = bits.take(8);
        static_cast<void>(bits.take(32));
        static_cast<void>(bits.take(16));
        if (method != 8) return fail("the gzip stream uses an unknown method");
        if (flags & 4U) {
            const u32 extra = bits.take(16);
            for (u32 i = 0; i < extra && !bits.overrun(); ++i) static_cast<void>(bits.take(8));
        }
        for (const u32 flag : {8U, 16U})
            if (flags & flag)
                while (bits.take(8) != 0 && !bits.overrun()) {}
        if (flags & 2U) static_cast<void>(bits.take(16));
        if (bits.overrun()) return fail("the gzip stream stops in its header");
        if (const auto done = inflateBlocks(bits, out); !done) return std::unexpected(done.error());
        bits.toByte();
        const u32 stored = bits.take(32);
        static_cast<void>(bits.take(32));
        if (bits.overrun()) return fail("the gzip stream stops before its checksum");
        if (stored != crc32(std::span(out.data).subspan(memberStart, out.size - memberStart))) return fail("the checksum of the gzip stream does not match");
        const auto next = bits.bytePosition();
        if (next >= input.size()) break;
        bits.seekBytes(next);
    }
    out.data.resize(out.size);
    return std::move(out.data);
}

std::vector<std::byte> deflate(std::span<const std::byte> input) {
    std::vector<std::byte> out;
    out.reserve(input.size() / 2 + 64);
    out.push_back(std::byte{0x78});
    out.push_back(std::byte{0x01});
    BitWriter bits(out);
    bits.put(1, 1);  // the only block
    bits.put(1, 2);  // fixed codes
    const auto literal = [&](u32 s) {
        if (s < 144) bits.code(0x30 + s, 8);
        else if (s < 256) bits.code(0x190 + s - 144, 9);
        else if (s < 280) bits.code(s - 256, 7);
        else bits.code(0xC0 + s - 280, 8);
    };
    constexpr std::size_t tableBits = 15, window = 32768, longest = 258;
    std::vector<std::uint32_t> heads(std::size_t{1} << tableBits, ~0U);
    const auto* p = reinterpret_cast<const u8*>(input.data());
    const std::size_t n = input.size();
    const auto hash = [&](std::size_t i) { return ((static_cast<u32>(p[i]) << 16 | static_cast<u32>(p[i + 1]) << 8 | p[i + 2]) * 2654435761U) >> (32 - tableBits); };
    for (std::size_t i = 0; i < n;) {
        std::size_t best = 0, bestDistance = 0;
        if (i + 3 <= n) {
            const auto h = hash(i);
            const std::size_t candidate = heads[h];
            heads[h] = static_cast<std::uint32_t>(i);
            if (candidate != ~0U && i - candidate <= window) {
                const std::size_t most = std::min(longest, n - i);
                std::size_t l = 0;
                while (l < most && p[candidate + l] == p[i + l]) ++l;
                if (l >= 3) best = l, bestDistance = i - candidate;
            }
        }
        if (best == 0) {
            literal(p[i++]);
            continue;
        }
        const auto l = static_cast<std::size_t>(std::ranges::upper_bound(lengthBase, static_cast<u16>(best)) - lengthBase.begin() - 1);
        literal(static_cast<u32>(257 + l));
        bits.put(static_cast<u32>(best - lengthBase[l]), lengthExtra[l]);
        const auto d = static_cast<std::size_t>(std::ranges::upper_bound(distanceBase, static_cast<u16>(bestDistance)) - distanceBase.begin() - 1);
        bits.code(static_cast<u32>(d), 5);
        bits.put(static_cast<u32>(bestDistance - distanceBase[d]), distanceExtra[d]);
        // What the match covers can start later matches.
        for (std::size_t k = 1; k < best && i + k + 3 <= n; ++k) heads[hash(i + k)] = static_cast<std::uint32_t>(i + k);
        i += best;
    }
    literal(256);
    bits.flush();
    const u32 sum = adler32(input);
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::byte>((sum >> shift) & 0xFFU));
    return out;
}

}  // namespace voxelkit::io

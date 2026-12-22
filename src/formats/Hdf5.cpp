module voxelkit;

import std;
import :core;
import :bytes;
import :deflate;
import :hdf5;

// The layout of the file follows "HDF5 File Format Specification Version 3.0". What is read: superblocks 0 to 3, object
// headers 1 and 2, groups as symbol tables or as compact links, B-trees version 1 of chunks, the deflate, shuffle and
// Fletcher-32 filters. What is not: groups in fractal heaps, chunk indexes of version 4 other than the simplest two.
namespace voxelkit::hdf5 {

namespace {
using io::Cursor;
constexpr std::uint64_t undefined = ~std::uint64_t{0};
constexpr std::array<std::byte, 8> signature{std::byte{0x89}, std::byte{'H'}, std::byte{'D'}, std::byte{'F'}, std::byte{'\r'}, std::byte{'\n'}, std::byte{0x1A}, std::byte{'\n'}};

bool tagged(std::span<const std::byte> bytes, std::size_t at, std::string_view tag) {
    return at <= bytes.size() && bytes.size() - at >= tag.size() && std::memcmp(bytes.data() + at, tag.data(), tag.size()) == 0;
}

struct Message {
    std::uint32_t type{0};
    std::uint32_t flags{0};
    std::span<const std::byte> data;
};

struct Space {
    std::vector<std::uint64_t> shape;
};
}  // namespace

std::string Type::describe() const {
    switch (kind) {
        case Kind::integer: return std::format("{}int{}{}", isSigned ? "" : "u", size * 8, bigEndian && size > 1 ? " big-endian" : "");
        case Kind::real: return std::format("float{}{}", size * 8, bigEndian ? " big-endian" : "");
        case Kind::text: return std::format("text[{}]", size);
        case Kind::variableText: return "text";
        case Kind::compound: {
            std::string out = "{";
            for (const auto& m : members) out += std::format("{}{}: {}", out.size() > 1 ? ", " : "", m.name, m.type.describe());
            return out + "}";
        }
        default: return std::format("opaque[{}]", size);
    }
}

bool isHdf5(std::span<const std::byte> start) { return start.size() >= 8 && std::equal(signature.begin(), signature.end(), start.begin()); }

struct Parser {
    File& out;
    std::span<const std::byte> bytes;
    std::size_t O{8}, L{8};
    std::set<std::uint64_t> visited;
    std::string problem;  ///< The first failure, if any.

    [[nodiscard]] bool have(std::uint64_t address, std::uint64_t count) const { return address <= bytes.size() && count <= bytes.size() - address; }
    [[nodiscard]] Cursor at(std::uint64_t address) const { return Cursor(bytes, static_cast<std::size_t>(std::min<std::uint64_t>(address, bytes.size() + 1))); }
    [[nodiscard]] std::uint64_t address(Cursor& c) const {
        const auto a = c.uint(O);
        const auto none = O >= 8 ? undefined : (std::uint64_t{1} << (8 * O)) - 1;
        return a == none ? undefined : a + out.base;
    }
    [[nodiscard]] std::uint64_t length(Cursor& c) const { return c.uint(L); }

    // ---- object headers

    Result<std::vector<Message>> messagesOf(std::uint64_t header) const {
        std::vector<Message> messages;
        std::vector<std::pair<std::uint64_t, std::uint64_t>> blocks;
        bool second = false;
        std::uint32_t wanted = 0;
        if (tagged(bytes, header, "OHDR")) {
            second = true;
            auto c = at(header + 4);
            if (c.u8() != 2) return fail("an object header of the HDF5 file has an unknown version");
            const auto flags = c.u8();
            if (flags & 0x20U) c.skip(16);
            if (flags & 0x10U) c.skip(4);
            const auto size = c.uint(std::size_t{1} << (flags & 3U));
            if (!c.ok() || !have(c.at(), size)) return fail("an object header of the HDF5 file is cut short");
            blocks.emplace_back(c.at(), size);
            wanted = (flags & 0x04U) ? 1U : 0U;  // messages carry their order of creation
        } else {
            auto c = at(header);
            if (c.u8() != 1) return fail("an object header of the HDF5 file has an unknown version");
            c.skip(1);
            wanted = c.u16();
            c.skip(4);
            const auto size = c.u32();
            if (!c.ok() || !have(header + 16, size)) return fail("an object header of the HDF5 file is cut short");
            blocks.emplace_back(header + 16, size);
        }
        for (std::size_t b = 0; b < blocks.size() && b < 4096; ++b) {
            auto [start, size] = blocks[b];
            if (!have(start, size)) return fail("a continuation of an object header of the HDF5 file is outside the file");
            Cursor c(bytes.subspan(static_cast<std::size_t>(start), static_cast<std::size_t>(size)));
            if (second && b > 0) {
                if (!tagged(bytes, start, "OCHK")) return fail("a continuation of an object header of the HDF5 file is damaged");
                c.skip(4);
            }
            const std::size_t tail = second ? 4 : 0;  // the checksum
            while (c.ok() && c.left() >= (second ? 4U : 8U) + tail) {
                Message m;
                std::size_t size_ = 0;
                if (second) {
                    m.type = c.u8();
                    size_ = c.u16();
                    m.flags = c.u8();
                    if (wanted) c.skip(2);
                } else {
                    m.type = c.u16();
                    size_ = c.u16();
                    m.flags = c.u8();
                    c.skip(3);
                }
                if (size_ + tail > c.left()) break;
                m.data = c.take(size_);
                if (m.type == 0x10) {
                    Cursor k(m.data);
                    const auto where = address(k);
                    const auto much = length(k);
                    if (k.ok() && where != undefined) blocks.emplace_back(where, much);
                } else if (m.type != 0) messages.push_back(m);
                if (messages.size() > 65536) return fail("an object of the HDF5 file has too many messages");
            }
        }
        return messages;
    }

    // ---- messages

    Result<Type> typeFrom(Cursor& c, int depth = 0) const {
        if (depth > 8) return fail("a type of the HDF5 file is nested too deep");
        const auto head = c.u32();
        const auto kind = head & 0xFU, version = (head >> 4) & 0xFU, bits = head >> 8;
        Type t;
        t.size = c.u32();
        const auto named = [&](std::size_t start) {
            auto name = c.cstring();
            if (version < 3) c.align(8, start);
            return name;
        };
        switch (kind) {
            case 0:
                t.kind = Type::Kind::integer;
                t.bigEndian = (bits & 1U) != 0;
                t.isSigned = (bits & 8U) != 0;
                c.skip(4);
                break;
            case 1:
                t.kind = Type::Kind::real;
                t.bigEndian = (bits & 1U) != 0;
                c.skip(12);
                break;
            case 2: c.skip(2); break;
            case 3: t.kind = Type::Kind::text; break;
            case 4:
                t.kind = Type::Kind::integer;
                t.bigEndian = (bits & 1U) != 0;
                c.skip(4);
                break;
            case 5: c.skip(bits & 0xFFU); break;
            case 6: {
                t.kind = Type::Kind::compound;
                const auto count = bits & 0xFFFFU;
                for (std::uint32_t i = 0; i < count && c.ok(); ++i) {
                    Type::Member m;
                    m.name = named(c.at());
                    if (version >= 3) m.offset = c.uint(t.size < 256 ? 1 : t.size < 65536 ? 2 : t.size < 16777216 ? 3 : 4);
                    else m.offset = c.u32();
                    if (version == 1) c.skip(28);
                    auto member = typeFrom(c, depth + 1);
                    if (!member) return member;
                    m.type = std::move(*member);
                    t.members.push_back(std::move(m));
                }
                break;
            }
            case 7: break;
            case 8: {  // an enumeration is read as the integers it is made of
                const auto count = bits & 0xFFFFU;
                auto of = typeFrom(c, depth + 1);
                if (!of) return of;
                for (std::uint32_t i = 0; i < count && c.ok(); ++i) static_cast<void>(named(c.at()));
                c.skip(std::size_t{count} * of->size);
                const auto size = t.size;
                t = std::move(*of);
                t.size = size;
                break;
            }
            case 9: {
                auto of = typeFrom(c, depth + 1);
                if (!of) return of;
                if ((bits & 0xFU) == 1) t.kind = Type::Kind::variableText;
                break;
            }
            case 10: {
                const auto rank = c.u8();
                if (version < 3) c.skip(3);
                c.skip(std::size_t{rank} * (version < 3 ? 8U : 4U));
                auto of = typeFrom(c, depth + 1);
                if (!of) return of;
                break;
            }
            default: return fail("a type of the HDF5 file is of an unknown class");
        }
        if (!c.ok()) return fail("a type of the HDF5 file is cut short");
        return t;
    }

    Result<Type> typeOf(const Message& m, int depth = 0) const {
        Cursor c(m.data);
        if (!(m.flags & 2U)) return typeFrom(c);
        // The type is kept in another object, which several datasets share.
        if (depth > 2) return fail("a shared type of the HDF5 file refers to itself");
        const auto version = c.u8();
        const auto kind = c.u8();
        if (version == 1) c.skip(6);
        if (version == 3 && kind != 2) return fail("a type of the HDF5 file is kept in a shared heap, which is not read");
        const auto where = address(c);
        if (!c.ok() || where == undefined) return fail("a shared type of the HDF5 file is cut short");
        const auto messages = messagesOf(where);
        if (!messages) return std::unexpected(messages.error());
        for (const auto& other : *messages)
            if (other.type == 3) return typeOf(other, depth + 1);
        return fail("a shared type of the HDF5 file is missing");
    }

    Result<Space> spaceFrom(Cursor& c) const {
        Space s;
        const auto version = c.u8();
        const auto rank = c.u8();
        c.skip(version == 1 ? 6 : 2);
        if (rank > 32) return fail("a dataset of the HDF5 file has too many dimensions");
        for (std::uint8_t i = 0; i < rank; ++i) s.shape.push_back(length(c));
        if (!c.ok()) return fail("the dimensions of a dataset of the HDF5 file are cut short");
        return s;
    }

    Result<void> layoutFrom(const Message& m, Dataset& d) const {
        Cursor c(m.data);
        const auto version = c.u8();
        if (version == 1 || version == 2) {
            const auto rank = c.u8();
            const auto kind = c.u8();
            c.skip(5);
            if (kind != 0) d.address = address(c);
            std::vector<std::uint32_t> sizes;
            for (std::uint8_t i = 0; i < rank; ++i) sizes.push_back(c.u32());
            if (kind == 2) {
                d.layout = Dataset::Layout::chunked;
                d.chunk = std::move(sizes);  // with the size of an element at the end, dropped once the dimensions are known
            } else if (kind == 0) {
                d.layout = Dataset::Layout::compact;
                d.storedBytes = c.u32();
                d.address = static_cast<std::uint64_t>(c.take(static_cast<std::size_t>(d.storedBytes)).data() - bytes.data());
            } else {
                d.layout = Dataset::Layout::contiguous;
                d.storedBytes = undefined;  // what the dimensions say
            }
        } else if (version == 3 || version == 4) {
            const auto kind = c.u8();
            if (kind == 0) {
                d.layout = Dataset::Layout::compact;
                d.storedBytes = c.u16();
                d.address = static_cast<std::uint64_t>(c.take(static_cast<std::size_t>(d.storedBytes)).data() - bytes.data());
            } else if (kind == 1) {
                d.layout = Dataset::Layout::contiguous;
                d.address = address(c);
                d.storedBytes = length(c);
            } else if (kind == 2 && version == 3) {
                d.layout = Dataset::Layout::chunked;
                const auto rank = c.u8();
                d.address = address(c);
                for (std::uint8_t i = 0; i + 1 < rank; ++i) d.chunk.push_back(c.u32());
                c.skip(4);
            } else if (kind == 2) {
                const auto flags = c.u8();
                const auto rank = c.u8();
                const auto encoded = c.u8();
                std::vector<std::uint64_t> sizes;
                for (std::uint8_t i = 0; i < rank; ++i) sizes.push_back(c.uint(encoded));
                const auto index = c.u8();
                if (index == 1) {  // one chunk holds everything
                    d.layout = Dataset::Layout::chunked;
                    std::uint64_t stored = 0;
                    if (flags & 2U) {
                        stored = length(c);
                        c.skip(4);
                    }
                    d.address = address(c);
                    d.storedBytes = stored;
                    for (std::size_t i = 0; i + 1 < sizes.size(); ++i) d.chunk.push_back(static_cast<std::uint32_t>(sizes[i]));
                    d.filters.insert(d.filters.begin(), Filter{.id = ~0U, .parameters = {}});  // marks the single chunk
                } else
                    return fail("{} is indexed in a way this reader does not know (chunk index {} of HDF5 1.10): rewrite it with h5repack --low=0 --high=0", d.path, index);
            } else
                return fail("{} is stored in a way this reader does not know", d.path);
        } else
            return fail("{} has a layout of an unknown version", d.path);
        if (!c.ok()) return fail("the layout of {} is cut short", d.path);
        return {};
    }

    void filtersFrom(const Message& m, Dataset& d) const {
        Cursor c(m.data);
        const auto version = c.u8();
        const auto count = c.u8();
        if (version == 1) c.skip(6);
        for (std::uint8_t i = 0; i < count && c.ok(); ++i) {
            Filter f;
            f.id = c.u16();
            const std::size_t nameLength = (version == 1 || f.id >= 256) ? c.u16() : 0;
            c.skip(2);
            const auto values = c.u16();
            c.skip(version == 1 ? (nameLength + 7) / 8 * 8 : nameLength);
            for (std::uint16_t v = 0; v < values; ++v) f.parameters.push_back(c.u32());
            if (version == 1 && values % 2) c.skip(4);
            d.filters.push_back(std::move(f));
        }
    }

    /// An object of the global heap: where the text of a variable length lives.
    std::string heapText(std::uint64_t collection, std::uint32_t index, std::uint32_t size) const {
        if (!tagged(bytes, collection, "GCOL")) return {};
        auto c = at(collection + 8);
        const auto whole = length(c);
        const auto end = collection + std::min<std::uint64_t>(whole, bytes.size() - collection);
        while (c.ok() && c.at() + 16 <= end) {
            const auto id = c.u16();
            c.skip(6);
            const auto bytesOf = length(c);
            if (id == 0) break;
            if (id == index) return c.text(std::min<std::uint64_t>(bytesOf, size));
            c.skip(static_cast<std::size_t>((bytesOf + 7) / 8 * 8));
        }
        return {};
    }

    std::optional<Attribute> attributeFrom(const Message& m) const {
        Cursor c(m.data);
        const auto version = c.u8();
        c.skip(1);
        const std::size_t nameSize = c.u16(), typeSize = c.u16(), spaceSize = c.u16();
        if (version == 3) c.skip(1);
        const auto padded = [&](std::size_t n) { return version == 1 ? (n + 7) / 8 * 8 : n; };
        Attribute a;
        const auto nameAt = c.at();
        a.name = c.text(nameSize);
        c.seek(nameAt + padded(nameSize));
        const auto typeAt = c.at();
        Cursor typeCursor(m.data, typeAt);
        const auto type = typeFrom(typeCursor);
        c.seek(typeAt + padded(typeSize));
        const auto spaceAt = c.at();
        Cursor spaceCursor(m.data, spaceAt);
        const auto space = spaceFrom(spaceCursor);
        c.seek(spaceAt + padded(spaceSize));
        if (!c.ok() || !type || !space) return std::nullopt;
        std::uint64_t count = 1;
        for (const auto d : space->shape) count *= d;
        Cursor values(m.data, c.at(), type->bigEndian);
        if (type->kind == Type::Kind::text) a.text = values.text(std::min<std::uint64_t>(type->size * count, 4096));
        else if (type->kind == Type::Kind::variableText && count >= 1) {
            const auto size = values.u32();
            const auto where = address(values);
            const auto index = values.u32();
            if (values.ok() && where != undefined) a.text = heapText(where, index, std::min<std::uint32_t>(size, 4096));
        } else if (type->kind == Type::Kind::integer || type->kind == Type::Kind::real) {
            for (std::uint64_t i = 0; i < std::min<std::uint64_t>(count, 64) && values.left() >= type->size; ++i) {
                if (type->kind == Type::Kind::real) a.numbers.push_back(type->size == 4 ? static_cast<double>(values.f32()) : type->size == 8 ? values.f64() : 0.0);
                else {
                    const auto raw = values.uint(std::min<std::size_t>(type->size, 8));
                    const auto shift = 64 - 8 * std::min<std::size_t>(type->size, 8);
                    a.numbers.push_back(type->isSigned ? static_cast<double>(static_cast<std::int64_t>(raw << shift) >> shift) : static_cast<double>(raw));
                }
            }
        }
        return a;
    }

    // ---- the tree

    void visit(std::uint64_t header, const std::string& path, int depth) {
        if (depth > 32 || out.found.size() >= 100'000 || !visited.insert(header).second) return;
        const auto messages = messagesOf(header);
        if (!messages) {
            if (problem.empty()) problem = messages.error();
            return;
        }
        Dataset d;
        d.path = path.empty() ? "/" : path;
        bool hasSpace = false, hasType = false, hasLayout = false;
        std::string broken;
        std::vector<std::pair<std::string, std::uint64_t>> children;
        for (const auto& m : *messages) {
            switch (m.type) {
                case 0x01: {
                    Cursor c(m.data);
                    if (auto space = spaceFrom(c)) d.shape = std::move(space->shape), hasSpace = true;
                    break;
                }
                case 0x03:
                    if (auto type = typeOf(m)) d.type = std::move(*type), hasType = true;
                    else broken = type.error();
                    break;
                case 0x08:
                    if (const auto read = layoutFrom(m, d)) hasLayout = true;
                    else broken = read.error();
                    break;
                case 0x0B: filtersFrom(m, d); break;
                case 0x0C:
                    if (auto a = attributeFrom(m)) d.attributes.push_back(std::move(*a));
                    break;
                case 0x11: {
                    Cursor c(m.data);
                    const auto tree = address(c), heap = address(c);
                    if (c.ok()) oldGroup(tree, heap, children, 0);
                    break;
                }
                case 0x06: {
                    Cursor c(m.data);
                    c.skip(1);
                    const auto flags = c.u8();
                    const auto kind = (flags & 0x08U) ? c.u8() : std::uint8_t{0};
                    if (flags & 0x04U) c.skip(8);
                    if (flags & 0x10U) c.skip(1);
                    const auto size = c.uint(std::size_t{1} << (flags & 3U));
                    auto name = c.text(static_cast<std::size_t>(size));
                    if (kind == 0) {
                        const auto where = address(c);
                        if (c.ok() && where != undefined) children.emplace_back(std::move(name), where);
                    }
                    break;
                }
                case 0x02: {
                    Cursor c(m.data);
                    c.skip(1);
                    const auto flags = c.u8();
                    if (flags & 1U) c.skip(8);
                    if (address(c) != undefined && c.ok()) out.skipped.push_back(std::format("the group {} keeps its links in a fractal heap, which is not read", d.path));
                    break;
                }
                default: break;
            }
        }
        if (hasSpace && hasType && hasLayout) {
            if (d.layout == Dataset::Layout::chunked && d.chunk.size() == d.shape.size() + 1) d.chunk.pop_back();
            if (d.layout == Dataset::Layout::contiguous && d.storedBytes == undefined) d.storedBytes = d.elements() * d.type.size;
            out.found.push_back(std::move(d));
        } else if (hasSpace && hasType && !broken.empty()) out.skipped.push_back(broken);
        else if (path.empty()) out.rootAttributes = std::move(d.attributes);
        for (const auto& [name, where] : children) visit(where, path + "/" + name, depth + 1);
    }

    void oldGroup(std::uint64_t tree, std::uint64_t heap, std::vector<std::pair<std::string, std::uint64_t>>& children, int depth) const {
        if (depth > 16 || tree == undefined || heap == undefined || !tagged(bytes, heap, "HEAP")) return;
        auto h = at(heap + 8);
        static_cast<void>(length(h));
        static_cast<void>(length(h));
        const auto names = address(h);
        if (!h.ok() || names == undefined) return;
        if (tagged(bytes, tree, "SNOD")) {
            auto c = at(tree + 6);
            const auto count = c.u16();
            for (std::uint16_t i = 0; i < count && c.ok(); ++i) {
                const auto nameAt = c.uint(O);
                const auto where = address(c);
                const auto cache = c.u32();
                c.skip(20);
                if (!c.ok() || cache == 2 || where == undefined) continue;
                auto name = at(names + nameAt).cstring();
                if (!name.empty() && children.size() < 100'000) children.emplace_back(std::move(name), where);
            }
            return;
        }
        if (!tagged(bytes, tree, "TREE")) return;
        auto c = at(tree + 4);
        if (c.u8() != 0) return;
        c.skip(1);
        const auto count = c.u16();
        c.skip(2 * O);
        for (std::uint16_t i = 0; i < count && c.ok(); ++i) {
            c.skip(L);
            const auto child = address(c);
            if (c.ok() && child != undefined) oldGroup(child, heap, children, depth + 1);
        }
    }

    // ---- chunks

    struct Chunk {
        std::uint64_t address{0};
        std::uint32_t size{0}, mask{0};
        std::vector<std::uint64_t> offset;
    };
    Result<void> chunksOf(std::uint64_t node, std::size_t rank, std::vector<Chunk>& chunks, int depth) const {
        if (depth > 16) return fail("the index of the chunks is nested too deep");
        if (!tagged(bytes, node, "TREE")) return fail("the index of the chunks is damaged");
        auto c = at(node + 4);
        if (c.u8() != 1) return fail("the index of the chunks is of the wrong kind");
        const auto level = c.u8();
        const auto count = c.u16();
        c.skip(2 * O);
        for (std::uint16_t i = 0; i < count; ++i) {
            Chunk chunk;
            chunk.size = c.u32();
            chunk.mask = c.u32();
            for (std::size_t d = 0; d < rank; ++d) chunk.offset.push_back(c.u64());
            c.skip(8);
            chunk.address = address(c);
            if (!c.ok()) return fail("the index of the chunks is cut short");
            if (level > 0) {
                if (const auto below = chunksOf(chunk.address, rank, chunks, depth + 1); !below) return below;
            } else if (chunk.address != undefined) {
                if (chunks.size() > 50'000'000) return fail("the dataset has too many chunks");
                chunks.push_back(std::move(chunk));
            }
        }
        return {};
    }
};

Result<File> File::open(const std::filesystem::path& path) {
    auto mapped = io::mapFile(path);
    if (!mapped) return std::unexpected(mapped.error());
    return open(std::move(*mapped));
}

Result<File> File::open(Buffer buffer) {
    File out;
    out.file = std::move(buffer);
    const auto bytes = out.file.bytes;
    // The superblock may follow a user block: at 0, 512, 1024...
    std::size_t start = 0;
    while (!(start + 8 <= bytes.size() && isHdf5(bytes.subspan(start)))) {
        start = start == 0 ? 512 : start * 2;
        if (start >= bytes.size() || start > (std::size_t{1} << 26)) return fail("this is not an HDF5 file");
    }
    Parser parser{.out = out, .bytes = bytes, .O = 8, .L = 8, .visited = {}, .problem = {}};
    Cursor c(bytes, start + 8);
    const auto version = c.u8();
    std::uint64_t root = undefined;
    if (version <= 1) {
        c.skip(4);
        parser.O = out.offsetSize = c.u8();
        parser.L = out.lengthSize = c.u8();
        c.skip(1 + 4 + 4);
        if (version == 1) c.skip(4);
        if (parser.O < 2 || parser.O > 8 || parser.L < 2 || parser.L > 8) return fail("the HDF5 file gives sizes that make no sense");
        out.base = c.uint(parser.O);
        c.skip(3 * parser.O);
        c.skip(parser.O);  // name of the root in its heap
        root = parser.address(c);
    } else if (version <= 3) {
        parser.O = out.offsetSize = c.u8();
        parser.L = out.lengthSize = c.u8();
        c.skip(1);
        if (parser.O < 2 || parser.O > 8 || parser.L < 2 || parser.L > 8) return fail("the HDF5 file gives sizes that make no sense");
        out.base = c.uint(parser.O);
        c.skip(2 * parser.O);
        root = parser.address(c);
    } else
        return fail("the HDF5 file has a superblock of version {}, which is not known", version);
    if (!c.ok() || root == undefined) return fail("the HDF5 file is cut short");
    parser.visit(root, "", 0);
    if (out.found.empty() && !parser.problem.empty()) return std::unexpected(parser.problem);
    std::ranges::sort(out.found, {}, &Dataset::path);
    return out;
}

Result<Buffer> File::read(const Dataset& d, const std::function<void(double)>& progress) const {
    const auto bytes = file.bytes;
    const auto total = d.elements() * d.type.size;
    if (d.type.size == 0 || d.elements() > (std::uint64_t{1} << 40) / std::max<std::size_t>(d.type.size, 1)) return fail("{} is too large to be read", d.path);
    if (d.layout != Dataset::Layout::chunked) {
        if (d.address == undefined) return fail("{} was never written: it holds no data", d.path);
        if (d.address > bytes.size() || total > bytes.size() - d.address) return fail("{} goes past the end of the file: the file is cut short", d.path);
        return Buffer{file.owner, bytes.subspan(static_cast<std::size_t>(d.address), static_cast<std::size_t>(total))};
    }
    const auto rank = d.shape.size();
    if (d.chunk.size() != rank || rank == 0) return fail("the chunks of {} do not match its dimensions", d.path);
    std::uint64_t chunkElements = 1;
    for (const auto c : d.chunk) {
        if (c == 0) return fail("{} has empty chunks", d.path);
        chunkElements *= c;
    }
    const auto chunkBytes = chunkElements * d.type.size;
    if (chunkBytes > (std::uint64_t{1} << 32)) return fail("the chunks of {} are too large", d.path);
    auto filters = d.filters;
    Parser parser{.out = const_cast<File&>(*this), .bytes = bytes, .O = offsetSize, .L = lengthSize, .visited = {}, .problem = {}};
    std::vector<Parser::Chunk> chunks;
    if (!filters.empty() && filters.front().id == ~0U) {
        filters.erase(filters.begin());
        if (d.address != undefined)
            chunks.push_back({.address = d.address, .size = static_cast<std::uint32_t>(filters.empty() ? chunkBytes : d.storedBytes), .mask = 0, .offset = std::vector<std::uint64_t>(rank, 0)});
    } else if (d.address != undefined) {
        if (const auto indexed = parser.chunksOf(d.address, rank, chunks, 0); !indexed) return std::unexpected(std::format("{}: {}", d.path, indexed.error()));
    }
    for (const auto& f : filters)
        if (f.id != 1 && f.id != 2 && f.id != 3) {
            static const std::map<std::uint32_t, std::string_view> names{{4, "szip"}, {5, "n-bit"}, {6, "scale-offset"}, {307, "bzip2"}, {32000, "LZF"}, {32001, "Blosc"}, {32004, "LZ4"}, {32015, "Zstandard"}};
            const auto known = names.find(f.id);
            return fail("{} is compressed with {}, which this reader does not decode: rewrite it with h5repack -f GZIP=4", d.path,
                        known != names.end() ? std::string(known->second) : std::format("the filter {}", f.id));
        }

    std::vector<std::byte> out(static_cast<std::size_t>(total));
    std::atomic<std::size_t> next{0}, done{0};
    std::atomic<bool> failed{false};
    std::mutex mutex;
    std::string problem;
    const auto elementSize = d.type.size;
    const auto work = [&] {
        std::vector<std::byte> shuffled;
        for (;;) {
            const auto index = next.fetch_add(1);
            if (index >= chunks.size()) return;
            {
                const std::scoped_lock lock{mutex};
                if (!problem.empty()) return;
            }
            const auto& chunk = chunks[index];
            const auto report = [&](std::string text) {
                const std::scoped_lock lock{mutex};
                if (problem.empty()) problem = std::move(text);
                failed = true;
            };
            if (chunk.address > bytes.size() || chunk.size > bytes.size() - chunk.address) return report("a chunk is outside the file: the file is cut short");
            std::span<const std::byte> data = bytes.subspan(static_cast<std::size_t>(chunk.address), chunk.size);
            std::vector<std::byte> inflated;
            for (std::size_t f = filters.size(); f-- > 0;) {
                if (chunk.mask & (1U << f)) continue;
                if (filters[f].id == 3) {
                    if (data.size() < 4) return report("a chunk is cut short");
                    data = data.first(data.size() - 4);
                } else if (filters[f].id == 1) {
                    auto plain = io::inflate(data, io::Wrapper::zlib, static_cast<std::size_t>(chunkBytes), static_cast<std::size_t>(chunkBytes));
                    if (!plain) return report(plain.error());
                    inflated = std::move(*plain);
                    data = inflated;
                } else if (filters[f].id == 2 && elementSize > 1) {
                    const auto count = data.size() / elementSize;
                    shuffled.resize(data.size());
                    for (std::size_t b = 0; b < elementSize; ++b)
                        for (std::size_t i = 0; i < count; ++i) shuffled[i * elementSize + b] = data[b * count + i];
                    std::copy(data.begin() + static_cast<std::ptrdiff_t>(count * elementSize), data.end(), shuffled.begin() + static_cast<std::ptrdiff_t>(count * elementSize));
                    inflated = shuffled;
                    data = inflated;
                }
            }
            if (data.size() < chunkBytes) return report("a chunk holds less than it should");
            // Row by row along the last dimension, into the part of the dataset that the chunk covers.
            for (std::size_t dim = 0; dim < rank; ++dim)
                if (chunk.offset[dim] >= d.shape[dim]) return report("a chunk is outside the dataset");
            std::vector<std::uint64_t> at(rank, 0);
            const auto rowElements = std::min<std::uint64_t>(d.chunk[rank - 1], d.shape[rank - 1] - chunk.offset[rank - 1]);
            for (bool more = true; more;) {
                std::uint64_t source = 0, target = 0;
                for (std::size_t dim = 0; dim < rank; ++dim) {
                    source = source * d.chunk[dim] + at[dim];
                    target = target * d.shape[dim] + chunk.offset[dim] + at[dim];
                }
                std::memcpy(out.data() + target * elementSize, data.data() + source * elementSize, static_cast<std::size_t>(rowElements * elementSize));
                more = false;
                for (std::size_t dim = rank - 1; dim-- > 0;) {
                    if (++at[dim] < std::min<std::uint64_t>(d.chunk[dim], d.shape[dim] - chunk.offset[dim])) {
                        more = true;
                        break;
                    }
                    at[dim] = 0;
                }
            }
            done.fetch_add(1);
        }
    };
    {
        const auto threads = std::clamp<std::size_t>(std::thread::hardware_concurrency(), 1, 16);
        std::vector<std::jthread> pool;
        for (std::size_t t = 0; t + 1 < std::min(threads, std::max<std::size_t>(chunks.size(), 1)); ++t) pool.emplace_back(work);
        if (progress) {
            while (!failed && done.load() + 1 < chunks.size() && next.load() < chunks.size()) {
                progress(static_cast<double>(done.load()) / static_cast<double>(chunks.size()));
                std::this_thread::sleep_for(std::chrono::milliseconds(30));
            }
        }
        work();
    }
    if (!problem.empty()) return fail("{}: {}", d.path, problem);
    return Buffer::own(std::move(out));
}

}  // namespace voxelkit::hdf5

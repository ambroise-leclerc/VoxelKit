module;
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
module voxelkit;

import std;
import :core;
import :bytes;

namespace voxelkit::io {

namespace {
/// The mapping lives as long as a Buffer made from it.
struct Mapping {
    void* base{nullptr};
    std::size_t size{0};
#ifdef _WIN32
    HANDLE file{INVALID_HANDLE_VALUE};
    HANDLE mapping{nullptr};
#endif
    Mapping() = default;
    Mapping(const Mapping&) = delete;
    Mapping& operator=(const Mapping&) = delete;
    ~Mapping() {
#ifdef _WIN32
        if (base) UnmapViewOfFile(base);
        if (mapping) CloseHandle(mapping);
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
#else
        if (base) munmap(base, size);
#endif
    }
};
}  // namespace

Result<Buffer> mapFile(const std::filesystem::path& path) {
    const std::shared_ptr<Mapping> held(new Mapping);  // not make_shared: see Buffer::own
#ifdef _WIN32
    held->file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (held->file == INVALID_HANDLE_VALUE) return fail("{} cannot be opened", path.string());
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(held->file, &size)) return fail("{} has no size", path.string());
    held->size = static_cast<std::size_t>(size.QuadPart);
    if (held->size == 0) return Buffer{held, {}};
    held->mapping = CreateFileMappingW(held->file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!held->mapping) return fail("{} cannot be mapped", path.string());
    held->base = MapViewOfFile(held->mapping, FILE_MAP_READ, 0, 0, 0);
    if (!held->base) return fail("{} cannot be mapped: not enough address space", path.string());
#else
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return fail("{} cannot be opened", path.string());
    struct stat status {};
    if (fstat(fd, &status) != 0 || !S_ISREG(status.st_mode)) {
        ::close(fd);
        return fail("{} is not a file", path.string());
    }
    held->size = static_cast<std::size_t>(status.st_size);
    if (held->size > 0) {
        void* base = mmap(nullptr, held->size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (base == MAP_FAILED) {
            ::close(fd);
            return fail("{} cannot be mapped", path.string());
        }
        held->base = base;
    }
    ::close(fd);
#endif
    const std::span<const std::byte> bytes(static_cast<const std::byte*>(held->base), held->size);
    return Buffer{held, bytes};
}

Result<std::vector<std::byte>> readFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) return fail("{} cannot be opened", path.string());
    const auto size = file.tellg();
    if (size < 0) return fail("{} has no size", path.string());
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()), size);
    if (!file) return fail("{} could not be read whole", path.string());
    return bytes;
}

Result<void> writeFile(const std::filesystem::path& path, std::span<const std::byte> bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return fail("{} cannot be written", path.string());
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!file) return fail("{} could not be written whole", path.string());
    return {};
}

}  // namespace voxelkit::io

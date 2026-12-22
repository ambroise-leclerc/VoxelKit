/** @brief A reader of HDF5 files, enough for what instruments and MATLAB write: groups, attributes, contiguous and chunked datasets. */
export module voxelkit:hdf5;

import std;
import :core;

export namespace voxelkit::hdf5 {

/** @brief The type of the elements of a dataset or of an attribute. */
struct Type {
    enum class Kind { integer, real, text, variableText, compound, other } kind{Kind::other};
    std::size_t size{0};  ///< Bytes of one element.
    bool isSigned{false}, bigEndian{false};
    struct Member;
    std::vector<Member> members;  ///< Of a compound: a complex number is two reals.

    [[nodiscard]] std::string describe() const;
};
struct Type::Member {
    std::string name;
    std::size_t offset{0};
    Type type;
};

struct Attribute {
    std::string name;
    std::string text;             ///< When it is text.
    std::vector<double> numbers;  ///< When it is numbers: the first 64 at most.
};

struct Filter {
    std::uint32_t id{0};  ///< 1 deflate, 2 shuffle, 3 Fletcher-32; the others are not read.
    std::vector<std::uint32_t> parameters;
};

struct Dataset {
    std::string path;                  ///< From the root, as "/group/name".
    std::vector<std::uint64_t> shape;  ///< As stored: the last dimension varies fastest.
    Type type;
    std::vector<Attribute> attributes;

    /// How the elements are stored.
    enum class Layout { compact, contiguous, chunked } layout{Layout::contiguous};
    std::uint64_t address{0}, storedBytes{0};
    std::vector<std::uint32_t> chunk;  ///< Elements of a chunk along each dimension.
    std::vector<Filter> filters;

    [[nodiscard]] std::uint64_t elements() const {
        std::uint64_t n = 1;
        for (const auto d : shape) n *= d;
        return n;
    }
    /** @brief True when `read` gives a part of the file itself, at no cost. */
    [[nodiscard]] bool direct() const { return layout != Layout::chunked; }
};

[[nodiscard]] bool isHdf5(std::span<const std::byte> start);

class File {
   public:
    /** @brief Reads the tree of the file. The samples are read by `read`. */
    [[nodiscard]] static Result<File> open(Buffer file);
    [[nodiscard]] static Result<File> open(const std::filesystem::path& path);

    [[nodiscard]] const std::vector<Dataset>& datasets() const { return found; }
    [[nodiscard]] const std::vector<Attribute>& attributes() const { return rootAttributes; }
    /** @brief What the tree holds that this reader skipped, in words: a group stored in a way it does not know, for instance. */
    [[nodiscard]] const std::vector<std::string>& notes() const { return skipped; }

    /**
     * @brief The elements of a dataset, in the order and the byte order of the file
     *
     * A contiguous dataset is returned as a part of the mapped file. A chunked one is decoded, on every core.
     * @param progress Called from the calling thread with the part done, between 0 and 1
     */
    [[nodiscard]] Result<Buffer> read(const Dataset& dataset, const std::function<void(double)>& progress = {}) const;

   private:
    Buffer file;
    std::size_t offsetSize{8}, lengthSize{8};
    std::uint64_t base{0};
    std::vector<Dataset> found;
    std::vector<Attribute> rootAttributes;
    std::vector<std::string> skipped;
    friend struct Parser;
};

}  // namespace voxelkit::hdf5

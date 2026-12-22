/** @brief DEFLATE in both directions (RFC 1950, 1951, 1952), written here so that nothing has to be installed. */
export module voxelkit:deflate;

import std;
import :core;

export namespace voxelkit::io {

enum class Wrapper { raw, zlib, gzip, automatic };

/**
 * @brief Decompresses a DEFLATE stream
 *
 * @param input The compressed bytes; several gzip members one after the other are all read
 * @param wrapper What surrounds the stream; `automatic` tells gzip from zlib by their first bytes
 * @param expected The size of the result when it is known: the memory is taken once
 * @param limit Never produce more than this: a file may lie about what it holds
 */
[[nodiscard]] Result<std::vector<std::byte>> inflate(std::span<const std::byte> input, Wrapper wrapper = Wrapper::automatic, std::size_t expected = 0,
                                                     std::size_t limit = std::size_t{1} << 36);

/** @brief Compresses into a zlib stream: fixed codes and a greedy search, quick and good enough for pictures. */
[[nodiscard]] std::vector<std::byte> deflate(std::span<const std::byte> input);

[[nodiscard]] std::uint32_t crc32(std::span<const std::byte> data, std::uint32_t seed = 0);
[[nodiscard]] std::uint32_t adler32(std::span<const std::byte> data, std::uint32_t seed = 1);

}  // namespace voxelkit::io

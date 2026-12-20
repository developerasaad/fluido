// Copyright (c) 2026 Asaad Khan.
// Licensed under the Fluido Software License 1.0.
// See LICENSE.txt for details.

// PNG encoder (png_writer.hpp): 8-byte signature, IHDR, one IDAT with
// zlib-deflated filter-0 scanlines, IEND. CRC32 over chunk type + data.

#include "png_writer.hpp"

#include <cstdio>
#include <cstring>

#include <zlib.h>

namespace fluido::capture {

namespace {

constexpr std::uint8_t kSignature[8] = {0x89, 'P',  'N',  'G',
                                        0x0D, 0x0A, 0x1A, 0x0A};

// Raw scanlines, each with filter byte 0, from the RGBA byte buffer.
std::vector<std::uint8_t> raw_scanlines(
    std::uint32_t width, std::uint32_t height,
    const std::vector<std::byte>& rgba) {
    std::vector<std::uint8_t> raw;
    raw.reserve(std::size_t(height) * (std::size_t(width) * 4 + 1));
    const std::uint8_t* base =
        reinterpret_cast<const std::uint8_t*>(rgba.data());
    for (std::uint32_t y = 0; y < height; ++y) {
        raw.push_back(0);
        const std::uint8_t* row =
            base + std::size_t(y) * width * 4;
        raw.insert(raw.end(), row, row + std::size_t(width) * 4);
    }
    return raw;
}

struct ChunkWriter {
    std::vector<std::uint8_t>& out;

    void write32(std::uint32_t value) {
        out.push_back(std::uint8_t(value >> 24));
        out.push_back(std::uint8_t(value >> 16));
        out.push_back(std::uint8_t(value >> 8));
        out.push_back(std::uint8_t(value));
    }

    void chunk(const char* type, const std::uint8_t* data, std::size_t size) {
        write32(static_cast<std::uint32_t>(size));
        const std::size_t header = out.size();
        for (const char* c = type; *c != '\0'; ++c) {
            out.push_back(std::uint8_t(*c));
        }
        out.insert(out.end(), data, data + size);
        // CRC over type + data.
        std::uint32_t crc = crc32(0, nullptr, 0);
        crc = crc32(crc, reinterpret_cast<const Bytef*>(type),
                    std::strlen(type));
        crc = crc32(crc, reinterpret_cast<const Bytef*>(data),
                    static_cast<uInt>(size));
        write32(crc);
        (void)header;
    }
};

} // namespace

Result<void> write_png_rgba(const std::string& path, std::uint32_t width,
                            std::uint32_t height,
                            const std::vector<std::byte>& rgba) {
    if (width == 0 || height == 0 ||
        rgba.size() != std::size_t(width) * height * 4) {
        return std::unexpected(Error(
            ErrorCode::InvalidArgument,
            "write_png_rgba: the pixel buffer does not match the extent"));
    }

    std::vector<std::uint8_t> raw =
        raw_scanlines(width, height, rgba);

    // Deflate the raw scanline stream (PNG requires a zlib wrapper).
    uLongf compressed_bound = compressBound(static_cast<uLong>(raw.size()));
    std::vector<std::uint8_t> compressed(compressed_bound);
    uLongf compressed_size = compressed_bound;
    const int zrc = compress2(compressed.data(), &compressed_size,
                              raw.data(), static_cast<uLong>(raw.size()),
                              Z_BEST_SPEED);
    if (zrc != Z_OK) {
        return std::unexpected(Error(
            ErrorCode::IoFailure,
            "write_png_rgba: zlib compression failed"));
    }
    compressed.resize(compressed_size);

    std::vector<std::uint8_t> png;
    png.reserve(128 + compressed.size());
    png.insert(png.end(), kSignature, kSignature + 8);

    ChunkWriter writer{png};
    std::uint8_t ihdr[13];
    ihdr[0] = std::uint8_t(width >> 24);
    ihdr[1] = std::uint8_t(width >> 16);
    ihdr[2] = std::uint8_t(width >> 8);
    ihdr[3] = std::uint8_t(width);
    ihdr[4] = std::uint8_t(height >> 24);
    ihdr[5] = std::uint8_t(height >> 16);
    ihdr[6] = std::uint8_t(height >> 8);
    ihdr[7] = std::uint8_t(height);
    ihdr[8] = 8;  // bit depth
    ihdr[9] = 6;  // color type RGBA
    ihdr[10] = 0; // compression
    ihdr[11] = 0; // filter
    ihdr[12] = 0; // interlace
    writer.chunk("IHDR", ihdr, sizeof(ihdr));
    writer.chunk("IDAT", compressed.data(), compressed.size());
    writer.chunk("IEND", nullptr, 0);

    std::FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        return std::unexpected(Error(
            ErrorCode::IoFailure,
            "write_png_rgba: cannot open the output file"));
    }
    const std::size_t written = std::fwrite(png.data(), 1, png.size(), file);
    std::fclose(file);
    if (written != png.size()) {
        return std::unexpected(Error(
            ErrorCode::IoFailure,
            "write_png_rgba: the output file is truncated"));
    }
    return {};
}

} // namespace fluido::capture

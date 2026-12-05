#include "core/pch.hh"

#include "core/utils/compression.hh"

std::optional<std::vector<std::byte>> utils::compress(std::span<const std::byte> data)
{
    if(data.empty()) {
        return std::vector<std::byte> {};
    }

    auto input_size = static_cast<mz_ulong>(data.size());
    auto output_size = mz_compressBound(input_size);

    std::vector<std::byte> result;
    result.resize(static_cast<std::size_t>(output_size));

    auto result_ptr = reinterpret_cast<unsigned char*>(result.data());
    auto data_ptr = reinterpret_cast<const unsigned char*>(data.data());
    auto status = mz_compress2(result_ptr, &output_size, data_ptr, input_size, MZ_BEST_SPEED);

    if(status == MZ_OK) {
        result.resize(static_cast<std::size_t>(output_size));
        return result;
    }

    return std::nullopt;
}

std::optional<std::vector<std::byte>> utils::decompress(std::span<const std::byte> data, std::size_t size)
{
    if(size == 0) {
        if(data.empty()) {
            return std::vector<std::byte> {};
        }

        return std::nullopt;
    }

    std::vector<std::byte> result;
    result.resize(size);

    auto input_size = static_cast<mz_ulong>(data.size());
    auto output_size = static_cast<mz_ulong>(size);

    auto result_ptr = reinterpret_cast<unsigned char*>(result.data());
    auto data_ptr = reinterpret_cast<const unsigned char*>(data.data());
    auto status = mz_uncompress(result_ptr, &output_size, data_ptr, input_size);

    if(status == MZ_OK && output_size == size) {
        return result;
    }
    else {
        return std::nullopt;
    }
}

#include "wav.h"

// TODO figure out <clean-core> replacements for these
#include <fstream>
#include <string>
#include <iostream>
#include <cstdint>

namespace {
    template <typename T>
    void write(
        std::ofstream& out,
        const T&       data
    ) {
        out.write(
            reinterpret_cast<const char*>(&data),
            sizeof(T)
        );
    }

    void encode_string(
        std::ofstream&     out,
        const std::string& str
    ) {
        for (auto c: str)
            write(out, c);
    }
}

namespace vespera::io {
    // https://en.wikipedia.org/wiki/WAV
    // https://www.mmsp.ece.mcgill.ca/Documents/AudioFormats/WAVE/WAVE.html
    //
    // NOTE this is only a partial implementation, for just a single sampling format
    //
    // --- Master RIFF chunk --- (12 bytes)
    // [4] ckID   Chunk ID                                   "RIFF"
    // [4] cksize Chunk size                                 4 + 26 + 12 + (8 + M * Nc * Nz)
    // [4] WAVE ID                                           "WAVE"
    //
    // --- fmt chunk --- (26 bytes)
    // [4] ckID            Chunk ID                          "fmt "
    // [4] ckSize          Chunk size                        [16/18/40]         <- for us it's always 18
    // [2] wFormatTag      Format code                       [1/3/6/7/0xFFFE]   <- we always use 3: float data
    // [2] nChannels       Number of interleaved channels    Nc                 <- 1, Loop is mono
    // [4] nSamplesPerSec  Sampling rate (blocks per second) F                  <- audio::k_sample_rate
    // [4] nAvgBytesPerSec Data rate                         F * M * Nc
    // [2] nBlockAlign     Data block size in bytes          M * Nc
    // [2] wBitsPerSample  Bits per sample                   8 * M
    // [2] cbSize          Size of the extension             0
    //
    // --- fact chunk --- (12 bytes)
    // [4] ckID           Chunk ID                           "fact"
    // [4] ckSize         Chunk size                         4
    // [4] dwSampleLength Sample Length                      Nz                 <- Nc*Nz, but for mono Nz is fine
    //
    // --- data chunk --- (8 bytes + samples)
    // [4] ckID           Chunk ID                           "data"
    // [4] ckSize         Chunk size                         n
    // [n] sampled data   Samples                            M
    //
    void encode_wav(
        const audio::Loop&           loop,
        const std::filesystem::path& p
    ) {
        std::ofstream out(p, std::ios::binary);

        if (!out) {
            std::cerr << "Failed to open output file: " << p << '\n';
            return;
        }

        const std::uint32_t master_chunk_size = 4 + 26 + 12 + 8 + loop.m_Samples.size() * sizeof(float);
        const std::uint32_t sampling_rate     = audio::k_sample_rate;
        const std::uint16_t num_channels      = 1;

        // --- Master RIFF chunk ---
        encode_string       (out, "RIFF");
        write               (out, master_chunk_size);
        encode_string       (out, "WAVE");

        // --- fmt chunk ---
        encode_string       (out, "fmt ");
        write<std::uint32_t>(out, 18);                 // chunk size
        write<std::uint16_t>(out, 0x0003);             // format code 3 (float)
        write<std::uint16_t>(out, num_channels);       // Loop is mono
        write<std::uint32_t>(out, sampling_rate);
        write<std::uint32_t>(out, sampling_rate * num_channels * sizeof(float));
        write<std::uint16_t>(out, 4);                  // block alignment
        write<std::uint16_t>(out, 8 * sizeof(float));  // bits per sample
        write<std::uint16_t>(out, 0);                  // extension size

        // --- fact chunk ---
        encode_string       (out, "fact");
        write<std::uint32_t>(out, 4);
        write<std::uint32_t>(out, loop.m_Samples.size()); // samples per channel

        // --- data chunk ---
        encode_string       (out, "data");
        write<std::uint32_t>(out, loop.m_Samples.size() * sizeof(float));
        for (auto sample: loop.m_Samples)
            write(out, sample);
    }
}
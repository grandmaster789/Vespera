#ifndef VESPERA_IO_WAV_H
#define VESPERA_IO_WAV_H

#include "audio/audio_format.h"
#include <filesystem>

namespace vespera::io {
    void encode_wav(
        const audio::Loop&           loop,
        const std::filesystem::path& p
    );
}

#endif

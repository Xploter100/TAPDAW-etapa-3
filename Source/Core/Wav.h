// TAPDAW - por TAPELAB
// Escritura de archivos WAV de 16 bits (solo C++ estándar). Se usa para guardar las grabaciones.
#pragma once

#include <cstdint>
#include <vector>

namespace tap::wav
{
    // Devuelve los bytes de un WAV PCM de 16 bits con los datos entrelazados indicados.
    inline std::vector<uint8_t> encode16 (const int16_t* interleaved, int64_t frames, int channels, int sampleRate)
    {
        const uint32_t dataBytes = (uint32_t) (frames * channels * 2);
        std::vector<uint8_t> out;
        out.reserve (44 + dataBytes);

        auto put32 = [&out] (uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back ((uint8_t) ((v >> (8 * i)) & 0xff)); };
        auto put16 = [&out] (uint16_t v) { out.push_back ((uint8_t) (v & 0xff)); out.push_back ((uint8_t) (v >> 8)); };
        auto putTag = [&out] (const char* t) { for (int i = 0; i < 4; ++i) out.push_back ((uint8_t) t[i]); };

        putTag ("RIFF"); put32 (36 + dataBytes); putTag ("WAVE");
        putTag ("fmt "); put32 (16); put16 (1); put16 ((uint16_t) channels); put32 ((uint32_t) sampleRate);
        put32 ((uint32_t) (sampleRate * channels * 2)); put16 ((uint16_t) (channels * 2)); put16 (16);
        putTag ("data"); put32 (dataBytes);

        for (int64_t i = 0; i < frames * channels; ++i)
            put16 ((uint16_t) interleaved[i]);

        return out;
    }
}

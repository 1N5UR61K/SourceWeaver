#include "source/WavFile.h"
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <vector>

namespace src
{
namespace
{
void put16 (std::vector<uint8_t>& b, uint32_t v) { b.push_back ((uint8_t) v); b.push_back ((uint8_t) (v >> 8)); }
void put32 (std::vector<uint8_t>& b, uint32_t v) { put16 (b, v & 0xffff); put16 (b, v >> 16); }
void putTag (std::vector<uint8_t>& b, const char* t) { for (int i = 0; i < 4; ++i) b.push_back ((uint8_t) t[i]); }
} // namespace

bool writeStereoWav24 (const std::string& path, const float* left, const float* right,
                       long long numFrames, int sampleRate)
{
    const uint32_t dataBytes = (uint32_t) (numFrames * 2 * 3);
    std::vector<uint8_t> b;
    b.reserve (44 + dataBytes);

    putTag (b, "RIFF"); put32 (b, 36 + dataBytes); putTag (b, "WAVE");
    putTag (b, "fmt "); put32 (b, 16);
    put16 (b, 1);                       // PCM
    put16 (b, 2);                       // channels
    put32 (b, (uint32_t) sampleRate);
    put32 (b, (uint32_t) sampleRate * 2 * 3);
    put16 (b, 2 * 3);
    put16 (b, 24);
    putTag (b, "data"); put32 (b, dataBytes);

    for (long long i = 0; i < numFrames; ++i)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            float s = ch == 0 ? left[i] : right[i];
            if (! std::isfinite (s)) s = 0.0f;
            if (s > 1.0f) s = 1.0f;
            if (s < -1.0f) s = -1.0f;
            const int32_t v = (int32_t) std::lrint (s * 8388607.0);
            b.push_back ((uint8_t) (v & 0xff));
            b.push_back ((uint8_t) ((v >> 8) & 0xff));
            b.push_back ((uint8_t) ((v >> 16) & 0xff));
        }
    }

    FILE* f = std::fopen (path.c_str(), "wb");
    if (f == nullptr) return false;
    const bool ok = std::fwrite (b.data(), 1, b.size(), f) == b.size();
    std::fclose (f);
    return ok;
}
} // namespace src

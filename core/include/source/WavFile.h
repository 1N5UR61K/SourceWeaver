#pragma once
// Minimal WAV writer used by the offline render test (and later by Export WAV).
// JUCE-free.
#include <string>

namespace src
{
// Writes interleaved-from-planar stereo float data as a 24-bit PCM WAV.
bool writeStereoWav24 (const std::string& path, const float* left, const float* right,
                       long long numFrames, int sampleRate);
} // namespace src

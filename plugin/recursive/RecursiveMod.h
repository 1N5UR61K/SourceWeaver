// Recursive's modulation inside Sourceweaver: the 4 modulators (LFO, envelope follower, random, AD,
// drawn shape, step sequencer, macro) and the 32-row mod matrix, as in the Recursive plugin (v1.0).
// One of these runs live with the processor's chain; the .wav export makes its own for its own chain.
// Audio thread: run() every 64 samples, then read the modulated knob values with value(). No locks,
// no allocation.
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "mod/modulators.h"
#include "RecursiveParams.h"

namespace recursive
{
class Modulation
{
public:
    explicit Modulation (juce::AudioProcessorValueTreeState&);

    void prepare (double sampleRate);
    void reset();

    /** True when at least one modulator is switched on (otherwise nothing needs to run). */
    bool anyOn() const noexcept;
    /** The envelope followers listen to the chain's input. */
    void listen (const float* l, const float* r, int n) noexcept;
    /** Advance the modulators by len samples and work out every target's modulated value. */
    /** noteOn = a MIDI note started (restarts only modulators with Note retrig on, or a one-shot Shape);
        restart = the transport (re)started (restarts all). */
    void run (int len, const mmfx::ModClock& clock, bool noteOn, bool restart, bool paused) noexcept;
    /** Forget the modulated values (every knob back to its own setting). */
    void clear() noexcept;
    bool active() const noexcept { return numOverrides > 0; }
    /** A knob's value with the modulation applied (its own value when it is not a target). */
    float value (const std::atomic<float>* raw) const noexcept;

    mmfx::Modulator& modulator (int i) { return mods[(size_t) i]; }
    /** Hands a drawn curve / step pattern to the audio thread (picked up at the next run()). */
    void setData (int i, const mmfx::ModData& d) { boxes[(size_t) i].publish (d); }

    /** For the knob rings: each matrix row's target, normalised 0..1, right now (-1 = idle). */
    std::array<std::atomic<float>, params::kModRows> rowShown;

private:
    struct ModRaw
    {
        std::atomic<float>* type; std::atomic<float>* sync; std::atomic<float>* rate; std::atomic<float>* note;
        std::atomic<float>* wave; std::atomic<float>* shape; std::atomic<float>* phase; std::atomic<float>* rndph;
        std::atomic<float>* atk; std::atomic<float>* rel; std::atomic<float>* thresh; std::atomic<float>* gain;
        std::atomic<float>* model; std::atomic<float>* speed; std::atomic<float>* curve; std::atomic<float>* skew;
        std::atomic<float>* oneshot; std::atomic<float>* steps; std::atomic<float>* slope; std::atomic<float>* slamt;
        std::atomic<float>* macro;
    };
    struct RowRaw { std::atomic<float>* src; std::atomic<float>* dst; std::atomic<float>* amt; };
    struct Override { const std::atomic<float>* raw; float value; };

    std::array<mmfx::Modulator, params::kMods> mods;
    std::array<mmfx::LatestBox<mmfx::ModData>, params::kMods> boxes;
    mmfx::ModData scratch;
    std::array<ModRaw, params::kMods> modRaw {};
    std::array<RowRaw, params::kModRows> rowRaw {};
    std::array<std::atomic<float>*, params::kMods> bipRaw {};
    std::array<std::atomic<float>*, params::kMods> retrigRaw {};   // Note retrig switches (Recursive v1.5)   // Unipolar / Bipolar switches
    float polarised (int m) const noexcept;                     // a modulator's output after its switch: 0..1 or -1..1
    std::vector<juce::RangedAudioParameter*> destParams;   // params::modDestinations() (nullptr = not in Sourceweaver)
    std::vector<std::atomic<float>*> destRaw;
    std::array<Override, params::kModRows> overrides {};
    int numOverrides = 0;
};
} // namespace recursive

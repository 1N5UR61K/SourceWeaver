// Recursive's modulation (ported from the Recursive plugin's runModulation, v1.0).
#include "RecursiveMod.h"

namespace recursive
{
Modulation::Modulation (juce::AudioProcessorValueTreeState& s)
{
    for (const auto& d : params::modDestinations())
    {
        destParams.push_back (s.getParameter (d));
        destRaw.push_back (s.getRawParameterValue (d));
    }
    for (int m = 0; m < params::kMods; ++m)
    {
        auto raw = [&] (const char* w) { return s.getRawParameterValue (params::modId (m, w)); };
        modRaw[(size_t) m] = { raw ("type"), raw ("sync"), raw ("rate"), raw ("note"), raw ("wave"), raw ("shape"), raw ("phase"),
                               raw ("rndph"), raw ("atk"), raw ("rel"), raw ("thresh"), raw ("gain"), raw ("model"), raw ("speed"),
                               raw ("curve"), raw ("skew"), raw ("oneshot"), raw ("steps"), raw ("slope"), raw ("slamt"), raw ("macro") };
        bipRaw[(size_t) m] = raw ("bip");
        retrigRaw[(size_t) m] = raw ("retrig");
        boxes[(size_t) m].publish (mmfx::ModData {});
    }
    for (int r = 0; r < params::kModRows; ++r)
    {
        rowRaw[(size_t) r] = { s.getRawParameterValue (params::rowId (r, "src")), s.getRawParameterValue (params::rowId (r, "dst")),
                               s.getRawParameterValue (params::rowId (r, "amt")) };
        rowShown[(size_t) r].store (-1.0f);
    }
}

void Modulation::prepare (double sampleRate)
{
    for (auto& m : mods) m.prepare (sampleRate);
}

void Modulation::reset()
{
    for (auto& m : mods) m.reset();
    clear();
}

bool Modulation::anyOn() const noexcept
{
    for (const auto& r : modRaw)
        if (r.type->load (std::memory_order_relaxed) > 0.5f) return true;
    return false;
}

void Modulation::listen (const float* l, const float* r, int n) noexcept
{
    for (auto& m : mods) m.listen (l, r, n);
}

void Modulation::clear() noexcept
{
    numOverrides = 0;
    for (auto& rs : rowShown) rs.store (-1.0f, std::memory_order_relaxed);
}

float Modulation::value (const std::atomic<float>* raw) const noexcept
{
    for (int i = 0; i < numOverrides; ++i)
        if (overrides[(size_t) i].raw == raw) return overrides[(size_t) i].value;
    return raw->load (std::memory_order_relaxed);
}

// A modulator's output with its Unipolar / Bipolar switch applied: 0..1 or -1..1.
float Modulation::polarised (int m) const noexcept
{
    const auto& mod = mods[(size_t) m];
    const float v = mod.value();
    const bool natural = mmfx::Modulator::bipolar (mod.params.type);
    const bool want = bipRaw[(size_t) m] != nullptr && bipRaw[(size_t) m]->load (std::memory_order_relaxed) > 0.5f;
    if (natural && ! want) return 0.5f + 0.5f * v;
    if (! natural && want) return 2.0f * v - 1.0f;
    return v;
}

void Modulation::run (int len, const mmfx::ModClock& clock, bool noteOn, bool restart, bool paused) noexcept
{
    // 1. The modulators (their own knobs can be modulated too: last step's values).
    for (int m = 0; m < params::kMods; ++m)
    {
        auto& mod = mods[(size_t) m];
        const auto& R = modRaw[(size_t) m];
        auto F = [this] (std::atomic<float>* a) { return value (a); };
        auto I = [] (std::atomic<float>* a) { return juce::roundToInt (a->load (std::memory_order_relaxed)); };
        auto& p = mod.params;
        p.type = I (R.type);
        if (p.type == mmfx::Modulator::OFF) { mod.tick (len, clock, false); continue; }
        p.sync = I (R.sync) == 1;
        p.rateHz = F (R.rate);
        p.note = I (R.note);
        p.wave = I (R.wave);
        p.shape = F (R.shape);
        p.phase = F (R.phase);
        p.randomPhase = R.rndph->load() > 0.5f;
        p.attackMs = F (R.atk);
        p.releaseMs = F (R.rel);
        p.thresholdDb = F (R.thresh);
        p.gainDb = F (R.gain);
        p.model = I (R.model);
        p.speed = F (R.speed);
        p.curve = F (R.curve);
        p.skew = F (R.skew);
        p.oneShot = I (R.oneshot) == 1;
        p.steps = I (R.steps);
        p.slope = I (R.slope);
        p.slopeAmount = F (R.slamt);
        p.macro = F (R.macro);
        if (boxes[(size_t) m].fetch (scratch)) mod.setData (scratch);
        // Stopped: hold still (the envelope follower still listens, the Macro still turns).
        if (paused && p.type != mmfx::Modulator::ENV && p.type != mmfx::Modulator::MACRO) continue;
        // A note restarts the cycle only with Note retrig on (a one-shot Shape always: it is played by notes).
        const bool byNote = noteOn && ((retrigRaw[(size_t) m] != nullptr && retrigRaw[(size_t) m]->load (std::memory_order_relaxed) > 0.5f)
                                       || (p.type == mmfx::Modulator::SHAPE && p.oneShot));
        mod.tick (len, clock, restart || byNote, byNote && ! restart);
    }

    // 2. The matrix: add every row's amount x modulator onto its target (in the knob's 0..1 range).
    struct Acc { const std::atomic<float>* raw; juce::RangedAudioParameter* prm; float norm; };
    std::array<Acc, params::kModRows> acc {};
    std::array<int, params::kModRows> rowAcc {};
    int numAcc = 0;
    const int numDest = (int) destRaw.size();
    for (int r = 0; r < params::kModRows; ++r)
    {
        const auto& R = rowRaw[(size_t) r];
        const int src = juce::roundToInt (R.src->load()), dst = juce::roundToInt (R.dst->load());
        rowAcc[(size_t) r] = -1;
        if (src < 1 || src > params::kMods || dst < 1 || dst > numDest || destRaw[(size_t) (dst - 1)] == nullptr) continue;
        const auto* raw = destRaw[(size_t) (dst - 1)];
        int a = 0;
        while (a < numAcc && acc[(size_t) a].raw != raw) ++a;
        if (a == numAcc)
        {
            auto* prm = destParams[(size_t) (dst - 1)];
            acc[(size_t) a] = { raw, prm, prm->convertTo0to1 (raw->load()) };
            ++numAcc;
        }
        const auto& mod = mods[(size_t) (src - 1)];
        const float v = mod.params.type == mmfx::Modulator::OFF ? 0.0f : polarised (src - 1);
        acc[(size_t) a].norm += R.amt->load() * v;
        rowAcc[(size_t) r] = a;
    }
    for (int a = 0; a < numAcc; ++a)
    {
        acc[(size_t) a].norm = juce::jlimit (0.0f, 1.0f, acc[(size_t) a].norm);
        overrides[(size_t) a] = { acc[(size_t) a].raw, acc[(size_t) a].prm->convertFrom0to1 (acc[(size_t) a].norm) };
    }
    numOverrides = numAcc;
    for (int r = 0; r < params::kModRows; ++r)
        rowShown[(size_t) r].store (rowAcc[(size_t) r] < 0 ? -1.0f : acc[(size_t) rowAcc[(size_t) r]].norm, std::memory_order_relaxed);
}
} // namespace recursive

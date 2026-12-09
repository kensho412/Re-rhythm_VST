#pragma once
// All 15 terrain images are embedded in the binary and preprocessed once per process
// (shared by every plugin instance) so switching/blending terrains never stalls.
//
// Preprocessing mirrors TD base2/base1: image -> luminance (Mono TOP) -> blur -> res.
// Because blur and resample are linear, averaging the preprocessed maps equals TD's
// "average the selected images, then blur", so runtime blending is just a weighted sum.

#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <thread>
#include <vector>

class TerrainBank
{
public:
    static constexpr int numTerrains = 15;
    static constexpr int hiRes = 600;   // display map (TD res1 600x600 in base1)
    static constexpr int loRes = 64;    // physics map (TD terr_phys 64x64)

    TerrainBank();
    ~TerrainBank();

    bool isReady() const noexcept { return ready.load (std::memory_order_acquire); }

    // Row 0 = bottom (TD/OpenGL convention). Valid only when isReady().
    const float* hi (int i) const noexcept { return hiMaps[(size_t) i].data(); }
    const float* lo (int i) const noexcept { return loMaps[(size_t) i].data(); }

    static const char* name (int i);
    static const char* code (int i);       // OSC codes used in the TD/Max patch (jp, us, ...)
    static int defaultIndex() { return 6; } // Japan (data/settings.xml)

private:
    void loadAll();

    std::array<std::vector<float>, numTerrains> hiMaps, loMaps;
    std::atomic<bool> ready { false };
    std::thread loader;
};

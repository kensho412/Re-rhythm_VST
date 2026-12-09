#pragma once
// All 15 terrain images are embedded in the binary and preprocessed once per process
// (shared by every plugin instance) so switching/blending terrains never stalls.
//
// Preprocessing mirrors TD base2/base1: image -> luminance (Mono TOP) -> blur -> res.
// Because blur and resample are linear, averaging the preprocessed maps equals TD's
// "average the selected images, then blur", so runtime blending is just a weighted sum.

#include <juce_core/juce_core.h>
#include "TerrainCatalog.h"
#include <array>
#include <atomic>
#include <thread>
#include <vector>

class TerrainBank
{
public:
    static constexpr int numCountries = TerrainCatalog::numCountries;   // 15
    static constexpr int numMaps = TerrainCatalog::numMaps;             // 39 group priors
    static constexpr int hiRes = 600;   // display map (TD res1 600x600 in base1)
    static constexpr int loRes = 64;    // physics map (TD terr_phys 64x64)

    TerrainBank();
    ~TerrainBank();

    bool isReady() const noexcept { return ready.load (std::memory_order_acquire); }

    // Map index = TerrainCatalog::countries[c].firstMap + variant. Row 0 = bottom (TD/OpenGL
    // convention). Valid only when isReady().
    const float* hi (int map) const noexcept { return hiMaps[(size_t) map].data(); }
    const float* lo (int map) const noexcept { return loMaps[(size_t) map].data(); }

    static const char* name (int country) { return TerrainCatalog::countries[country].name; }
    static const char* code (int country) { return TerrainCatalog::countries[country].code; }
    static int numVariants (int country) { return TerrainCatalog::countries[country].numVariants; }
    static const char* variantLabel (int country, int v)
    {
        return TerrainCatalog::variants[TerrainCatalog::countries[country].firstMap + v].label;
    }
    static int mapIndex (int country, int v)
    {
        const auto& c = TerrainCatalog::countries[country];
        return c.firstMap + (v < 0 ? 0 : (v >= c.numVariants ? c.numVariants - 1 : v));
    }
    static int defaultCountry() { return 6; } // Japan (data/settings.xml)

private:
    void loadAll();

    std::array<std::vector<float>, numMaps> hiMaps, loMaps;
    std::atomic<bool> ready { false };
    std::thread loader;
};

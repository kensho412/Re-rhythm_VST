#pragma once
// All 39 terrain images are embedded in the binary and preprocessed once per process
// (shared by every plugin instance) so switching/blending terrains never stalls.
//
// Preprocessing mirrors TD base2/base1: image -> luminance (Mono TOP) -> blur -> res.
// Because blur and resample are linear, averaging the preprocessed maps equals TD's
// "average the selected images, then blur", so runtime blending is just a weighted sum.

#include <juce_core/juce_core.h>
#include "TerrainCatalog.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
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
    static int defaultMap() { return mapIndex (defaultCountry(), TerrainCatalog::countries[defaultCountry()].defaultVariant); }

    // Country of a map index (groups of one country are contiguous in the catalog).
    static int countryOf (int map)
    {
        for (int c = numCountries - 1; c >= 0; --c)
            if (map >= TerrainCatalog::countries[c].firstMap) return c;
        return 0;
    }
    static const char* groupLabel (int map) { return TerrainCatalog::variants[map].label; }

    // "NM", "WM", ... from labels such as "San Borja-NM" or "LM".
    static juce::String groupKind (int map)
    {
        const juce::String l (groupLabel (map));
        return l.containsChar ('-') ? l.fromLastOccurrenceOf ("-", false, false) : l;
    }
    static juce::String groupKindDescription (const juce::String& kind)
    {
        if (kind == "NM") return "non-musicians";
        if (kind == "WM") return "musicians (Western)";
        if (kind == "LM") return "musicians (local)";
        if (kind == "DA") return "dancers";
        if (kind == "ST") return "students";
        if (kind == "OL") return "online";
        return {};
    }

    // Selection = bit m set <=> group prior m is on. Equal-weight average of the selected maps
    // into dst (hi: hiRes^2 floats, lo: loRes^2 floats). Returns the number of maps mixed
    // (dst is all zeros when 0). Valid only when isReady().
    using Selection = uint64_t;
    static_assert (numMaps <= 64, "Selection is a 64-bit mask");
    static int count (Selection s) noexcept { int n = 0; for (; s != 0; s &= s - 1) ++n; return n; }
    int blendHi (Selection s, float* dst) const noexcept { return blend (s, dst, hiMaps, (size_t) hiRes * hiRes); }
    int blendLo (Selection s, float* dst) const noexcept { return blend (s, dst, loMaps, (size_t) loRes * loRes); }

    // Common <-> unique shaping of a mix (v0.5.0).
    // Dark (low) = a pit the ball settles in = a rhythm the group prefers. Pit depth below a
    // ceiling is what a group "has", so
    //   ceil = per-pixel maximum over the selected groups: a pit survives in ceil only where
    //          EVERY group has it (the rhythms all groups share),
    //   mean - ceil: zero where the groups agree, deep where only some groups have a pit
    //          (what sets a region apart).
    // focus in [-1, 1]: 0 = plain mean, -1 = ceil ("common"), +1 = mean with the mean - ceil
    // pits deepened ("unique", v0.5.0 second take: a pure mean - ceil was flat wherever the
    // groups agree). COMMON is rescaled to the mean's [min, max], UNIQUE to the mean's average and
    // standard deviation, so the physics keeps about the same relief. With fewer than 2 groups (or identical groups) an end that has no
    // relief falls back to the mean, so focus does nothing.
    // Returns the number of maps mixed. Valid only when isReady().
    int statsHi (Selection s, float* mean, float* ceil) const noexcept { return stats (s, mean, ceil, hiMaps, (size_t) hiRes * hiRes); }
    int statsLo (Selection s, float* mean, float* ceil) const noexcept { return stats (s, mean, ceil, loMaps, (size_t) loRes * loRes); }

    static constexpr float uniqueBoost = 2.0f;   // how hard UNIQUE deepens the non-shared pits

    static void shape (const float* mean, const float* ceil, float focus, float* dst, size_t n) noexcept
    {
        focus = focus < -1.0f ? -1.0f : (focus > 1.0f ? 1.0f : focus);
        float lo = mean[0], hi = mean[0];
        double sum = 0.0, sum2 = 0.0;
        for (size_t k = 0; k < n; ++k)
        {
            lo = std::min (lo, mean[k]); hi = std::max (hi, mean[k]);
            sum += mean[k]; sum2 += (double) mean[k] * mean[k];
        }
        if (std::abs (focus) < 1e-6f || hi - lo < 1e-9f) { std::copy (mean, mean + n, dst); return; }
        const double mAvg = sum / (double) n;
        const double mSd  = std::sqrt (std::max (0.0, sum2 / (double) n - mAvg * mAvg));

        const bool common = focus < 0.0f;
        const float a = std::abs (focus);
        // COMMON end: ceil, stretched to the mean's [min, max].
        // UNIQUE end: the mean with its non-shared pits deepened (mean + boost * (mean - ceil)),
        // so the mean's hills and valleys stay; brought back to the mean's average and spread
        // (standard deviation), so a few very deep pits cannot squash the rest flat.
        auto endAt = [&] (size_t k) { return common ? ceil[k] : mean[k] + uniqueBoost * (mean[k] - ceil[k]); };

        float elo = endAt (0), ehi = endAt (0);
        double esum = 0.0, esum2 = 0.0;
        for (size_t k = 0; k < n; ++k)
        {
            const float e = endAt (k);
            elo = std::min (elo, e); ehi = std::max (ehi, e);
            esum += e; esum2 += (double) e * e;
        }
        if (ehi - elo < 1e-6f * (hi - lo) + 1e-9f) { std::copy (mean, mean + n, dst); return; }
        const double eAvg = esum / (double) n;
        const double eSd  = std::sqrt (std::max (0.0, esum2 / (double) n - eAvg * eAvg));

        for (size_t k = 0; k < n; ++k)
        {
            const float e = common ? lo + (endAt (k) - elo) * (hi - lo) / (ehi - elo)
                                   : (float) (mAvg + ((double) endAt (k) - eAvg) * (mSd / std::max (eSd, 1e-12)));
            dst[k] = mean[k] + (e - mean[k]) * a;
        }
    }

private:
    void loadAll();

    static int stats (Selection s, float* mean, float* ceil, const std::array<std::vector<float>, numMaps>& src, size_t n) noexcept
    {
        const int cnt = blend (s, mean, src, n);
        if (cnt == 0) { std::fill (ceil, ceil + n, 0.0f); return 0; }
        std::fill (ceil, ceil + n, -1e30f);
        for (int m = 0; m < numMaps; ++m)
        {
            if ((s >> m & 1) == 0) continue;
            const float* p = src[(size_t) m].data();
            for (size_t k = 0; k < n; ++k) ceil[k] = std::max (ceil[k], p[k]);
        }
        return cnt;
    }

    static int blend (Selection s, float* dst, const std::array<std::vector<float>, numMaps>& src, size_t n) noexcept
    {
        std::fill (dst, dst + n, 0.0f);
        int cnt = 0;
        for (int m = 0; m < numMaps; ++m)
        {
            if ((s >> m & 1) == 0) continue;
            const float* p = src[(size_t) m].data();
            for (size_t k = 0; k < n; ++k) dst[k] += p[k];
            ++cnt;
        }
        if (cnt > 1)
            for (size_t k = 0; k < n; ++k) dst[k] /= (float) cnt;
        return cnt;
    }

    std::array<std::vector<float>, numMaps> hiMaps, loMaps;
    std::atomic<bool> ready { false };
    std::thread loader;
};

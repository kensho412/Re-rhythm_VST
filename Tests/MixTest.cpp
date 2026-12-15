// Terrain selection / mixing test (v0.4.0, common/unique focus v0.5.0):
//  1. every group prior has its own on/off parameter; groups of the same country can be on together,
//  2. the physics map converges to the equal-weight average of the selected groups,
//  3. v0.1-v0.3 saved states (countryN + variantN) load as the matching single groups,
//  4. a v0.4 state round-trips.
#include "../Source/PluginProcessor.h"
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <vector>

namespace
{
int fails = 0;
void check (bool ok, const char* what) { std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what); if (! ok) ++fails; }

void setGroups (TriSystemProcessor& p, std::initializer_list<int> on)
{
    for (int m = 0; m < TerrainBank::numMaps; ++m)
        p.apvts.getParameter (ParamID::group (m))->setValueNotifyingHost (0.0f);
    for (int m : on)
        p.apvts.getParameter (ParamID::group (m))->setValueNotifyingHost (1.0f);
}

TerrainBank::Selection mask (std::initializer_list<int> on)
{
    TerrainBank::Selection s = 0;
    for (int m : on) s |= (TerrainBank::Selection) 1 << m;
    return s;
}

void run (TriSystemProcessor& p, double seconds)
{
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < (int) (seconds * 48000.0 / 512); ++i) p.processBlock (buf, midi);
}

// Max abs difference between the processor's physics map and the equal-weight average of `maps`.
float mixError (TriSystemProcessor& p, std::initializer_list<int> maps)
{
    std::array<float, tri::MAP * tri::MAP> got;
    p.copyPhysicsMap (got);
    float err = 0.0f;
    for (size_t k = 0; k < got.size(); ++k)
    {
        float want = 0.0f;
        for (int m : maps) want += p.bank->lo (m)[k];
        want /= (float) maps.size();
        err = std::max (err, std::abs (got[k] - want));
    }
    return err;
}

// Independent re-implementation of the common/unique shaping on the physics maps.
std::vector<float> expectedFocus (TriSystemProcessor& p, std::initializer_list<int> maps, float focus)
{
    const size_t n = (size_t) tri::MAP * tri::MAP;
    std::vector<float> mean (n, 0.0f), fl (n, -1e9f), out (n);
    for (int m : maps)
        for (size_t k = 0; k < n; ++k) { mean[k] += p.bank->lo (m)[k] / (float) maps.size(); fl[k] = std::max (fl[k], p.bank->lo (m)[k]); }
    std::vector<float> end (n);
    for (size_t k = 0; k < n; ++k) end[k] = focus < 0 ? fl[k] : mean[k] + 2.0f * (mean[k] - fl[k]);
    const auto [mlo, mhi] = std::minmax_element (mean.begin(), mean.end());
    const auto [elo, ehi] = std::minmax_element (end.begin(), end.end());
    auto avgSd = [] (const std::vector<float>& v) {
        double s = 0, s2 = 0; for (float x : v) { s += x; s2 += (double) x * x; }
        const double a = s / (double) v.size(); return std::pair<double, double> { a, std::sqrt (s2 / (double) v.size() - a * a) };
    };
    const auto [ma, ms] = avgSd (mean);
    const auto [ea, es] = avgSd (end);
    for (size_t k = 0; k < n; ++k)
    {
        const float e = focus < 0 ? *mlo + (end[k] - *elo) / (*ehi - *elo) * (*mhi - *mlo)
                                  : (float) (ma + (end[k] - ea) * ms / es);
        out[k] = mean[k] + (e - mean[k]) * std::abs (focus);
    }
    return out;
}

float mapError (TriSystemProcessor& p, const std::vector<float>& want)
{
    std::array<float, tri::MAP * tri::MAP> got;
    p.copyPhysicsMap (got);
    float err = 0.0f;
    for (size_t k = 0; k < got.size(); ++k) err = std::max (err, std::abs (got[k] - want[k]));
    return err;
}

void setFocus (TriSystemProcessor& p, float f)
{
    auto* prm = p.apvts.getParameter (ParamID::mixFocus);
    prm->setValueNotifyingHost (prm->convertTo0to1 (f));
}

std::unique_ptr<juce::XmlElement> stateOf (TriSystemProcessor& p)
{
    juce::MemoryBlock mb;
    p.getStateInformation (mb);
    return juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
}

void load (TriSystemProcessor& p, const juce::XmlElement& xml)
{
    juce::MemoryBlock mb;
    juce::AudioProcessor::copyXmlToBinary (xml, mb);
    p.setStateInformation (mb.getData(), (int) mb.getSize());
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    TriSystemProcessor proc;
    proc.prepareToPlay (48000.0, 512);
    while (! proc.bank->isReady()) juce::Thread::sleep (10);

    // catalog indices
    const int jpWM = 15, jpLM = 16, jpST = 17, usNYCNM = 32, boliviaTsimane = 1, chinaNM = 11, usBostonST = 33;
    check (juce::String (TerrainBank::groupLabel (jpLM)) == "LM" && TerrainBank::countryOf (jpLM) == 6, "catalog: Japan LM");
    check (ParamID::group (usNYCNM) == "grp_US_NYCNM", "param id grp_US_NYCNM");

    int ids = 0;
    for (int m = 0; m < TerrainBank::numMaps; ++m) ids += proc.apvts.getParameter (ParamID::group (m)) != nullptr;
    check (ids == TerrainBank::numMaps, "39 group parameters");
    check (proc.readTerrainSelection() == mask ({ jpWM }), "default = Japan WM");

    // Default terrain after the first frames equals Japan WM exactly.
    run (proc, 0.2);
    check (mixError (proc, { jpWM }) < 1e-5f, "initial map = Japan WM");

    // Three groups of the same country + one other country.
    setGroups (proc, { jpWM, jpLM, jpST, usNYCNM });
    check (proc.readTerrainSelection() == mask ({ jpWM, jpLM, jpST, usNYCNM }), "selection mask, same-country groups together");
    run (proc, 0.55);   // ~ one time constant: not there yet
    const float early = mixError (proc, { jpWM, jpLM, jpST, usNYCNM });
    run (proc, 8.0);
    const float late = mixError (proc, { jpWM, jpLM, jpST, usNYCNM });
    std::printf ("      mix error after 0.55 s %.4f, after 8.55 s %.6f\n", early, late);
    check (early > 1e-3f && late < 1e-4f, "map glides to the equal-weight average of 4 groups");

    // Common/unique focus (v0.5.0).
    check (proc.apvts.getParameter (ParamID::mixFocus) != nullptr
           && std::abs (proc.readMixFocus()) < 1e-6f, "mixFocus parameter, default 0 (plain average)");
    for (float f : { -1.0f, -0.5f, 0.6f, 1.0f })
    {
        setFocus (proc, f);
        run (proc, 8.0);
        const float err = mapError (proc, expectedFocus (proc, { jpWM, jpLM, jpST, usNYCNM }, f));
        std::printf ("      focus %+.1f: error %.6f\n", f, err);
        check (err < 1e-4f, "focus shapes the 4-group mix (COMMON = max, UNIQUE = mean + 2(mean - max))");
    }
    {
        // focus -1 and +1 are different terrains
        setFocus (proc, -1.0f); run (proc, 8.0);
        std::array<float, tri::MAP * tri::MAP> got; proc.copyPhysicsMap (got);
        const auto common = expectedFocus (proc, { jpWM, jpLM, jpST, usNYCNM }, -1.0f);
        const auto unique = expectedFocus (proc, { jpWM, jpLM, jpST, usNYCNM }, 1.0f);
        float dc = 0, du = 0;
        for (size_t k = 0; k < got.size(); ++k) { dc += std::abs (got[k] - common[k]); du += std::abs (got[k] - unique[k]); }
        check (dc < du * 0.01f, "focus -1 and +1 give different terrains");
        // UNIQUE keeps relief: its spread (std) equals the mean's, not flattened
        const auto plain = expectedFocus (proc, { jpWM, jpLM, jpST, usNYCNM }, 0.0f);
        auto sd = [] (const std::vector<float>& v) { double s = 0, s2 = 0; for (float x : v) { s += x; s2 += (double) x * x; }
                                                     const double a = s / (double) v.size(); return std::sqrt (s2 / (double) v.size() - a * a); };
        std::printf ("      spread: mean %.4f unique %.4f\n", sd (plain), sd (unique));
        check (std::abs (sd (unique) - sd (plain)) < 1e-3 * sd (plain) + 1e-6, "UNIQUE keeps the mean's relief (same spread)");
    }
    setGroups (proc, { jpLM });
    setFocus (proc, 1.0f);
    run (proc, 8.0);
    check (mixError (proc, { jpLM }) < 1e-4f, "one group: focus has no effect");
    {
        setGroups (proc, { jpLM, usNYCNM });
        setFocus (proc, -0.7f);
        const auto st = stateOf (proc);
        setFocus (proc, 0.3f);
        load (proc, *st);
        check (std::abs (proc.readMixFocus() + 0.7f) < 1e-3f, "focus round trips through the state");
        st->removeChildElement (st->getChildByAttribute ("id", ParamID::mixFocus), true);
        setFocus (proc, 0.9f);
        load (proc, *st);
        check (std::abs (proc.readMixFocus()) < 1e-6f, "pre-0.5 state (no focus) loads as plain average");
    }
    setFocus (proc, 0.0f);

    // All off -> system stops (no MIDI, inactive).
    setGroups (proc, {});
    run (proc, 0.1);
    check (! proc.vis.active.load(), "no group -> system stopped");

    // v0.3 state: Bolivia on with variant 1 (Tsimane-NM), China on (no variant param),
    // US on with variant 2 (Boston-ST), Japan off with variant 1.
    {
        juce::XmlElement legacy ("TriSystem");
        auto add = [&legacy] (const juce::String& id, double v) {
            auto* e = legacy.createNewChildElement ("PARAM"); e->setAttribute ("id", id); e->setAttribute ("value", v);
        };
        for (int c = 0; c < TerrainBank::numCountries; ++c) add (ParamID::legacyCountry (c), (c == 0 || c == 4 || c == 13) ? 1.0 : 0.0);
        add (ParamID::legacyVariant (0), 1.0);
        add (ParamID::legacyVariant (13), 2.0);
        add (ParamID::legacyVariant (6), 1.0);
        add (ParamID::syncDiv, 5.0);
        load (proc, legacy);
        check (proc.readTerrainSelection() == mask ({ boliviaTsimane, chinaNM, usBostonST }), "v0.3 state migrates to Bolivia Tsimane-NM + China NM + US Boston-ST");
        check (juce::roundToInt (proc.apvts.getRawParameterValue (ParamID::syncDiv)->load()) == 5, "other parameters of the old state kept");
        const auto st = stateOf (proc);
        check (st->getChildByAttribute ("id", "country0") == nullptr, "old ids not written back");
    }

    // v0.4 round trip with two groups of one country.
    {
        setGroups (proc, { jpLM, jpST });
        const auto st = stateOf (proc);
        setGroups (proc, { chinaNM });
        load (proc, *st);
        check (proc.readTerrainSelection() == mask ({ jpLM, jpST }), "v0.4 state round trip");
    }

    // Garbage / empty states must not crash.
    proc.setStateInformation ("xyz", 3);
    { juce::XmlElement empty ("TriSystem"); load (proc, empty); }
    std::printf ("      empty state -> selection %llx\n", (unsigned long long) proc.readTerrainSelection());
    check (true, "garbage / empty state loads without crashing");

    std::printf ("fails=%d\n", fails);
    return fails ? 1 : 0;
}

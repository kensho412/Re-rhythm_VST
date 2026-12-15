// Renders the editor off screen to PNG files (the OpenGL 3D view stays blank):
//   <out>/editor.png        default state
//   <out>/editor_clicked.png after simulated clicks on group rows and a country name
//   <out>/editor_note60/61/62/64.png  all three corners on one key (C, C#, D, E)
// usage: TriEditorSnapshot <out dir>
#include "../Source/PluginEditor.h"
#include <algorithm>
#include <vector>

namespace
{
void save (juce::Component& c, const juce::File& f)
{
    const auto img = c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat().writeImageToStream (img, os);
    std::printf ("%s\n", f.getFullPathName().toRawUTF8());
}

juce::Component* findMap (juce::Component& root)
{
    for (auto* c : root.getChildren())
        if (dynamic_cast<TerrainMap*> (c) != nullptr) return c;
    return nullptr;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File out (argc > 1 ? argv[1] : ".");
    TriSystemProcessor proc;
    while (! proc.bank->isReady()) juce::Thread::sleep (10);
    {   // run the system briefly so the ball and orbit show on the drop pad
        proc.prepareToPlay (48000.0, 512);
        auto* dx = proc.apvts.getParameter (ParamID::dropX);
        auto* dz = proc.apvts.getParameter (ParamID::dropZ);
        dx->setValueNotifyingHost (dx->convertTo0to1 (-35.0f));
        dz->setValueNotifyingHost (dz->convertTo0to1 (40.0f));
        proc.requestDrop();
        juce::AudioBuffer<float> buf (2, 512);
        juce::MidiBuffer midi;
        for (int i = 0; i < 40; ++i) proc.processBlock (buf, midi);
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
    save (*ed, out.getChildFile ("editor.png"));

    for (int m : { 16, 17, 32 })   // + Japan LM, Japan ST, US NYC-NM (Japan WM is on by default)
        proc.apvts.getParameter (ParamID::group (m))->setValueNotifyingHost (1.0f);
    juce::MessageManager::getInstance()->runDispatchLoopUntil (300);

    // Simulated clicks on group rows: Japan LM and Japan ST off again, Bolivia Tsimane-NM on,
    // then the "Korea" name (all Korea groups on).
    auto& mapC = *static_cast<TerrainMap*> (findMap (*ed));
    auto click = [&mapC] (juce::Point<float> p) {
        const auto now = juce::Time::getCurrentTime();
        juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), p, {}, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &mapC, &mapC, now, p, now, 1, false);
        mapC.mouseMove (e);
        mapC.mouseDown (e);
    };
    for (const auto& ch : mapC.getChips())
        if (ch.map == 16 || ch.map == 17 || ch.map == 1) click (ch.bounds.getCentre());
    for (const auto& cd : mapC.getCards())
        if (cd.country == 7) click (cd.title.getCentre());
    juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
    std::printf ("selection after clicks %llx (want Japan WM, US NYC-NM, Bolivia Tsimane, Korea x3)\n",
                 (unsigned long long) proc.readTerrainSelection());
    const auto want = (1ull << 15) | (1ull << 32) | (1ull << 1) | (7ull << 18);
    const bool ok = proc.readTerrainSelection() == want;
    std::printf ("%s\n", ok ? "clicks ok" : "clicks FAIL");
    save (*ed, out.getChildFile ("editor_clicked.png"));

    // All three corners on one white key, then on one black key: badges 1, 2, 3 stacked bottom-up.
    for (int note : { 60, 61, 62, 64 })
    {
        for (int i = 0; i < 3; ++i)
        {
            auto* prm = proc.apvts.getParameter (ParamID::note (i));
            prm->setValueNotifyingHost (prm->convertTo0to1 ((float) note));
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);
        save (*ed, out.getChildFile ("editor_note" + juce::String (note) + ".png"));
    }
    ed.reset();

    // Common / mean / unique display maps of Japan WM + Botswana Etsha-LM (v0.5.0).
    {
        const size_t n = (size_t) TerrainBank::hiRes * TerrainBank::hiRes;
        std::vector<float> mean (n), ce (n), dst (n);
        const TerrainBank::Selection sel = (1ull << 15) | (1ull << 5);
        proc.bank->statsHi (sel, mean.data(), ce.data());
        for (float f : { -1.0f, 0.0f, 1.0f })
        {
            TerrainBank::shape (mean.data(), ce.data(), f, dst.data(), n);
            const auto [lo, hi] = std::minmax_element (dst.begin(), dst.end());
            juce::Image img (juce::Image::RGB, TerrainBank::hiRes, TerrainBank::hiRes, false);
            for (int y = 0; y < TerrainBank::hiRes; ++y)
                for (int x = 0; x < TerrainBank::hiRes; ++x)
                {
                    const float t = (dst[(size_t) (TerrainBank::hiRes - 1 - y) * TerrainBank::hiRes + x] - *lo) / (*hi - *lo);
                    img.setPixelAt (x, y, juce::Colour::greyLevel (t));
                }
            juce::FileOutputStream os (out.getChildFile (juce::String ("terrain_focus") + (f < 0 ? "_common" : f > 0 ? "_unique" : "_mean") + ".png"));
            os.setPosition (0); os.truncate();
            juce::PNGImageFormat().writeImageToStream (img, os);
        }
    }
    return ok ? 0 : 1;
}

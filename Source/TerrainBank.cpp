#include "TerrainBank.h"
#include <juce_graphics/juce_graphics.h>
#include "BinaryData.h"
#include <cmath>

namespace
{
const char* const kNames[TerrainBank::numTerrains] = {
    "Bolivia", "Botswana", "Brazil", "Bulgaria", "China", "India", "Japan", "Korea",
    "Mali", "Namibia", "Sweden", "Turkey", "UK", "US", "Uruguay"
};
const char* const kCodes[TerrainBank::numTerrains] = {
    "bl", "bt", "br", "bg", "ch", "id", "jp", "kr", "ml", "nm", "sw", "tk", "uk", "us", "ur"
};

// One box-blur pass along rows (horizontal) with clamped edges.
void boxPassH (std::vector<float>& dst, const std::vector<float>& src, int w, int h, int r)
{
    const float norm = 1.0f / (float) (2 * r + 1);
    for (int y = 0; y < h; ++y)
    {
        const float* s = src.data() + (size_t) y * w;
        float* d = dst.data() + (size_t) y * w;
        float acc = 0.0f;
        for (int k = -r; k <= r; ++k) acc += s[juce::jlimit (0, w - 1, k)];
        for (int x = 0; x < w; ++x)
        {
            d[x] = acc * norm;
            acc += s[juce::jmin (x + r + 1, w - 1)] - s[juce::jmax (x - r, 0)];
        }
    }
}

void transpose (std::vector<float>& dst, const std::vector<float>& src, int w, int h)
{
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            dst[(size_t) x * h + y] = src[(size_t) y * w + x];
}

// 3 box passes ~= gaussian. TD: Blur TOP size 20 at 961px -> ~r 4 at 600px.
void gaussianApprox (std::vector<float>& img, int n, int r)
{
    std::vector<float> a (img.size()), b (img.size());
    a = img;
    for (int axis = 0; axis < 2; ++axis)
    {
        boxPassH (b, a, n, n, r);
        boxPassH (a, b, n, n, r);
        boxPassH (b, a, n, n, r);
        transpose (a, b, n, n);
    }
    img = a;
}
} // namespace

const char* TerrainBank::name (int i) { return kNames[i]; }
const char* TerrainBank::code (int i) { return kCodes[i]; }

TerrainBank::TerrainBank()
{
    loader = std::thread ([this] { loadAll(); });
}

TerrainBank::~TerrainBank()
{
    if (loader.joinable())
        loader.join();
}

void TerrainBank::loadAll()
{
    for (int t = 0; t < numTerrains; ++t)
    {
        auto& hiMap = hiMaps[(size_t) t];
        auto& loMap = loMaps[(size_t) t];
        hiMap.assign ((size_t) hiRes * hiRes, 0.0f);
        loMap.assign ((size_t) loRes * loRes, 0.0f);

        const juce::String resName = juce::String (kNames[t]) + "_jpg";
        int size = 0;
        const char* data = BinaryData::getNamedResource (resName.toRawUTF8(), size);
        if (data == nullptr) continue;

        auto img = juce::ImageFileFormat::loadFrom (data, (size_t) size);
        if (! img.isValid()) continue;

        const int sw = img.getWidth(), sh = img.getHeight();
        std::vector<float> lum ((size_t) sw * sh);
        {
            juce::Image::BitmapData bd (img, juce::Image::BitmapData::readOnly);
            for (int y = 0; y < sh; ++y)
                for (int x = 0; x < sw; ++x)
                {
                    const auto c = bd.getPixelColour (x, y);
                    // Stored bottom-up so row 0 is the bottom of the picture.
                    lum[(size_t) (sh - 1 - y) * sw + x] =
                        0.2126f * c.getFloatRed() + 0.7152f * c.getFloatGreen() + 0.0722f * c.getFloatBlue();
                }
        }

        // Stretch-fill to hiRes (TD Comp TOP "Fill"), area-averaging to avoid aliasing.
        const float scale = (float) sw / (float) hiRes;
        const int taps = juce::jmax (1, (int) std::ceil (scale));
        for (int y = 0; y < hiRes; ++y)
            for (int x = 0; x < hiRes; ++x)
            {
                float acc = 0.0f; int cnt = 0;
                for (int j = 0; j < taps; ++j)
                    for (int i = 0; i < taps; ++i)
                    {
                        const int sx = juce::jlimit (0, sw - 1, (int) ((x + (i + 0.5f) / taps) * scale));
                        const int sy = juce::jlimit (0, sh - 1, (int) ((y + (j + 0.5f) / taps) * (float) sh / hiRes));
                        acc += lum[(size_t) sy * sw + sx]; ++cnt;
                    }
                hiMap[(size_t) y * hiRes + x] = acc / (float) cnt;
            }

        gaussianApprox (hiMap, hiRes, 4);

        // Physics map: area average down to loRes.
        const float f = (float) hiRes / loRes;
        for (int y = 0; y < loRes; ++y)
            for (int x = 0; x < loRes; ++x)
            {
                const int x0 = (int) (x * f), x1 = juce::jmin (hiRes, (int) ((x + 1) * f));
                const int y0 = (int) (y * f), y1 = juce::jmin (hiRes, (int) ((y + 1) * f));
                float acc = 0.0f; int cnt = 0;
                for (int yy = y0; yy < y1; ++yy)
                    for (int xx = x0; xx < x1; ++xx) { acc += hiMap[(size_t) yy * hiRes + xx]; ++cnt; }
                loMap[(size_t) y * loRes + x] = cnt > 0 ? acc / (float) cnt : 0.0f;
            }
    }

    ready.store (true, std::memory_order_release);
}

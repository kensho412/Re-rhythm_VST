#pragma once
// OpenGL view reproducing TD base2: 600x600 point-grid terrain displaced in the vertex
// shader, yellow physics ball, blue orbit ball, tube guide lines, bloom flash on corners.

#include <juce_opengl/juce_opengl.h>
#include "PluginProcessor.h"
#include <vector>

class TerrainView : public juce::Component, private juce::OpenGLRenderer, private juce::Timer
{
public:
    explicit TerrainView (TriSystemProcessor&);
    ~TerrainView() override;

    void paint (juce::Graphics&) override {}
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;

    struct Fbo
    {
        juce::uint32 fbo = 0, tex = 0, depth = 0;
        int w = 0, h = 0;
        void create (int w, int h, bool withDepth);
        void release();
    };

    void updateTerrain (float dt);
    void buildTubes (const float* physMap, const tri::OrbitGeom& g);

    TriSystemProcessor& proc;
    juce::OpenGLContext context;

    std::unique_ptr<juce::OpenGLShaderProgram> pointShader, meshShader, brightShader, blurShader, compShader;
    juce::uint32 vao = 0, gridVbo = 0, sphereVbo = 0, tubeVbo = 0, terrainTex = 0;
    int gridCount = 0, sphereCount = 0, tubeCount = 0;
    Fbo scene, bloomA, bloomB;

    // terrain blend state (GL thread only)
    std::vector<float> curHi, targetHi, meanHi, ceilHi;
    uint64_t lastKey = ~(uint64_t) 0;
    float lastFocus = 0.0f, hLo = 0.0f, hHi = 1.0f;
    bool terrainInit = false, terrainDirty = true;

    std::vector<float> tubeVerts;
    std::array<float, tri::MAP * tri::MAP> physMap {};

    uint32_t lastEventCount = 0;
    float flash = 0.0f;
    double lastTime = 0.0;
    void timerCallback() override { context.triggerRepaint(); }   // 60 fps, like TD

    // camera (TD cam1: pos (0,580,620), lookat (0,0,-20))
    std::atomic<float> azimuth { 0.0f }, elevation { 0.7365f }, distance { 864.0f };
    float dragAz = 0, dragEl = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TerrainView)
};

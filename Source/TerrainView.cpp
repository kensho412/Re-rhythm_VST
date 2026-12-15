#include "TerrainView.h"

using namespace juce::gl;

namespace
{
struct Mat4
{
    float m[16] {};
    static Mat4 identity() { Mat4 r; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f; return r; }
    Mat4 operator* (const Mat4& b) const
    {
        Mat4 r;
        for (int c = 0; c < 4; ++c)
            for (int row = 0; row < 4; ++row)
            {
                float s = 0;
                for (int k = 0; k < 4; ++k) s += m[k * 4 + row] * b.m[c * 4 + k];
                r.m[c * 4 + row] = s;
            }
        return r;
    }
};

Mat4 perspective (float fovyRad, float aspect, float n, float f)
{
    Mat4 r;
    const float t = 1.0f / std::tan (fovyRad * 0.5f);
    r.m[0] = t / aspect; r.m[5] = t;
    r.m[10] = (f + n) / (n - f); r.m[11] = -1.0f;
    r.m[14] = 2.0f * f * n / (n - f);
    return r;
}

Mat4 lookAt (juce::Vector3D<float> eye, juce::Vector3D<float> c, juce::Vector3D<float> up)
{
    auto f = (c - eye).normalised();
    auto s = (f ^ up).normalised();
    auto u = s ^ f;
    Mat4 r = Mat4::identity();
    r.m[0] = s.x; r.m[4] = s.y; r.m[8]  = s.z;
    r.m[1] = u.x; r.m[5] = u.y; r.m[9]  = u.z;
    r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
    r.m[12] = -(s * eye); r.m[13] = -(u * eye); r.m[14] = (f * eye);
    return r;
}

Mat4 translateScale (float x, float y, float z, float s)
{
    Mat4 r = Mat4::identity();
    r.m[0] = r.m[5] = r.m[10] = s;
    r.m[12] = x; r.m[13] = y; r.m[14] = z;
    return r;
}

// Points displaced and shaded like TD base2 (grey = h^2), with contour lines drawn over it
// (v0.5.0). Heights are normalised to the current map's range so the number of levels stays
// the same whatever groups are mixed. Line width is measured in grid cells (distance to the
// level / local gradient), so lines stay thin on steep slopes too. Lines are lighter than
// the ground on dark ground and darker on light ground, so they read everywhere.
const char* kPointVS = R"(#version 150
in vec2 aXZ;
uniform sampler2D sTerrain;
uniform mat4 uMVP;
uniform float uPointSize;
uniform vec2 uRange;   // (min, 1 / (max - min)) of the current map
uniform float uTexel;  // 1 / texture size
out vec4 iColor;
void main()
{
    vec2 uvCoord = vec2(aXZ.x, -aXZ.y) / 200.0 + 0.5;
    float h = texture(sTerrain, uvCoord).r;
    vec3 p = vec3(aXZ.x, h * 20.0, aXZ.y);
    gl_Position  = uMVP * vec4(p, 1.0);
    gl_PointSize = uPointSize;

    float t = clamp((h - uRange.x) * uRange.y, 0.0, 1.0);
    float gx = texture(sTerrain, uvCoord + vec2(uTexel, 0.0)).r - texture(sTerrain, uvCoord - vec2(uTexel, 0.0)).r;
    float gy = texture(sTerrain, uvCoord + vec2(0.0, uTexel)).r - texture(sTerrain, uvCoord - vec2(0.0, uTexel)).r;
    float grad = 0.5 * length(vec2(gx, gy)) * uRange.y;      // t per grid cell

    const float LEVELS = 12.0;
    float f = t * LEVELS;
    float cells = abs(fract(f + 0.5) - 0.5) / max(grad * LEVELS, 1e-4);
    bool major = mod(floor(f + 0.5), 4.0) < 0.5;
    float line = (1.0 - smoothstep(major ? 0.6 : 0.35, major ? 1.4 : 0.9, cells)) * (major ? 0.9 : 0.55);

    float g = pow(clamp(h, 0.0, 1.0), 2.0);                   // TD shading
    float ink = g > 0.55 ? g - 0.45 : g + 0.45;
    iColor = vec4(vec3(mix(g, ink, line)), 1.0);
})";

// Same fragment code as the TD glsl1_pixel DAT.
const char* kPointFS = R"(#version 150
in vec4 iColor;
out vec4 fragColor;
void main()
{
    float d = length(gl_PointCoord - vec2(1.0));
    float a = smoothstep(0.5, 0.42, d);
    if (a <= 0.0) discard;
    fragColor = vec4(iColor.rgb, a);
})";

const char* kMeshVS = R"(#version 150
in vec3 aPos;
uniform mat4 uMVP;
void main() { gl_Position = uMVP * vec4(aPos, 1.0); })";

const char* kMeshFS = R"(#version 150
uniform vec3 uColor;
out vec4 fragColor;
void main() { fragColor = vec4(uColor, 1.0); })";

const char* kQuadVS = R"(#version 150
out vec2 vUV;
void main()
{
    vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    vUV = p * 0.5 + 0.5;
    gl_Position = vec4(p, 0.0, 1.0);
})";

const char* kBrightFS = R"(#version 150
in vec2 vUV;
uniform sampler2D sScene;
uniform float uGain;
uniform float uThresh;
out vec4 fragColor;
void main()
{
    vec3 c = texture(sScene, vUV).rgb * uGain;
    fragColor = vec4(max(c - vec3(uThresh), 0.0), 1.0);
})";

const char* kBlurFS = R"(#version 150
in vec2 vUV;
uniform sampler2D sSrc;
uniform vec2 uStep;
out vec4 fragColor;
void main()
{
    float w[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);
    vec3 c = texture(sSrc, vUV).rgb * w[0];
    for (int i = 1; i < 5; ++i)
    {
        c += texture(sSrc, vUV + uStep * float(i)).rgb * w[i];
        c += texture(sSrc, vUV - uStep * float(i)).rgb * w[i];
    }
    fragColor = vec4(c, 1.0);
})";

const char* kCompFS = R"(#version 150
in vec2 vUV;
uniform sampler2D sScene;
uniform sampler2D sBloom;
uniform float uBloom;
out vec4 fragColor;
void main()
{
    vec3 c = texture(sScene, vUV).rgb + texture(sBloom, vUV).rgb * uBloom;
    fragColor = vec4(c, 1.0);
})";

std::unique_ptr<juce::OpenGLShaderProgram> makeProgram (juce::OpenGLContext& ctx, const char* vs, const char* fs)
{
    auto p = std::make_unique<juce::OpenGLShaderProgram> (ctx);
    if (p->addVertexShader (vs) && p->addFragmentShader (fs) && p->link())
        return p;
    DBG ("Shader error: " << p->getLastError());
    jassertfalse;
    return nullptr;
}

void setTexParams (GLenum filter)
{
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint) filter);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint) filter);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
} // namespace

//==============================================================================
void TerrainView::Fbo::create (int width, int height, bool withDepth)
{
    if (w == width && h == height && fbo != 0) return;
    release();
    w = width; h = height;
    glGenTextures (1, &tex);
    glBindTexture (GL_TEXTURE_2D, tex);
    glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
    setTexParams (GL_LINEAR);
    glGenFramebuffers (1, &fbo);
    glBindFramebuffer (GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    if (withDepth)
    {
        glGenRenderbuffers (1, &depth);
        glBindRenderbuffer (GL_RENDERBUFFER, depth);
        glRenderbufferStorage (GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        glFramebufferRenderbuffer (GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    }
    glClearColor (0, 0, 0, 0);
    glClear (GL_COLOR_BUFFER_BIT);
}

void TerrainView::Fbo::release()
{
    if (fbo)   glDeleteFramebuffers (1, &fbo);
    if (tex)   glDeleteTextures (1, &tex);
    if (depth) glDeleteRenderbuffers (1, &depth);
    fbo = tex = depth = 0; w = h = 0;
}

//==============================================================================
TerrainView::TerrainView (TriSystemProcessor& p) : proc (p)
{
    curHi.assign ((size_t) TerrainBank::hiRes * TerrainBank::hiRes, 0.0f);
    targetHi = meanHi = ceilHi = curHi;

    context.setOpenGLVersionRequired (juce::OpenGLContext::openGL3_2);
    context.setRenderer (this);
    context.setComponentPaintingEnabled (false);
    context.setContinuousRepainting (false);   // display rate (120 Hz on ProMotion) is twice what TD draws
    context.attachTo (*this);
    startTimerHz (60);
}

TerrainView::~TerrainView()
{
    stopTimer();
    context.detach();
}

void TerrainView::mouseDown (const juce::MouseEvent&)
{
    dragAz = azimuth.load();
    dragEl = elevation.load();
}

void TerrainView::mouseDrag (const juce::MouseEvent& e)
{
    azimuth.store (dragAz - (float) e.getDistanceFromDragStartX() * 0.008f);
    elevation.store (juce::jlimit (0.05f, 1.55f, dragEl + (float) e.getDistanceFromDragStartY() * 0.006f));
}

void TerrainView::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    distance.store (juce::jlimit (150.0f, 3000.0f, distance.load() * (1.0f - w.deltaY * 0.5f)));
}

void TerrainView::mouseDoubleClick (const juce::MouseEvent&)
{
    azimuth.store (0.0f); elevation.store (0.7365f); distance.store (864.0f);
}

//==============================================================================
void TerrainView::newOpenGLContextCreated()
{
    pointShader  = makeProgram (context, kPointVS, kPointFS);
    meshShader   = makeProgram (context, kMeshVS, kMeshFS);
    brightShader = makeProgram (context, kQuadVS, kBrightFS);
    blurShader   = makeProgram (context, kQuadVS, kBlurFS);
    compShader   = makeProgram (context, kQuadVS, kCompFS);

    glGenVertexArrays (1, &vao);
    glBindVertexArray (vao);

    // Grid SOP: 200 x 200, 600 x 600 points, orient zx.
    constexpr int N = 600;
    std::vector<float> grid;
    grid.reserve ((size_t) N * N * 2);
    for (int j = 0; j < N; ++j)
        for (int i = 0; i < N; ++i)
        {
            grid.push_back (-100.0f + 200.0f * (float) i / (N - 1));
            grid.push_back (-100.0f + 200.0f * (float) j / (N - 1));
        }
    gridCount = N * N;
    glGenBuffers (1, &gridVbo);
    glBindBuffer (GL_ARRAY_BUFFER, gridVbo);
    glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (grid.size() * sizeof (float)), grid.data(), GL_STATIC_DRAW);

    // Unit UV sphere.
    std::vector<float> sph;
    constexpr int ST = 12, SL = 20;
    auto pt = [] (int a, int b) {
        const float th = juce::MathConstants<float>::pi * (float) a / ST;
        const float ph = juce::MathConstants<float>::twoPi * (float) b / SL;
        return juce::Vector3D<float> (std::sin (th) * std::cos (ph), std::cos (th), std::sin (th) * std::sin (ph));
    };
    auto push = [&sph] (juce::Vector3D<float> v) { sph.push_back (v.x); sph.push_back (v.y); sph.push_back (v.z); };
    for (int a = 0; a < ST; ++a)
        for (int b = 0; b < SL; ++b)
        {
            push (pt (a, b)); push (pt (a + 1, b)); push (pt (a + 1, b + 1));
            push (pt (a, b)); push (pt (a + 1, b + 1)); push (pt (a, b + 1));
        }
    sphereCount = (int) sph.size() / 3;
    glGenBuffers (1, &sphereVbo);
    glBindBuffer (GL_ARRAY_BUFFER, sphereVbo);
    glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (sph.size() * sizeof (float)), sph.data(), GL_STATIC_DRAW);

    glGenBuffers (1, &tubeVbo);

    glGenTextures (1, &terrainTex);
    glBindTexture (GL_TEXTURE_2D, terrainTex);
    glTexImage2D (GL_TEXTURE_2D, 0, GL_R32F, TerrainBank::hiRes, TerrainBank::hiRes, 0, GL_RED, GL_FLOAT, curHi.data());
    setTexParams (GL_LINEAR);

    terrainDirty = true;
    lastTime = juce::Time::getMillisecondCounterHiRes() * 0.001;
}

void TerrainView::openGLContextClosing()
{
    pointShader.reset(); meshShader.reset(); brightShader.reset(); blurShader.reset(); compShader.reset();
    scene.release(); bloomA.release(); bloomB.release();
    if (gridVbo)    glDeleteBuffers (1, &gridVbo);
    if (sphereVbo)  glDeleteBuffers (1, &sphereVbo);
    if (tubeVbo)    glDeleteBuffers (1, &tubeVbo);
    if (terrainTex) glDeleteTextures (1, &terrainTex);
    if (vao)        glDeleteVertexArrays (1, &vao);
    gridVbo = sphereVbo = tubeVbo = terrainTex = vao = 0;
}

void TerrainView::updateTerrain (float dt)
{
    auto& bank = *proc.bank;
    if (! bank.isReady()) return;

    const auto key = proc.readTerrainSelection();
    const float focus = proc.readMixFocus();
    if (key != lastKey)
        bank.statsHi (key, meanHi.data(), ceilHi.data());   // average + per-pixel max of the selected groups
    if (key != lastKey || focus != lastFocus)
    {
        TerrainBank::shape (meanHi.data(), ceilHi.data(), focus, targetHi.data(), targetHi.size());
        lastKey = key;
        lastFocus = focus;
        terrainDirty = true;
    }

    if (! terrainInit)
    {
        curHi = targetHi;
        terrainInit = true;
        terrainDirty = true;
    }
    else if (terrainDirty)
    {
        const float k = std::pow (0.97f, dt * 60.0f);
        float maxDiff = 0.0f;
        for (size_t i = 0; i < curHi.size(); ++i)
        {
            const float d = targetHi[i] - curHi[i];
            curHi[i] += d * (1.0f - k);
            maxDiff = std::max (maxDiff, std::abs (d));
        }
        if (maxDiff < 1e-4f) { curHi = targetHi; terrainDirty = false; }
    }
    else
    {
        return;
    }

    hLo = curHi[0]; hHi = curHi[0];
    for (const float v : curHi) { hLo = std::min (hLo, v); hHi = std::max (hHi, v); }

    glBindTexture (GL_TEXTURE_2D, terrainTex);
    glTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, TerrainBank::hiRes, TerrainBank::hiRes, GL_RED, GL_FLOAT, curHi.data());
}

void TerrainView::buildTubes (const float* map, const tri::OrbitGeom& g)
{
    tubeVerts.clear();
    auto Y = [map] (tri::V2 p) { return tri::terrainY (map, p.x, p.z) + 1.0f; };

    const tri::V2 segs[6][2] = {
        { g.start[0], g.end[0] }, { g.start[1], g.end[1] }, { g.start[2], g.end[2] },   // orbit track
        { g.P, g.H }, { g.P, g.J }, { g.P, g.I }                                          // P -> HJI
    };

    constexpr int DIV = 8;          // xsec circle divs 8, radius 1
    constexpr float RAD = 1.0f;
    for (auto& s : segs)
    {
        const juce::Vector3D<float> a (s[0].x, Y (s[0]), s[0].z), b (s[1].x, Y (s[1]), s[1].z);
        auto dir = b - a;
        if (dir.length() < 1e-4f) continue;
        dir = dir.normalised();
        auto ref = std::abs (dir.y) < 0.9f ? juce::Vector3D<float> (0, 1, 0) : juce::Vector3D<float> (1, 0, 0);
        auto u = (dir ^ ref).normalised();
        auto v = dir ^ u;
        auto ring = [&] (int k) {
            const float t = juce::MathConstants<float>::twoPi * (float) k / DIV;
            return u * (std::cos (t) * RAD) + v * (std::sin (t) * RAD);
        };
        auto push = [this] (juce::Vector3D<float> p) { tubeVerts.push_back (p.x); tubeVerts.push_back (p.y); tubeVerts.push_back (p.z); };
        for (int k = 0; k < DIV; ++k)
        {
            const auto o0 = ring (k), o1 = ring (k + 1);
            push (a + o0); push (b + o0); push (b + o1);
            push (a + o0); push (b + o1); push (a + o1);
        }
    }
    tubeCount = (int) tubeVerts.size() / 3;
}

void TerrainView::renderOpenGL()
{
    if (pointShader == nullptr || meshShader == nullptr || brightShader == nullptr
        || blurShader == nullptr || compShader == nullptr)
        return;

    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const float dt = (float) juce::jlimit (0.0, 0.1, now - lastTime);
    lastTime = now;

    GLint targetFbo = 0;
    glGetIntegerv (GL_FRAMEBUFFER_BINDING, &targetFbo);

    const float scale = (float) context.getRenderingScale();
    const int W = juce::jmax (1, juce::roundToInt (scale * (float) getWidth()));
    const int H = juce::jmax (1, juce::roundToInt (scale * (float) getHeight()));

    glBindVertexArray (vao);
    updateTerrain (dt);

    scene.create (W, H, true);
    bloomA.create (juce::jmax (1, W / 4), juce::jmax (1, H / 4), false);
    bloomB.create (juce::jmax (1, W / 4), juce::jmax (1, H / 4), false);

    // ---- flash: TD trig0 -> lag (0.001 up / 0.2 down) -> bloom pre-brightness
    const auto ec = proc.vis.eventCount.load();
    if (ec != lastEventCount) { lastEventCount = ec; flash = 1.0f; }
    flash *= std::exp (-dt / 0.2f);

    // ---- camera
    const float az = azimuth.load(), el = elevation.load(), dist = distance.load();
    const juce::Vector3D<float> target (0.0f, 0.0f, -20.0f);
    const juce::Vector3D<float> eye (target.x + dist * std::cos (el) * std::sin (az),
                                     target.y + dist * std::sin (el),
                                     target.z + dist * std::cos (el) * std::cos (az));
    const Mat4 proj = perspective (juce::degreesToRadians (26.0f), (float) W / (float) H, 1.0f, 6000.0f);
    const Mat4 vp = proj * lookAt (eye, target, { 0.0f, 1.0f, 0.0f });

    // ---- scene pass
    glBindFramebuffer (GL_FRAMEBUFFER, scene.fbo);
    glViewport (0, 0, W, H);
    glClearColor (0, 0, 0, 1);
    glClear (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable (GL_DEPTH_TEST);
    glEnable (GL_BLEND);
    glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable (GL_PROGRAM_POINT_SIZE);

    // terrain points
    pointShader->use();
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, terrainTex);
    pointShader->setUniform ("sTerrain", 0);
    pointShader->setUniformMat4 ("uMVP", vp.m, 1, false);
    pointShader->setUniform ("uPointSize", juce::jmax (2.0f, 3.0f * (float) H / 1080.0f));
    pointShader->setUniform ("uRange", hLo, 1.0f / juce::jmax (1e-6f, hHi - hLo));
    pointShader->setUniform ("uTexel", 1.0f / (float) TerrainBank::hiRes);
    {
        const auto loc = (GLuint) glGetAttribLocation (pointShader->getProgramID(), "aXZ");
        glBindBuffer (GL_ARRAY_BUFFER, gridVbo);
        glEnableVertexAttribArray (loc);
        glVertexAttribPointer (loc, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
        glDrawArrays (GL_POINTS, 0, gridCount);
        glDisableVertexAttribArray (loc);
    }

    if (proc.vis.active.load())
    {
        proc.copyPhysicsMap (physMap);
        const tri::V2 P { proc.vis.ballX.load(), proc.vis.ballZ.load() };
        const auto g = tri::TriEngine::geometryFor (P);

        meshShader->use();
        const auto loc = (GLuint) glGetAttribLocation (meshShader->getProgramID(), "aPos");
        glEnableVertexAttribArray (loc);

        auto drawSphere = [&] (float x, float y, float z, float r, float cr, float cg, float cb) {
            const Mat4 mvp = vp * translateScale (x, y, z, r);
            meshShader->setUniformMat4 ("uMVP", mvp.m, 1, false);
            meshShader->setUniform ("uColor", cr, cg, cb);
            glBindBuffer (GL_ARRAY_BUFFER, sphereVbo);
            glVertexAttribPointer (loc, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
            glDrawArrays (GL_TRIANGLES, 0, sphereCount);
        };

        // ball: sphere1 r3, constant1 (0.914, 1, 0)
        drawSphere (proc.vis.ballX.load(), proc.vis.ballY.load(), proc.vis.ballZ.load(), 3.0f, 0.913725f, 1.0f, 0.0f);
        // orbit0: sphere2 r2, constant2 (0, 0.733, 1), fixed height
        drawSphere (proc.vis.orbitX.load(), tri::ORBIT_Y, proc.vis.orbitZ.load(), 2.0f, 0.0f, 0.733333f, 1.0f);

        if (g.valid)
        {
            buildTubes (physMap.data(), g);
            glBindBuffer (GL_ARRAY_BUFFER, tubeVbo);
            glBufferData (GL_ARRAY_BUFFER, (GLsizeiptr) (tubeVerts.size() * sizeof (float)), tubeVerts.data(), GL_STREAM_DRAW);
            meshShader->setUniformMat4 ("uMVP", vp.m, 1, false);
            meshShader->setUniform ("uColor", 0.498039f, 0.592157f, 1.0f);   // constant3
            glVertexAttribPointer (loc, 3, GL_FLOAT, GL_FALSE, 0, nullptr);
            glDrawArrays (GL_TRIANGLES, 0, tubeCount);
        }
        glDisableVertexAttribArray (loc);
    }

    glDisable (GL_DEPTH_TEST);
    glDisable (GL_BLEND);

    // ---- bloom (only lit by the corner flash, like TD's prebrightness expression)
    const float bloomGain = flash;
    if (bloomGain > 0.002f)
    {
        glViewport (0, 0, bloomA.w, bloomA.h);
        glBindFramebuffer (GL_FRAMEBUFFER, bloomA.fbo);
        brightShader->use();
        glBindTexture (GL_TEXTURE_2D, scene.tex);
        brightShader->setUniform ("sScene", 0);
        brightShader->setUniform ("uGain", 1.0f + 2.0f * bloomGain);
        brightShader->setUniform ("uThresh", 0.05f);
        glDrawArrays (GL_TRIANGLES, 0, 3);

        blurShader->use();
        blurShader->setUniform ("sSrc", 0);
        for (int it = 0; it < 3; ++it)
        {
            const float spread = 1.0f + (float) it;
            glBindFramebuffer (GL_FRAMEBUFFER, bloomB.fbo);
            glBindTexture (GL_TEXTURE_2D, bloomA.tex);
            blurShader->setUniform ("uStep", spread / (float) bloomA.w, 0.0f);
            glDrawArrays (GL_TRIANGLES, 0, 3);
            glBindFramebuffer (GL_FRAMEBUFFER, bloomA.fbo);
            glBindTexture (GL_TEXTURE_2D, bloomB.tex);
            blurShader->setUniform ("uStep", 0.0f, spread / (float) bloomA.h);
            glDrawArrays (GL_TRIANGLES, 0, 3);
        }
    }

    // ---- composite to the window
    glBindFramebuffer (GL_FRAMEBUFFER, (GLuint) targetFbo);
    glViewport (0, 0, W, H);
    compShader->use();
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, scene.tex);
    glActiveTexture (GL_TEXTURE1);
    glBindTexture (GL_TEXTURE_2D, bloomA.tex);
    compShader->setUniform ("sScene", 0);
    compShader->setUniform ("sBloom", 1);
    compShader->setUniform ("uBloom", bloomGain > 0.002f ? 1.37f * bloomGain : 0.0f);
    glDrawArrays (GL_TRIANGLES, 0, 3);
    glActiveTexture (GL_TEXTURE0);
}

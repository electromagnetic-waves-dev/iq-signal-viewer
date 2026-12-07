#include "auroraRenderer.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>              // std::partial_sum
#include <GLFW/glfw3.h>         // glBlendFunc in blendAdditive()

// --------------------------------------
// Aurora helpers (file-local: static = only visible in this .cpp)
// --------------------------------------
struct AuroraColor
{
    float r;
    float g;
    float b;
};

static AuroraColor mixColor(AuroraColor _aColor, AuroraColor _bColor, float _time)
{
    return { _aColor.r + (_bColor.r - _aColor.r) * _time, _aColor.g + (_bColor.g - _aColor.g) * _time, _aColor.b + (_bColor.b - _aColor.b) * _time };
}

static ImU32 toImU32(AuroraColor _cColor, float _alpha)
{
    return IM_COL32(static_cast<int>(_cColor.r * 255), static_cast<int>(_cColor.g * 255), static_cast<int>(_cColor.b * 255),
                    static_cast<int>(std::clamp(_alpha, 0.0f, 1.0f) * 255));
}

// A quad with its own color at each corner -> the GPU draws a smooth gradient between them
static void addGradientQuad(ImDrawList* _drawList,
                            ImVec2 _bottomLeft,
                            ImVec2 _bottomRight,
                            ImVec2 _topRight,
                            ImVec2 _topLeft,
                            ImU32 _colorBottomLeft,
                            ImU32 _colorBottomRight,
                            ImU32 _colorTopRight,
                            ImU32 _colorTopLeft)
{
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    _drawList->PrimReserve(6, 4);
    ImDrawIdx first = static_cast<ImDrawIdx>(_drawList->_VtxCurrentIdx);    // read BEFORE writing vertices
    _drawList->PrimWriteVtx(_bottomLeft,  uv, _colorBottomLeft);
    _drawList->PrimWriteVtx(_bottomRight, uv, _colorBottomRight);
    _drawList->PrimWriteVtx(_topRight,    uv, _colorTopRight);
    _drawList->PrimWriteVtx(_topLeft,     uv, _colorTopLeft);
    _drawList->PrimWriteIdx(first);
    _drawList->PrimWriteIdx(first + 1);
    _drawList->PrimWriteIdx(first + 2);
    _drawList->PrimWriteIdx(first);
    _drawList->PrimWriteIdx(first + 2);
    _drawList->PrimWriteIdx(first + 3);
}

// Additive blending: light ADDS to what is behind it, like the real sky
static void blendAdditive(const ImDrawList*, const ImDrawCmd*)
{
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
}

static const AuroraColor nitrogenViolet = {0.15f, 0.02f, 0.45f};   // Djup violett bas (lågt rött/grönt)
static const AuroraColor nitrogenPink   = {0.95f, 0.00f, 0.45f};   // Ren magenta utan grönt läckage
static const AuroraColor oxygenGreen    = {0.02f, 0.85f, 0.15f};   // Mättat norrskensgrönt
static const AuroraColor oxygenRed      = {0.90f, 0.00f, 0.10f};   // Djupt röd topp utan grönt
static const float curtainBaseHeight = 0.42f;

// --------------------------------------
// AuroraRenderer
// --------------------------------------
AuroraRenderer::AuroraRenderer(int _fastFourierTransformSize, int _waterfallRows, size_t _maxParticles)
    : fastFourierTransformSize(_fastFourierTransformSize),
    waterfallRows(_waterfallRows),
    maxParticles(_maxParticles),
    rng(1234),
    uniform01(0.0f, 1.0f),
    gauss(0.0f, 1.0f),
    spawnCdf(_fastFourierTransformSize)
{
}

void AuroraRenderer::update(const std::complex<double>* _timeDomainRawSignal, const std::vector<float>& _frequencyMagnitudeDb)
{
    float eventLevel = updateEnvelope(_timeDomainRawSignal);
    spawnParticles(_frequencyMagnitudeDb, eventLevel);
    moveParticles();
}

float AuroraRenderer::updateEnvelope(const std::complex<double>* _timeDomainRawSignal)
{
    // ENVELOPE DETECTOR: |I + jQ| -> block power -> event level (WHEN and HOW MUCH)
    double powerSum = 0.0;
    for (int n = 0; n < fastFourierTransformSize; ++n)
    {
        powerSum += std::norm(_timeDomainRawSignal[n]);   // std::norm = I² + Q² = |x|²  (NOT "normalise"!)
    }
    float blockPowerDb = 10.0f * std::log10(static_cast<float>(powerSum / fastFourierTransformSize) + 1e-12f);

    if (!envelopeBaselineReady)
    {
        envelopeBaselineDb = blockPowerDb;
        envelopeBaselineReady = true;
    }
    float eventDb = blockPowerDb - envelopeBaselineDb;

    // Slow adaptation only during an event (power ABOVE the baseline), so an event shows up but cannot last forever.
    // Power below the baseline (e.g. the jammer just ended) --> adapt fast back to the calm level.
    float baselineRate = (eventDb < 3.0f) ? 0.01f : 0.0002f;
    envelopeBaselineDb += (blockPowerDb - envelopeBaselineDb) * baselineRate;

    return std::clamp(eventDb / 12.0f, 0.0f, 1.0f);   // +12 dB (your jammer) -> 1.0
}

void AuroraRenderer::spawnParticles(const std::vector<float>& _frequencyMagnitudeDb, float _eventLevel)
{
    // SPAWNER: WHERE = random frequency, weighted by spectral power above the noise floor
    std::vector<float> sortedSpectrum(_frequencyMagnitudeDb.begin(), _frequencyMagnitudeDb.end());
    std::nth_element(sortedSpectrum.begin(), sortedSpectrum.begin() + fastFourierTransformSize / 2, sortedSpectrum.end());
    float noiseFloorDb = sortedSpectrum[fastFourierTransformSize / 2];   // the median bin = the noise floor

    for (int n = 0; n < fastFourierTransformSize; ++n)
    {
        float aboveFloorDb = _frequencyMagnitudeDb[n] - noiseFloorDb;
        spawnCdf[n] = (aboveFloorDb > 10.0f) ? std::pow(10.0f, aboveFloorDb / 10.0f) : 0.0f;   // linear power, signals only
    }
    std::partial_sum(spawnCdf.begin(), spawnCdf.end(), spawnCdf.begin());   // running total -> cumulative distribution
    float totalWeight = spawnCdf.back();

    int spawnCount = 16 + static_cast<int>(24.0f * _eventLevel);   // events emit far more particles
    for (int s = 0; s < spawnCount && totalWeight > 0.0f; ++s)
    {
        // Pick a bin: random number in [0, total) -> the first bin whose running total exceeds it
        float pick = uniform01(rng) * totalWeight;
        int bin = static_cast<int>(std::upper_bound(spawnCdf.begin(), spawnCdf.end(), pick) - spawnCdf.begin());
        bin = std::min(bin, fastFourierTransformSize - 1);

        AuroraParticle particle;
        particle.fx      = static_cast<float>(bin) / (fastFourierTransformSize - 1) + 0.004f * gauss(rng);
        particle.ty      = 1.0f;                                              // born at the newest edge
        particle.height  = (0.12f + 0.45f * _eventLevel) * (0.7f + 0.6f * uniform01(rng));   // the envelope sets the height
        particle.event   = _eventLevel;
        particle.driftFx = 0.0015f * _eventLevel * gauss(rng);
        particle.seed    = uniform01(rng) * 100.0f;
        auroraCloud.push_back(particle);
    }
}

void AuroraRenderer::moveParticles()
{
    // UPDATE: one waterfall row per block, so particles stay locked to the data under them
    const float blockStep = 1.0f / (waterfallRows - 1);
    for (auto& particle : auroraCloud)
    {
        particle.ty -= blockStep;
        particle.fx += particle.driftFx;
    }
    auroraCloud.erase(std::remove_if(auroraCloud.begin(), auroraCloud.end(), [](const AuroraParticle& _particle)
        { return _particle.ty < 0.0f || _particle.fx < 0.0f || _particle.fx > 1.0f; }), auroraCloud.end());

    if (auroraCloud.size() > maxParticles)   // the oldest are at the front
    {
        auroraCloud.erase(auroraCloud.begin(), auroraCloud.begin() + (auroraCloud.size() - maxParticles));
    }
}

void AuroraRenderer::sortIntoBuckets(const std::vector<float>& _ridgeTy, bool _newestInFront)
{
    // Sort the particles into "gaps" between ridges, so closer ridges hide the particles behind them
    int rowCount = static_cast<int>(_ridgeTy.size());
    buckets.resize(rowCount + 1);
    for (auto& bucket : buckets)
    {
        bucket.clear();     // keeps its capacity -> no new allocations after the first frames
    }

    for (const auto& particle : auroraCloud)
    {
        int b = 0;   // b = how many ridges are farther away than this particle
        while (b < rowCount && (_newestInFront ? _ridgeTy[b] <= particle.ty : _ridgeTy[b] >= particle.ty)) ++b;
        buckets[b].push_back(&particle);
    }
}

void AuroraRenderer::drawBucket(ImDrawList* _drawList, const IsometricProjection& _projection, int _bucket, float _time) const
{
    if (buckets[_bucket].empty()) return;
    _drawList->AddCallback(blendAdditive);
    for (const AuroraParticle* particle : buckets[_bucket]) drawParticle(_drawList, _projection, *particle, _time);
    _drawList->AddCallback(ImGui::GetPlatformIO().DrawCallback_ResetRenderState);
}

void AuroraRenderer::drawParticle(ImDrawList* _drawList, const IsometricProjection& _projection, const AuroraParticle& _p, float _time) const
{
    // One particle = a soft vertical strip facing the camera; many overlapping strips form the curtain
    const int levels = 5;
    float h = _p.height;
    float z[levels] = { curtainBaseHeight - 0.03f, curtainBaseHeight - 0.01f, curtainBaseHeight,
                        curtainBaseHeight + 0.5f * h, curtainBaseHeight + h };

    // Remove the green quickly: event 0.5 and above = no green left (additive blending would amplify any rest)
    const float colorEvent = std::clamp(_p.event * 2.0f, 0.0f, 1.0f);

    AuroraColor midColor  = mixColor(oxygenGreen, nitrogenPink, colorEvent);
    AuroraColor highColor = mixColor(oxygenGreen, oxygenRed,    colorEvent);

    AuroraColor c[levels] = { nitrogenViolet,
                              mixColor(nitrogenViolet, nitrogenPink, colorEvent),
                              midColor,
                              highColor,
                              mixColor(highColor, oxygenRed, 0.5f + 0.5f * colorEvent) };

    float a[levels] = { 0.0f, 0.5f, 1.0f, 0.45f, 0.0f };

    float flicker   = 0.8f + 0.2f * std::sin(_time * 7.0f + _p.seed);
    float ageFade   = 0.3f + 0.7f * _p.ty;
    //float intensity = 0.05f * (0.4f + 0.6f * _p.event) * flicker * ageFade; // avoids saturating to white
    float intensity = 0.05f * (1.0f - 0.5f * _p.event) * flicker * ageFade;   // more particles during an event --> each one dimmer, avoids saturating to white
    float halfWidth = 3.0f + 3.0f * _p.event;

    for (int k = 0; k < levels - 1; ++k)
    {
        ImVec2 bottom = _projection(_p.fx, _p.ty, z[k]);
        ImVec2 top    = _projection(_p.fx, _p.ty, z[k + 1]);
        ImU32 colorBottom = toImU32(c[k],     a[k]     * intensity);
        ImU32 colorTop    = toImU32(c[k + 1], a[k + 1] * intensity);
        addGradientQuad(_drawList,
            ImVec2(bottom.x - halfWidth, bottom.y), ImVec2(bottom.x + halfWidth, bottom.y),
            ImVec2(top.x + halfWidth, top.y),       ImVec2(top.x - halfWidth, top.y),
            colorBottom, colorBottom, colorTop, colorTop);
    }
}
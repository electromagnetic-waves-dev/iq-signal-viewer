// Digital Aurora: envelope detector, particle spawner and curtain drawing
#pragma once

#include <complex>
#include <random>
#include <vector>
#include "imgui.h"
#include "isometricProjection.hpp"

struct AuroraParticle
{
    float fx;          // frequency position 0..1 (X-axis)
    float ty;          // time position 0..1, 1 = newest (Y-axis)
    float height;      // curtain height, set by the envelope at birth (Z-axis)
    float event;       // 0 = calm, 1 = strong event; also sets the colour
    float driftFx;     // sideways drift per block, so events make the curtain "boil"
    float seed;        // per-particle random number, for flicker
};

class AuroraRenderer
{
public:
    AuroraRenderer(int _fastFourierTransformSize = 1024,
        int _waterfallRows = 100,
        size_t _maxParticles = 8000);   // 8 to 68 per block × 100 blocks of history

    // Once per block: envelope (WHEN / HOW MUCH) -> spawn (WHERE) -> move one waterfall row back
    void update(const std::complex<double>* _timeDomainRawSignal, const std::vector<float>& _frequencyMagnitudeDb);

    // Once per frame, before drawBucket(): sort the particles into the gaps between the ridges
    void sortIntoBuckets(const std::vector<float>& _ridgeTy, bool _newestInFront);

    // Draw the particles in gap _bucket (0 = farthest ... ridgeCount = closest) with additive blending
    void drawBucket(ImDrawList* _drawList, const IsometricProjection& _projection, int _bucket, float _time) const;

private:
    float updateEnvelope(const std::complex<double>* _timeDomainRawSignal);     // returns eventLevel 0..1
    void spawnParticles(const std::vector<float>& _frequencyMagnitudeDb, float _eventLevel);
    void moveParticles();
    void drawParticle(ImDrawList* _drawList, const IsometricProjection& _projection, const AuroraParticle& _p, float _time) const;

    // Configuration
    const int fastFourierTransformSize;
    const int waterfallRows;
    const size_t maxParticles;

    std::vector<AuroraParticle> auroraCloud;

    // Envelope detector state
    float envelopeBaselineDb = 0.0f;        // "normal" signal power, adapts slowly
    bool envelopeBaselineReady = false;

    // Random numbers for the spawner
    std::mt19937 rng;
    std::uniform_real_distribution<float> uniform01;
    std::normal_distribution<float> gauss;
    std::vector<float> spawnCdf;            // reused every frame (no allocations in the loop)

    // Particles per ridge gap (pointers into auroraCloud, valid until the next update())
    std::vector<std::vector<const AuroraParticle*>> buckets;
};
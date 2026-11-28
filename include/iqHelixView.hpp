// 3D view of the raw time-domain I/Q samples: a helix around the time axis
#pragma once

#include <complex>
#include <vector>
#include "imgui.h"
#include "isometricProjection.hpp"

/**
 * @brief Draw the first _sampleCount I/Q samples as a helix.
 *        fx = time, ty = I (in-phase), mz = Q (quadrature). 0.5 = 0 V on both I and Q.
 *
 * @param _timeAxis     Time of every sample in microseconds (from SignalProcessor)
 * @param _sampleCount  How many samples to show (clamped to 2 ... FFT size)
 */
void drawIqHelix(ImDrawList* _drawList,
                 const IsometricProjection& _projection,
                 const std::complex<double>* _samples,
                 const std::vector<float>& _timeAxis,
                 int _sampleCount);

/**
 * @brief Number of samples the helix actually draws: clamped to [2, available].
 * 
 */
int helixSampleCount(int _requested, int _available);

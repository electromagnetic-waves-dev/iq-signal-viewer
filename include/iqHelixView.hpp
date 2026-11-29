// 3D view of the raw time-domain I/Q samples: a helix around the time axis
#pragma once

#include <complex>
#include <vector>
#include "imgui.h"
#include "isometricProjection.hpp"

/**
 * @brief Draw the first _sampleCount raw I/Q samples as a 3D helix (complex signal over time).
 *        fx = time, ty = I (in-phase), mz = Q (quadrature). 0.5 = 0 V on both I and Q.
 * 
 * @details
 * A complex carrier e^(j*2*PI*f*t) is a circle in the I/Q plane; spread over time it becomes a helix.
 * Drawn on top of each other:
 *   1. Axes        Time through the middle (I = 0, Q = 0), I across the floor, Q straight up at t = 0.
 *   2. CAD shadows I(t) projected onto the floor (blue), Q(t) onto the side wall (orange).
 *   3. Helix       Line colored by time with the current ImPlot colormap (same as the waterfall).
 *   4. Dots        Every real sample as a white dot when 256 or fewer samples are shown
 *                  (200 kHz at 1 MHz = only 5 samples per turn).
 *   5. Labels      5 time ticks in us along the floor edge and the +/- limits of I and Q.
 * 
 * Auto-scale: the largest |I| or |Q| of the shown samples plus 10 % reaches the edge of the box,
 * so the helix always fills the view. The limits are recomputed every call.
 * 
 * @param _drawList     ImGui draw list to draw into (e.g. ImGui::GetWindowDrawList() of the view3D cell)
 * @param _projection   Projection of the current frame (canvas, yaw, pitch)
 * @param _samples      Raw time-domain I/Q samples (real = I, imag = Q), e.g. SignalProcessor::getTimeDomainRawSignal().
 *                      Must hold at least _timeAxis.size() elements.
 * @param _timeAxis     Time of every sample in microseconds (from SignalProcessor)
 * @param _sampleCount  How many samples to show (clamped to 2 ... FFT size via helixSampleCount())
 * 
 * @pre   Called between ImGui::NewFrame() and rendering, with an ImPlot context (uses ImPlot::SampleColormap()).
 * @note  Draws nothing if _samples is nullptr or _timeAxis.size() < 2.
 * @throws None.
 * 
 * @par Usage
 * @code
 * IsometricProjection projection(canvasPosition, canvasSize, viewYaw, viewPitch);
 * drawIqHelix(ImGui::GetWindowDrawList(), projection,
 *             processor.getTimeDomainRawSignal(), processor.getTimeAxis(), 64);   // first 64 samples
 * @endcode
 * 
 * @see helixSampleCount(), IsometricProjection
 */
void drawIqHelix(ImDrawList* _drawList,
                 const IsometricProjection& _projection,
                 const std::complex<double>* _samples,
                 const std::vector<float>& _timeAxis,
                 int _sampleCount);

/**
 * @brief Clamp the requested number of helix samples to the valid range [2, max(2, _available)].
 * 
 * @details
 *   - Lower bound 2:          drawIqHelix() needs at least one line segment, and toFx() divides by (count - 1).
 *   - Upper bound _available: never read past the end of the sample buffer.
 *   Kept as a separate function so the clamping can be unit tested without ImGui.
 * 
 * @param _requested    Number of samples asked for (e.g. from the "Samples" slider). Any value, also <= 0.
 * @param _available    Number of samples in the buffer (FFT size, _timeAxis.size()). 
 * 
 * @return int          _requested limited to [2, max(2, _available)]. Returns 2 if _available < 2,
 *                      so the caller must check that at least 2 samples exist (drawIqHelix() does).
 * 
 * @throws None.
 * 
 * @par Usage
 * @code
 * helixSampleCount(100, 1024);    // 100   inside the range: unchanged
 * helixSampleCount(5000, 1024);   // 1024  never read past the buffer
 * helixSampleCount(1, 1024);      // 2     at least one line segment
 * helixSampleCount(-7, 1024);     // 2
 * @endcode
 * 
 * @see drawIqHelix()
 */
int helixSampleCount(int _requested, int _available);

// 3D view ot the waterfall history: one spectrum "ridge" per time raw, with optional "Aurora particles" a particle system in the gaps between the ridges. The ridges are drawn as a solid mesh, and the particles are drawn with additive blending.
#pragma once 

#include <vector>
#include "imgui.h"
#include "isometricProjection.hpp"

class AuroraRenderer;       // forward declaration: only a pointer is used here in this class, so the full definition is not needed here

/**
 * @brief Draws the waterfall history as 3D spectrum ridges (frequency (x-axis) x time (y-axis) x dB (z-axis)) in the isometric view.
 * 
 * @details Every rowStep-th waterfall row becomes one ridge (filled silhouette + colored top line), drawn
 *          back to front so closer ridges hide farther ones. If an AuroraRenderer is given, its particles
 *          are drawn in the gaps between the ridges, so they are hidden correctly too.
 *          Axes and tick labels (MHz, T-rows, dB) are drawn in the back corner.
 * 
 * @note  Owns a scratch buffer (ridgeTy) that is reused every frame: no allocations after the first frame.
 * 
 * @par Usage
 * @code
 * SpectrumRidgeView ridgeView(fastFourierTransformSize, waterfallRows);   // once, before the render loop
 * 
 * IsometricProjection projection(canvasPosition, canvasSize, viewYaw, viewPitch);   // every frame
 * ridgeView.draw(drawList, projection, waterfallPlotMatrix, frequencyAxis,
 *                showAurora ? &auroraRenderer : nullptr, static_cast<float>(ImGui::GetTime()));
 * @endcode
 * 
 * @see drawIqHelix(), AuroraRenderer, IsometricProjection
 */
class SpectrumRidgeView
{
public:
    /// @param _fastFourierTransformSize    The size of the FFT used to generate the spectrum data. This determines the number of frequency bins in each spectrum (Number of bins per waterfall row).
    /// @param _waterfallRows               The number of rows in the waterfall history. This determines how many spectra are stored in the waterfall history (Number of rows in the waterfall matrix, row 0 = newwest).
    SpectrumRidgeView(int _fastFourierTransformSize, int _waterfallRows);

    /**
     * @brief Draw axes, ridges (and Aurora particles between them) and tick labels.
     * 
     * @param _drawList             ImGui draw list of the view3D cell
     * @param _projection           Projection of the current frame (canvas, yaw, pitch)
     * @param _waterfallPlotMatrix  SignalProcessor::getWaterfallPlotMatrix(), row-major rows x bins, in dB
     * @param _frequencyAxis        SignalProcessor::getFrequencyAxis(), in MHz (for the tick labels)
     * @param _aurora               Aurora particles to draw between the ridges, or nullptr for none
     * @param _time                 Seconds since start (ImGui::GetTime()), only for the Aurora flicker
     */
    void draw(ImDrawList* _drawList, IsometricProjection& _projection, const std::vector<float>& _waterfallPlotMatrix, const std::vector<float>& _frequencyAxis, AuroraRenderer* _aurora, float _time);

    static constexpr float magnitudeMinDb = -20.0f;     ///< Minimum magnitude in dB for the waterfall plot (< dB at the floor, mz = 0)
    static constexpr float magnitudeMaxDb = 60.0f;      ///< Maximum magnitude in dB for the waterfall plot (> dB at the top/ceiling, mz = 1)

private:
    /// dB --> [0, 1] height in the box, clamped to [0, 1] (mz = 0 at the floor, mz = 1 at the ceiling)
    float normalizeDb(float _dB) const;
    /// Waterfall row of ridge mesh _i, in drawing order (back to front, 0 = newest, _waterfallRows - 1 = oldest)
    int ridgeRow(int _index, int _rowCount, bool _newestInFront) const;
    /// Waterfall row --> ty (time depth in the box): row 0 (newest) = ty 1, row waterfallRows - 1 (oldest) = ty 0
    float rowToTy(int _row) const;
    /// Axis lines and tick labels for frequency (MHz), time (T-rows) and magnitude (dB)
    void drawAxisAndTicks(ImDrawList* _drawList, const IsometricProjection& _projection, const std::vector<float>& _frequencyAxis) const;

    const int fastFourierTransformSize; 
    const int waterfallRows;
    static constexpr int rowStep = 4;       // draw every 4th waterfall row as a ridge mesh (to reduce the number of triangles and improve performance. The gaps are filled with Aurora particles).
    static constexpr int binStep = 8;       // draw every 8th frequency bin as a ridge mesh. One line segment per 8 FFT bins (to reduce the number of triangles and improve performance. The gaps are filled with Aurora particles).

    std::vector<float> ridgeTy;             // ty of every ridge, reused every frame (no allocations in the loop)
};
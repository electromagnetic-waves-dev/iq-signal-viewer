#include "spectrumRidgeView.hpp"

#include <algorithm>
#include <cstdio>               // for snprintf()
#include "implot.h"             // for ImPlot::SampleColormap()
#include "auroraRenderer.hpp"

SpectrumRidgeView::SpectrumRidgeView(int _fastFourierTransformSize, int _waterfallRows) 
    : fastFourierTransformSize(_fastFourierTransformSize), waterfallRows(_waterfallRows)
{

}

void SpectrumRidgeView::draw(
    ImDrawList* _drawList, 
    IsometricProjection& _projection, 
    const std::vector<float>& _waterfallPlotMatrix, 
    const std::vector<float>& _frequencyAxis, 
    AuroraRenderer* _aurora, 
    float _time)
{
    const bool newestInFront = _projection.sinYaw > 0.0f;
    const int rowCount = (waterfallRows - 1) / rowStep + 1;

    // Aurora: sort the particles into the gaps between the ridges (so closer ridges (hide them) are drawn on top of farther ones)
    if(_aurora)
    {
        ridgeTy.resize(rowCount);       // same size every frame --> allocates only the first time
        for(int i = 0; i < rowCount; ++i)
        {
            ridgeTy[i] = rowToTy(ridgeRow(i, rowCount, newestInFront));
        }

        _aurora->sortIntoBuckets(ridgeTy, newestInFront);
    }

    // Ridges, back to front (so closer ridges hide farther ones)
    const ImU32 fillColor = IM_COL32(25, 25, 30, 200);
    for (int i = 0; i < rowCount; ++i)
    {
        if(_aurora) _aurora->drawBucket(_drawList, _projection, i, _time);   // particles farther away than ridge i

        const int row = ridgeRow(i, rowCount, newestInFront);
        const float* spectrumRow = &_waterfallPlotMatrix[row * fastFourierTransformSize];
        const float ty = rowToTy(row);

        for (int n = 0; n + binStep < fastFourierTransformSize; n += binStep)
        {
            float fx0 = static_cast<float>(n) / (fastFourierTransformSize - 1);
            float fx1 = static_cast<float>(n + binStep) / (fastFourierTransformSize - 1);
            float mz0 = normalizeDb(spectrumRow[n]);
            float mz1 = normalizeDb(spectrumRow[n + binStep]);

            ImVec2 top0 = _projection(fx0, ty, mz0);
            ImVec2 top1 = _projection(fx1, ty, mz1);
            _drawList->AddQuadFilled(top0, top1, _projection(fx1, ty, 0), _projection(fx0, ty, 0), fillColor);
            _drawList->AddLine(top0, top1, ImGui::GetColorU32(ImPlot::SampleColormap(0.3f * (mz0 + mz1))), 1.0f);
        }
    }
    if(_aurora) _aurora->drawBucket(_drawList, _projection, rowCount, _time);   // particles closest to the viewer

    drawAxisAndTicks(_drawList, _projection, _frequencyAxis);
}

float SpectrumRidgeView::normalizeDb(float _dB) const
{
    return std::clamp((_dB - magnitudeMinDb) / (magnitudeMaxDb - magnitudeMinDb), 0.0f, 1.0f);
}

int SpectrumRidgeView::ridgeRow(int _index, int _rowCount, bool _newestInFront) const
{
    return waterfallRows - 1 - (_newestInFront ? _index : _rowCount - 1 - _index) * rowStep;
}

float SpectrumRidgeView::rowToTy(int _row) const
{
    return 1.0f - static_cast<float>(_row) / (waterfallRows - 1);
} 

void SpectrumRidgeView::drawAxisAndTicks(
    ImDrawList* _drawList, 
    const IsometricProjection& _projection, 
    const std::vector<float>& _frequencyAxis) const
{
    const ImU32 axisColor = IM_COL32(180, 180, 190, 100);
    char label[16];

    // Draw the static axes. Axes start at the floor corner (fx = 1, ty = 0, mz = 0); in the default isometric view that is the left corner.
    _drawList->AddLine(_projection(1, 0, 0), _projection(1, 1, 0), axisColor);   // Time axis:      ty 0 --> 1 (oldest --> newest), along the fx = 1 edge
    _drawList->AddLine(_projection(1, 0, 0), _projection(0, 0, 0), axisColor);   // Frequency axis: fx 1 --> 0 (+0.5 --> -0.5 MHz), along the ty = 0 edge
    _drawList->AddLine(_projection(1, 0, 0), _projection(1, 0, 1), axisColor);   // Magnitude axis: mz 0 --> 1 (-20 --> 60 dB), straight up

    // Draw frequency ticks, static steps, for every 25:th % (corresponds into -0.5, -0.25, 0, 0.25, 0.5 MHz) (X-axis)
    for(float fx = 0.0f; fx <= 1.0f; fx += 0.25f)
    {
        // Headpoint on the axis itself (at time = 0, bottom Z = 0)
        ImVec2 axisPoint = _projection(fx, 0.0f, 0.0f);

        // Create a small tickline that points out in the Y-led (time = -0.02f)
        ImVec2 tickEnd = _projection(fx, -0.02f, 0.0f);

        // Draw ticklines in the 3D space
        _drawList->AddLine(axisPoint, tickEnd, axisColor, 1.5f);

        // Write a text at the 3D point (example: "-0.5 M", "-0.25 M", "0 M", "0.25 M", "0.5 M")
        snprintf(label, sizeof(label), "%.2f M", _frequencyAxis[static_cast<int>(fx * (fastFourierTransformSize - 1))]);
        _drawList->AddText(ImVec2(tickEnd.x - 20, tickEnd.y), axisColor, label);
    }

    // Draw time ticks every 25 rows (Y-axis corresponds to row 0, 25, 50, 75, 100. (T-0, T-25, T-50, T-75, T-100)) 
    for(int row = 0; row < waterfallRows; row += 25)
    {
        float ty = rowToTy(row);  // Normalized ty value [0, 1]. And T-0 is the newest row (ty = 1), T-100 is the oldest row (ty = 0)

        // Headpoint on the axis itself 
        ImVec2 axisPoint = _projection(1.0f, ty, 0.0f);

        // Create a small tickline that points out in the X-led (frequency = 1.02f)
        ImVec2 tickEnd = _projection(1.02f, ty, 0.0f);

        _drawList->AddLine(axisPoint, tickEnd, axisColor, 1.5f);

        // Write the time tick label at the 3D point (example: "T-0", "T-25", "T-50", "T-75", "T-100" rows back in time)
        snprintf(label, sizeof(label), "T-%d", row);
        _drawList->AddText(ImVec2(tickEnd.x + 5, tickEnd.y - 7), axisColor, label);
    }

    // Draw magnitude ticks along the top edge every 20 dB(Z-axis corresponds to -20, 0, 20, 40, 60 dB)
    for(float dbValue = magnitudeMinDb; dbValue <= magnitudeMaxDb; dbValue += 20.0f)
    {
        float mz = normalizeDb(dbValue);  // Normalized magnitude value [0, 1]

        // Headpoint on the axis itself (at frequency = 1 (fx = 1.0) back, time = 0 (ty = 0) back, Z = mz)
        ImVec2 axisPoint = _projection(1.0f, 0.0f, mz);

        // Create a small tickline that points out in the Y-led perpendicul (time = 0.98f (fx = 0.98f))
        ImVec2 tickEnd = _projection(0.98f, 0.0f, mz);

        _drawList->AddLine(axisPoint, tickEnd, axisColor, 1.5f);

        // Draw the dB tick label line in the 3D space
        snprintf(label, sizeof(label), "%.0f dB", dbValue);
        // Position the label at the left of the vertical axis 
        ImVec2 textSize = ImGui::CalcTextSize(label);
        _drawList->AddText(ImVec2(tickEnd.x - textSize.x - 5, tickEnd.y - 7), axisColor, label);
    }
}

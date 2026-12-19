#include "iqHelixView.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>           // snprint
#include "implot.h"         // Implot::SampleColormap

void drawIqHelix(ImDrawList* _drawList,
                 const IsometricProjection& _projection,
                 const std::complex<double>* _samples,
                 const std::vector<float>& _timeAxis,
                 int _sampleCount)
{
    if(_samples == nullptr || _timeAxis.size() < 2)
    {
        return;     // nothing to draw: a helix needs at least 2 samples
    }

    const int count = helixSampleCount(_sampleCount, static_cast<int>(_timeAxis.size()));

    // Auto-scale: the largest |I| or |Q| of the shown samples reaches the edge of the box (+10 % margin)
    float peak = 1e-6f;      // never divide by 0 
    for(int n = 0; n < count; n++)
    {
        float largest = static_cast<float>(std::max(std::fabs(_samples[n].real()), std::fabs(_samples[n].imag())));
        peak = std::max(peak, largest);
    }

    const float boxLimit = peak * 1.1f;     // volts at the edge of the box 
    const float scale = 0.5f / boxLimit;    // volts --> [0, 1] box coordinates around 0.5

    // One sample --> box coordinates 
    auto toTx = [&](int _n) { return static_cast<float>(_n) / (count - 1); };                       // time
    auto toIy = [&](int _n) { return 0.5f + static_cast<float>(_samples[_n].real()) * scale; };     // I
    auto toQz = [&](int _n) { return 0.5f + static_cast<float>(_samples[_n].imag()) * scale; };     // Q

    const ImU32 axisColor = IM_COL32(180, 180, 190, 100);
    const ImU32 inPhaseShadowColor = IM_COL32(80, 160, 255, 90);        // I(t) on the floor
    const ImU32 quadratureShadowColor = IM_COL32(255, 160, 80, 90);     // Q(t) on the side wall

    // Axis: time through the middle (I = 0, Q = 0), I across the floor and Q straight up at t = 0
    _drawList->AddLine(_projection(0.0f, 0.5f, 0.5f), _projection(1.0f, 0.5f, 0.5f), axisColor);     // Time axis
    _drawList->AddLine(_projection(0.0f, 0.0f, 0.5f), _projection(0.0f, 1.0f, 0.5f), axisColor);     // I axis
    _drawList->AddLine(_projection(0.0f, 0.5f, 0.0f), _projection(0.0f, 0.5f, 1.0f), axisColor);     // Q axis
    _drawList->AddLine(_projection(0.0f, 1.0f, 0.0f), _projection(1.0f, 1.0f, 0.0f), axisColor);     // Floor edge for the time ticks

    // CAD shadow: I(t) projected onto the floor (Qz = 0), Q(t) onto the side wall (Iy = 0)
    for(int n = 0; n + 1 < count; n++)
    {
        _drawList->AddLine(_projection(toTx(n), toIy(n), 0.0f), _projection(toTx(n + 1), toIy(n + 1), 0.0f), inPhaseShadowColor);
        _drawList->AddLine(_projection(toTx(n), 0.0f, toQz(n)), _projection(toTx(n + 1), 0.0f, toQz(n + 1)), quadratureShadowColor);
    }

    // The helix itself, colored by time with the same colormap as the waterfall 
    for(int n = 0; n + 1 < count; n++)
    {
        ImVec2 from = _projection(toTx(n), toIy(n), toQz(n));
        ImVec2 to = _projection(toTx(n + 1), toIy(n + 1), toQz(n + 1));
        _drawList->AddLine(from, to, ImGui::GetColorU32(ImPlot::SampleColormap(toTx(n))), 2.0f);
    }

    // Few samples --> show every real sample as dot (200 kHz at 1 MHz = only 5 samples per turn!)
    if(count <= 256)
    {
        for(int n = 0; n < count; n++)
        {
            _drawList->AddCircleFilled(_projection(toTx(n), toIy(n), toQz(n)), 2.0f, IM_COL32(255, 255, 255, 200));
        }
    }

    // Time ticks along the floor edge (µs from SignalProcessor's time axis)
    char label[32];
    for(int k = 0; k <= 4; k++)
    {
        float timeX = k / 4.0f;
        int n = static_cast<int>(timeX * (count - 1));
        ImVec2 axisPoint = _projection(timeX, 1.0f, 0.0f);
        ImVec2 tickEnd = _projection(timeX, 1.04f, 0.0f);
        _drawList->AddLine(axisPoint, tickEnd, axisColor, 1.5f);
        snprintf(label, sizeof(label), "%.1f us", _timeAxis[n]);
        _drawList->AddText(ImVec2(tickEnd.x - 15, tickEnd.y + 2), axisColor, label);
    }

    // I and Q limits at the ends of their axes 
    snprintf(label, sizeof(label), "Q +%.2f V", boxLimit);
    _drawList->AddText(_projection(0.0f, 0.5f, 1.0f), axisColor, label);
    snprintf(label, sizeof(label), "Q -%.2f V", boxLimit);
    _drawList->AddText(_projection(0.0f, 0.5f, 0.0f), axisColor, label);
    snprintf(label, sizeof(label), "I +%.2f", boxLimit);
    _drawList->AddText(_projection(0.0f, 1.0f, 0.5f), axisColor, label);
    snprintf(label, sizeof(label), "I -%.2f", boxLimit);
    _drawList->AddText(_projection(0.0f, 0.0f, 0.5f), axisColor, label);
}

int helixSampleCount(int _requested, int _available)
{
    return std::clamp(_requested, 2, std::max(2, _available));
}

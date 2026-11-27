// 3D (frequency, time, magnitude) --> 2D screen coordinates for the isometric view 
#pragma once 

#include <algorithm>        // std::min
#include <cmath>
#include "imgui.h"

/**
 * @brief The old projection lambda as a struct. operator() makes it callable like a function,
 *        so projection(fx, ty, mz) still works everywhere.
 * 
 */

struct IsometricProjection
{
    ImVec2 center;
    float viewScale;
    float cosYaw;
    float sinYaw;
    float sinPitch;
    float heightFactor;

    IsometricProjection(ImVec2 _canvasPosition, ImVec2 _canvasSize, float _viewYaw, float _viewPitch)
    {
        // Isometric projection: X and Y axes 30 degrees from horizontal, Z straight up. Fit the box inside the canvas.
        float groundScale = std::min(_canvasSize.x * 0.85f / 1.732f, _canvasSize.y * 0.85f / 1.6f);
        float heightScale = groundScale * 0.5f;

        center = ImVec2(_canvasPosition.x + _canvasSize.x * 0.5f, _canvasPosition.y + _canvasSize.y * 0.55f);
        viewScale = groundScale * 1.2247f;        // Matches the old isometric size at the default angles
        cosYaw = std::cos(_viewYaw);
        sinYaw = std::sin(_viewYaw);
        sinPitch = std::sin(_viewPitch);
        heightFactor = heightScale * std::cos(_viewPitch);
    }

    // _fx, _ty, _mz: [0, 1] (0 is the bottom, 0.5 the middle, 1 the top of Z)
    ImVec2 operator()(float _fx, float _ty, float _mz) const
    {
        float u = _fx - 0.5f;                       // Frequency, centred on 0
        float v = _ty - 0.5f;                       // Time, centred on 0
        float screenX = v * cosYaw - u * sinYaw;
        float depth = u * cosYaw + v * sinYaw;      // Distance toward the viewer along the ground

        // _mz transformed so that 0.5 is the middle line (0.0 V) on the z-axis
        return ImVec2(center.x + screenX * viewScale, center.y + depth * sinPitch * viewScale - (_mz - 0.5) * heightFactor * 2.0f);
    }
}; 
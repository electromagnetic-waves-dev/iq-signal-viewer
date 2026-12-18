// 3D (frequency, time, magnitude) --> 2D screen coordinates for the isometric view 
#pragma once 

#include <algorithm>        // std::min
#include <cmath>
#include "imgui.h"

/**
 * @brief Projects normalized 3D view coordinates (frequency, time, magnitude) to 2D screen pixels
 *        for the 3D isometric view (orthographic orbit camera).
 * 
 * @details
 * The data box is the unit cube [0, 1]^3, centered on the canvas and scaled to fit (85 % of the canvas):
 *   - fx  Frequency axis (ground)
 *   - ty  Time axis (ground)
 *   - mz  Magnitude axis (straight up, 0.5 = middle line / 0.0 V)
 * 
 * The camera orbits the box:
 *   - yaw    Rotation around the vertical z-axis (left/right), in radians
 *   - pitch  Elevation angle (up/down), in radians. Small = side view, ~PI/2 = top view.
 * 
 * Orthographic: no perspective, so parallel lines stay parallel and sizes do not shrink with depth.
 * The sin/cos values are computed once in the constructor; operator() is cheap enough to call
 * thousands of times per frame.
 * 
 * operator() makes the struct callable like a function: projection(fx, ty, mz) --> ImVec2.
 * So projection(fx, ty, mz) still works everywhere.
 * Values slightly outside [0, 1] are allowed (e.g. tick marks at -0.02 or 1.02).
 * 
 * @note  Build a new instance every frame: it captures the canvas position, size and camera angles at construction.
 * 
 * @par Usage
 * @code
 * IsometricProjection projection(canvasPosition, canvasSize, viewYaw, viewPitch);
 * 
 * drawList->AddLine(projection(1, 0, 0), projection(1, 1, 0), axisColor);   // time axis
 * drawList->AddLine(projection(1, 0, 0), projection(0, 0, 0), axisColor);   // frequency axis
 * drawList->AddLine(projection(1, 0, 0), projection(1, 0, 1), axisColor);   // magnitude axis (up)
 * @endcode
 * 
 * @see IqHelixView, AuroraRenderer
 */
struct IsometricProjection
{
    ImVec2 center;
    float viewScale;
    float cosYaw;
    float sinYaw;
    float sinPitch;
    float heightFactor;
    static constexpr float minPitch = 0.1f;     ///< Lowest camera pitch in radians (just above the floor)
    static constexpr float maxPitch = 1.5f;     ///< Highest camera pitch in radians (just short of straight down, PI/2)

    /**
     * @brief Construct a new Isometric Projection object
     *        Fits the unit data box into the canvas and caches the camera sin/cos values for operator().
     * 
     * @param _canvasPosition   Top-left corner of the drawing area in screen pixels (ImGui::GetCursorScreenPos())
     * @param _canvasSize       Width and height of the drawing area in pixels (ImGui::GetContentRegionAvail())
     * @param _viewYaw          Camera rotation around the vertical z-axis in radians (left/right, any value, wraps around)
     * @param _viewPitch        Camera elevation in radians (up/down), clamped to [minPitch, maxPitch]:
     *                          near 0 = side view, near PI/2 = top view. Never below 0.1 (would look from below the floor).
     * 
     * @details Fit: groundScale = min(85 % of width / sqrt(3), 85 % of height / 1.6), so the box fits in both directions.
     *          The box center sits at 50 % width and 55 % height of the canvas (a bit lower, leaving room for the z-axis).
     * 
     * @throws None. Only arithmetic.
     * 
     * @par Usage
     * @code
     * ImVec2 canvasPosition = ImGui::GetCursorScreenPos();
     * ImVec2 canvasSize     = ImGui::GetContentRegionAvail();
     * IsometricProjection projection(canvasPosition, canvasSize, viewYaw, viewPitch);   // once per frame
     * @endcode
     */
    IsometricProjection(ImVec2 _canvasPosition, ImVec2 _canvasSize, float _viewYaw, float _viewPitch)
    {
        // Keep the camera above the floor (0.1) and just short of straight down (1.5 < PI/2). Clamped to [0.1, 1.5]. min value 0.1 and max value 1.5
        _viewPitch = std::clamp(_viewPitch, minPitch, maxPitch);

        // Isometric projection: X and Y axes 30 degrees from horizontal (1.732f or std::sqrt(3.0f)), Z straight up. Fit the box inside the canvas.
        float groundScale = std::min(_canvasSize.x * 0.85f / std::sqrt(3.0f), _canvasSize.y * 0.85f / 1.6f);
        float heightScale = groundScale * 0.5f;

        center = ImVec2(_canvasPosition.x + _canvasSize.x * 0.5f, _canvasPosition.y + _canvasSize.y * 0.55f);
        viewScale = groundScale * 1.2247f;        // Matches the old isometric size at the default angles (1.2247f or sqrt(3/2) std::sqrt(1.5f))
        cosYaw = std::cos(_viewYaw);
        sinYaw = std::sin(_viewYaw);
        sinPitch = std::sin(_viewPitch);
        heightFactor = heightScale * std::cos(_viewPitch);
    }
    
    /**  
     * @brief Project one point of the normalized data box to a 2D screen position.
     *        The box is the unit cube [0, 1]^3: x and y span the floor, z is the height (0 = floor, 1 = top).
     *        What each axis means is up to the view (see SpectrumRidgeView and drawIqHelix()).
     * 
     * @details
     *   1. Center the ground plane on 0:     u = x - 0.5,  v = y - 0.5
     *   2. Rotate around the z-axis (yaw):   screenX = v*cos(yaw) - u*sin(yaw)
     *                                        depth   = u*cos(yaw) + v*sin(yaw)   (toward the viewer)
     *   3. Tilt (pitch) and lift:            screenY = depth*sin(pitch) - (z - 0.5)*2*height*cos(pitch)
     *   4. Scale and move to the canvas center.
     * 
     *   Screen Y grows downward (ImGui), so a larger z moves the point up.
     *   Orthographic: no perspective division, equal steps in data are equal steps on screen.
     * 
     * @param _x    Box x position, 0 to 1. For example: 0 = first bin, 1 = last bin
     * @param _y    Box y position, 0 to 1. For example: 0 = newest row / first sample, 1 = oldest row / last sample
     * @param _z    Box z position (height), 0 = bottom (floor), 0.5 = middle line, 1 = top
     *              All three are normally in [0, 1]; values slightly outside are fine (tick marks at -0.02, 1.02).
     * 
     * @return ImVec2   Screen position in pixels, ready for ImDrawList (AddLine, AddQuadFilled, ...)
     * 
     * @throws None. Only arithmetic.
     * 
     * @par Usage
     * @code
     * IsometricProjection projection(canvasPosition, canvasSize, viewYaw, viewPitch);
     * 
     * ImVec2 origin = projection(1.0f, 0.0f, 0.0f);                       // back corner on the floor
     * drawList->AddLine(origin, projection(1.0f, 0.0f, 1.0f), axisColor);  // example magnitude axis (up)
     * 
     * // Spectrum view: frequency on x, time on y, magnitude on z
     * float mz = (dB - magnitudeMinDb) / (magnitudeMaxDb - magnitudeMinDb);   // dB --> [0, 1]
     * ImVec2 point = projection(fx, ty, mz);
     * @endcode
     */
    ImVec2 operator()(float _x, float _y, float _z) const
    {
        float u = _x - 0.5f;                       // x, centred on 0
        float v = _y - 0.5f;                       // y, centred on 0
        float screenX = v * cosYaw - u * sinYaw;
        float depth = u * cosYaw + v * sinYaw;      // larger = closer to the viewer. Distance toward the viewer along the ground

        // _z transformed so that 0.5 is the middle line on the z-axis (the middle of the box height)
        return ImVec2(center.x + screenX * viewScale, center.y + depth * sinPitch * viewScale - (_z - 0.5f) * heightFactor * 2.0f);
    }
}; 
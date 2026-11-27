#include <iostream>
#include <vector>
#define _USE_MATH_DEFINES       // Enable the definition of mathematical constants (like M_PI) in cmath
#include <cmath>
#include <complex>
#include <memory>
#include <algorithm>
//#include <GLFW/glfw3.h>         // Include the GLFW library for window management and OpenGL context creation. Needed here for glBlendFunc in blendAdditive()
#include "imgui.h"              // Include the Dear ImGui library for creating graphical user interfaces.
#include "implot.h"             // Include the ImPlot library for creating plots and graphs within Dear ImGui.

#include "signalProcessor.hpp"
#include "guiEngine.hpp"
#include "isometricProjection.hpp"
#include "iqHelixView.hpp"
#include "auroraRenderer.hpp"

//#include <random>               // std::mt19937, distributions
//#include <numeric>              // std::partial_sum

int main() 
{
    GuiEngine guiEngine;        // 1280x720 + title from the default parameters
    if(!guiEngine.initialize())
    {
        return -1;
    }

    // --------------------------------------
    // SYSTEM CONFIGURATION and PREALLOCATE MEMORY 
    // --------------------------------------
    const int fastFourierTransformSize = 1024;  // Size of the FFT
    const double sampleRate = 1e6;              // 1 MHz from PySDR-scenario 
    const double frequencyOffset = 0.2e6;       // 200 kHz frequency offset (Carrier) 
    //const double frequencyOffset = 0.02e6;       // 20 kHz frequency offset (Carrier) 
    const int waterfallRows = 100;              // Number of FFT rows kept in history (time evolution)

    SignalProcessor signalProcessor(fastFourierTransformSize, sampleRate, frequencyOffset, waterfallRows);
    const std::complex<double>* timeDomainRawSignal = signalProcessor.getTimeDomainRawSignal();
    const std::vector<float>& timeAxis = signalProcessor.getTimeAxis();
    const std::vector<float>& frequencyAxis = signalProcessor.getFrequencyAxis();
    const std::vector<float>& guiTimeInPhase = signalProcessor.getGuiTimeInPhase();
    const std::vector<float>& guiFrequencyMagnitude = signalProcessor.getGuiFrequencyMagnitude();
    const std::vector<float>& waterfallPlotMatrix = signalProcessor.getWaterfallPlotMatrix();

    // Preallocate particle buffer for the Digital Aurora (Keep max 5000 aktive sandparticles)
    /*std::vector<AuroraParticle> auroraCloud;
    //const size_t maxParticles = 3000;       // Denser and more focused light beams
    //float globalPhaseTracker = 0.0f;        // Keeps track of the aurora (Northen Lights) rolling over time 
    const size_t maxParticles = 8000;       // 8 to 68 per block × 100 blocks of history

    float envelopeBaselineDb = 0.0f;        // "normal" signal power, adapts slowly
    bool envelopeBaselineReady = false; 

    std::mt19937 rng(1234);
    std::uniform_real_distribution<float> uniform01(0.0f, 1.0f);*/
    bool showSpectrum = false;          // off/false = show I/Q helix (default). on/true = show spectrum ridges  
    bool showAurora = false;            // Only used shown while showSpectrum is on/true
    int helixSampleCount = 128;         // Slider, ~25 turns of the 200 kHz carrier 
    AuroraRenderer auroraRenderer(fastFourierTransformSize, waterfallRows);
    std::normal_distribution<float> gauss(0.0f, 1.0f);
    std::vector<float> spawnCdf(fastFourierTransformSize); // reused every frame (no allocations in the loop) 

    // 3D view camera angel (radians). Defaults reproduce the true isometric view: yaw 45°, pitch 35.26°
    float defaultViewYawValue = 0.785398f;
    float defaultViewPitchValue = 0.615480f; 
    float viewYaw = defaultViewYawValue;      // Rotation around the z axis, left and right
    float viewPitch = defaultViewPitchValue;    // Rotation around the x axis or y axis, up and down 

    // --------------------------------------
    // REAL-TIME RENDER LOOP (60 FPS the living loop, the system is alive and running) 
    // --------------------------------------
    //while(!glfwWindowShouldClose(window))
    while(!guiEngine.shouldClose())
    {
        guiEngine.beginFrame();

        signalProcessor.processNextBlock("data/live.iq");

        // --------------------------------------
        // Inject new sand particles in the Aurora cloud (2D-Structure)
        // --------------------------------------
        const float magnitudeMinDb = -20.0f;
        const float magnitudeMaxDb = 60.0f;

        //if(showAurora)          // Off -> no particle work at all
        const bool auroraActive = showSpectrum && showAurora;
        if(auroraActive)
        {
            auroraRenderer.update(timeDomainRawSignal, guiFrequencyMagnitude);
        }

        // --------------------------------------
        // Draw GUI-DASHBOARD (the linear window)
        // SET THE GUI ARCHITUCTURE: The 4 projectionviews (time-domain, frequency-domain, waterfall I/Q-constellation, and Isometric 3D-view) Data to be visualized 
        // --------------------------------------

        guiEngine.placeInCell("viewFront");   // The time-domain ImPlot code
        // --------------------------------------
        // VRA 1: Front view (Time domain view of the raw signal via ImPlot)
        // --------------------------------------
        //ImGui::Text("FRONT VIEW - TIME DOMAIN (raw signal)");
        if(ImPlot::BeginPlot("##TimeDomain", ImVec2(-1, -1)))   // -1, -1 = fill the cell 
        {
            ImPlot::SetupAxes("Time (us)", "Amplitude (V)");
            ImPlot::PlotLine("I-component", timeAxis.data(), guiTimeInPhase.data(), fastFourierTransformSize);
            ImPlot::EndPlot();
        }
        ImGui::End();

        guiEngine.placeInCell("viewLeft");    // Spectrum, Frequency domian
        if(ImPlot::BeginPlot("##FrequencyDomain", ImVec2(-1, -1)))
        {
            ImPlot::SetupAxes("Frequency (MHz)", "Effect (dB)");
            ImPlot::PlotLine("Spectrum", frequencyAxis.data(), guiFrequencyMagnitude.data(), fastFourierTransformSize);
            ImPlot::EndPlot();
        }
        ImGui::End();

        guiEngine.placeInCell("viewTop");     // waterfall
        if(ImPlot::BeginPlot("##Waterfall", ImVec2(-1, -1)))
        {
            ImPlot::SetupAxes("Frequency (MHz)", "Time (History)");
            ImPlot::PlotHeatmap("Waterfall", waterfallPlotMatrix.data(), waterfallRows, fastFourierTransformSize, -100.0f, 20.0f, nullptr);
            ImPlot::EndPlot();
        }
        ImGui::End();

        guiEngine.placeInCell("view3D");      // 3D Aurora draw list
        if(ImGui::BeginChild("##3D Isometric", ImVec2(-1, -1), true))
        {
            //ImGui::Checkbox("Aurora", &showAurora);       // Toggle at runtime (before the canvas, so the rotate button doesn't steal the click)
            ImGui::Checkbox("Spectrum", &showSpectrum);     // Toggle at runtime. Options raw (before the canvas, so the rotate button doesn't steal the click)
            ImGui::SameLine();
            ImGui::BeginDisabled(!showSpectrum);            // Aurora only makes sense on the spectrum
            ImGui::Checkbox("Aurora", &showAurora);
            ImGui::EndDisabled();
            if(!showSpectrum)
            {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(200.0f);
                ImGui::SliderInt("Samples", &helixSampleCount, 16, fastFourierTransformSize, "%d", ImGuiSliderFlags_Logarithmic);
            }

            ImDrawList* drawList = ImGui::GetWindowDrawList();
            ImVec2 canvasPosition = ImGui::GetCursorScreenPos();
            ImVec2 canvasSize = ImGui::GetContentRegionAvail();

            // An invisible button covering the canvas catches the mouse: drag to rotate, double-click to reset
            ImGui::InvisibleButton("##Rotate3D", canvasSize);
            if(ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
            {
                viewYaw += ImGui::GetIO().MouseDelta.x * 0.01f;
                viewPitch = std::clamp(viewPitch + ImGui::GetIO().MouseDelta.y * 0.01f, 0.1f, 1.5f); // Never look from below the floor
            }

            if(ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                viewYaw = defaultViewYawValue;
                viewPitch = defaultViewPitchValue;
            }

            // Same name as the old lambda -> every projection(fx, ty, mz) call below stays unchanged
            IsometricProjection projection(canvasPosition, canvasSize, viewYaw, viewPitch);

            if(!showSpectrum)
            {
                // The raw I/Q samples 
                drawIqHelix(drawList, projection, timeDomainRawSignal, timeAxis, helixSampleCount); 
            }
            else 
            {
                // Draw the static axes in the back corner (fx = 1, ty = 0): Time (right), Frequency (left) and Magnitude (up)
                ImU32 axisColor = IM_COL32(180, 180, 190, 100);
                drawList->AddLine(projection(1, 0, 0), projection(1, 1, 0), axisColor);     // Time axis (back-right edge)
                drawList->AddLine(projection(1, 0, 0), projection(0, 0, 0), axisColor);     // Frequency axis (back-left edge)
                drawList->AddLine(projection(1, 0, 0), projection(1, 0, 1), axisColor);     // Magnitude axis (up)

                auto normalizeDb = [&](float _dB)
                {
                    return std::clamp((_dB - magnitudeMinDb) / (magnitudeMaxDb - magnitudeMinDb), 0.0f, 1.0f);
                };

                // Ridges, back to front
                ImU32 fillColor = IM_COL32(25, 25, 30, 200);
                const int rowStep = 4;
                const int binStep = 8;
                bool newestInFront = projection.sinYaw > 0.0f;
                int rowCount = (waterfallRows - 1) / rowStep + 1;
                const float time = static_cast<float>(ImGui::GetTime());   // only for flicker

                if(auroraActive)
                {
                    std::vector<float> ridgeTy(rowCount);
                    for (int i = 0; i < rowCount; ++i)
                    {
                        int row = waterfallRows - 1 - (newestInFront ? i : rowCount - 1 - i) * rowStep;
                        ridgeTy[i] = 1.0f - static_cast<float>(row) / (waterfallRows - 1);
                    }
                    auroraRenderer.sortIntoBuckets(ridgeTy, newestInFront);
                }

                for (int i = 0; i < rowCount; ++i)
                {
                    if(auroraActive) auroraRenderer.drawBucket(drawList, projection, i, time);   // particles farther away than ridge i

                    int row = waterfallRows - 1 - (newestInFront ? i : rowCount - 1 - i) * rowStep;
                    const float* spectrumRow = &waterfallPlotMatrix[row * fastFourierTransformSize];
                    float ty = 1.0f - static_cast<float>(row) / (waterfallRows - 1);

                    for (int n = 0; n + binStep < fastFourierTransformSize; n += binStep)
                    {
                        float fx0 = static_cast<float>(n) / (fastFourierTransformSize - 1);
                        float fx1 = static_cast<float>(n + binStep) / (fastFourierTransformSize - 1);
                        float mz0 = normalizeDb(spectrumRow[n]);
                        float mz1 = normalizeDb(spectrumRow[n + binStep]);

                        ImVec2 top0 = projection(fx0, ty, mz0);
                        ImVec2 top1 = projection(fx1, ty, mz1);
                        drawList->AddQuadFilled(top0, top1, projection(fx1, ty, 0), projection(fx0, ty, 0), fillColor);
                        drawList->AddLine(top0, top1, ImGui::GetColorU32(ImPlot::SampleColormap(0.3f * (mz0 + mz1))), 1.0f);
                    }
                }
                if(auroraActive) auroraRenderer.drawBucket(drawList, projection, rowCount, time);   // particles closest to the viewer

                // Frequency tick labels along the front-right edge, -0.50 (left) → +0.50 (right)
                /*char tickLabel[16];
                for(float fx = 0.0f; fx <= 1.0f; fx += 0.25f)
                {
                    snprintf(tickLabel, sizeof(tickLabel), "%.2f", frequencyAxis.front() + fx * (frequencyAxis.back() - frequencyAxis.front()));
                    drawList->AddText(projection(fx, 1.02f, 0), axisColor, tickLabel);
                }*/

                // Draw frequency ticks along the back-left axis (X-axis)
                // We add static steps, for example every 25:th % (corresponds into -0.5, -0.25, 0, 0.25, 0.5 MHz)
                char tickLabel[16];
                for(float fx = 0.0f; fx <= 1.0f; fx += 0.25f)
                {
                    // Headpoint on the axis itself (at time = 0, bottom Z = 0)
                    ImVec2 axisPoint = projection(fx, 0.0f, 0.0f);

                    // Create a small tickline that points out in the Y-led (time = -0.02f)
                    ImVec2 tickEnd = projection(fx, -0.02f, 0.0f);

                    // Draw ticklines in the 3D space
                    drawList->AddLine(axisPoint, tickEnd, axisColor, 1.5f);

                    // Write a text at the 3D point
                    char frequencyTickLabel[16];
                    snprintf(frequencyTickLabel, sizeof(frequencyTickLabel), "%.2f M", frequencyAxis[static_cast<int>(fx * (fastFourierTransformSize - 1))]);
                    drawList->AddText(ImVec2(tickEnd.x - 20, tickEnd.y), axisColor, frequencyTickLabel);
                }

                // Draw time ticks along the right edge (Y-axis corresponds to row 0, 25, 50, 75, 100) 
                for(int row = 0; row < waterfallRows; row += 25)
                {
                    float ty = static_cast<float>(row) / (waterfallRows - 1);

                    // Headpoint on the axis itself (at frequency = 1, bottom Z = 0)
                    ImVec2 axisPoint = projection(1.0f, ty, 0.0f);

                    // Create a small tickline that points out in the X-led (frequency = 1.02f)
                    ImVec2 tickEnd = projection(1.02f, ty, 0.0f);

                    drawList->AddLine(axisPoint, tickEnd, axisColor, 1.5f);

                    // Write the time tick label at the 3D point (example: "T-0", "T-25", "T-50", "T-75", "T-100" rows back in time)
                    char timeTickLabel[16];
                    snprintf(timeTickLabel, sizeof(timeTickLabel), "T-%d", row);
                    drawList->AddText(ImVec2(tickEnd.x + 5, tickEnd.y - 7), axisColor, timeTickLabel);
                }

                // Draw magnitude ticks along the top edge (Z-axis corresponds to -20, 0, 20, 40, 60 dB)
                for(float dbValue = magnitudeMinDb; dbValue <= magnitudeMaxDb; dbValue += 20.0f)
                {
                    float mz = (dbValue - magnitudeMinDb) / (magnitudeMaxDb - magnitudeMinDb);  // Normalized magnitude value [0, 1]

                    // Headpoint on the axis itself (at frequency = 1 (fx = 1.0) back, time = 0 (ty = 0) back, Z = mz)
                    ImVec2 axisPoint = projection(1.0f, 0.0f, mz);

                    // Create a small tickline that points out in the Y-led perpendicul (time = 0.98f (fx = 0.98f))
                    ImVec2 tickEnd = projection(0.98f, 0.0f, mz);

                    drawList->AddLine(axisPoint, tickEnd, axisColor, 1.5f);

                    // Draw the dB tick label line in the 3D space
                    char dbTickLabel[16];
                    snprintf(dbTickLabel, sizeof(dbTickLabel), "%.0f dB", dbValue);
                    // Position the label at the left of the vertical axis 
                    ImVec2 textSize = ImGui::CalcTextSize(dbTickLabel);
                    drawList->AddText(ImVec2(tickEnd.x - textSize.x - 5, tickEnd.y - 7), axisColor, dbTickLabel);
                }
            }
        }
        ImGui::EndChild();  // Close/end the window. The matching EndChild now sits inside the view3D window 
        ImGui::End(); // Close/end the window

        // --------------------------------------
        // SWAP BUFFERS AND RENDER WITH THE GPU
        // --------------------------------------
        guiEngine.endFrame();
    }

    // --------------------------------------
    // MEMORY MANAGEMENT & CLEANUP 
    // --------------------------------------
    //fftw_destroy_plan(plan);  // The destructor now does it automatically when `main` returns.

    return 0;   // destructor clean up: signalPrecessor first, then guiEngine
}

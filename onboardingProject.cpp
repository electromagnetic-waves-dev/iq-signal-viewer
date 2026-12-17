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
#include "spectrumRidgeView.hpp"

#ifndef ASSET_DIR
#define ASSET_DIR "."           // Fall back to the current working directory
#endif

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
    //const double frequencyOffset = 0.2e6;       // 200 kHz frequency offset (Carrier) 
    const double frequencyOffset = 0.02e6;       // 20 kHz frequency offset (Carrier) 
    const int waterfallRows = 100;              // Number of FFT rows kept in history (time evolution)

    SignalProcessor signalProcessor(fastFourierTransformSize, sampleRate, frequencyOffset, waterfallRows);
    const std::complex<double>* timeDomainRawSignal = signalProcessor.getTimeDomainRawSignal();
    const std::vector<float>& timeAxis = signalProcessor.getTimeAxis();
    const std::vector<float>& frequencyAxis = signalProcessor.getFrequencyAxis();
    const std::vector<float>& guiTimeInPhase = signalProcessor.getGuiTimeInPhase();
    const std::vector<float>& guiFrequencyMagnitude = signalProcessor.getGuiFrequencyMagnitude();
    const std::vector<float>& guiFrequencyPeak = signalProcessor.getGuiFrequencyPeak();
    const std::vector<float>& waterfallPlotMatrix = signalProcessor.getWaterfallPlotMatrix();
 
    bool showSpectrum = false;          // off/false = show I/Q helix (default). on/true = show spectrum ridges  
    bool showAurora = false;            // Only used shown while showSpectrum is on/true
    int helixSamplesShown = 128;         // Slider, ~25 turns of the 200 kHz carrier 
    AuroraRenderer auroraRenderer(fastFourierTransformSize, waterfallRows);
    SpectrumRidgeView spectrumRidgeView(fastFourierTransformSize, waterfallRows);

    // 3D view camera angel (radians). Defaults reproduce the true isometric view: yaw 45°, pitch 35.26°
    float defaultViewYawValue = 0.785398f;
    float defaultViewPitchValue = 0.615480f; 
    float viewYaw = defaultViewYawValue;      // Rotation around the z axis, left and right
    float viewPitch = defaultViewPitchValue;    // Rotation around the x axis or y axis, up and down 

    // --------------------------------------
    // REAL-TIME RENDER LOOP (60 FPS the living loop, the system is alive and running) 
    // --------------------------------------
    while(!guiEngine.shouldClose())
    {
        guiEngine.beginFrame();

        const bool useSimulation = guiEngine.isSimulationActive();
        const double frameSeconds = std::min(ImGui::GetIO().DeltaTime, 0.1f);       // Limit the time step to 100 ms to avoid jumps when the window is dragged or minimized
        signalProcessor.processNextBlock(useSimulation, ASSET_DIR "/data/live.iq", frameSeconds);

        // --------------------------------------
        // Inject new sand particles in the Aurora cloud (2D-Structure)
        // --------------------------------------
        const bool auroraActive = showSpectrum && showAurora;
        if(showSpectrum)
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
            //ImPlot::PlotLine("Spectrum", frequencyAxis.data(), guiFrequencyMagnitude.data(), fastFourierTransformSize);
            ImPlotSpec peakSpectrum;
            peakSpectrum.LineColor = ImVec4(1.0f, 1.0f, 1.0f, 0.35f);           // faint
            ImPlot::PlotLine("Peak hold", frequencyAxis.data(), guiFrequencyPeak.data(), fastFourierTransformSize);
            ImPlot::PlotLine("Average", frequencyAxis.data(), guiFrequencyMagnitude.data(), fastFourierTransformSize);
            ImPlot::EndPlot();
        }
        ImGui::End();

        guiEngine.placeInCell("viewTop");     // waterfall
        if(ImPlot::BeginPlot("##Waterfall", ImVec2(-1, -1)))
        {
            ImPlot::SetupAxes("Frequency (MHz)", "Time (History)");
            ImPlot::PushColormap(ImPlotColormap_Viridis);   // dark (weak) --> yellow (strong); made for intensity 
            ImPlot::PlotHeatmap("Waterfall", waterfallPlotMatrix.data(), waterfallRows, fastFourierTransformSize, 
            -20.0f, 80.0f,                                                                                 // dB range of the real data: noise 10-20, carrier ~55, jammer ~67 
            nullptr, ImPlotPoint(frequencyAxis.front(), 0.0), ImPlotPoint(frequencyAxis.back(), 1.0));     // x-axis in MHz
            ImPlot::PopColormap();
            ImPlot::EndPlot();
        }
        ImGui::End();

        guiEngine.placeInCell("view3D");      // 3D Aurora draw list
        if(ImGui::BeginChild("##3D Isometric", ImVec2(-1, -1), true))
        {
            ImGui::Checkbox("Spectrum", &showSpectrum);     // Toggle at runtime. Options raw (before the canvas, so the rotate button doesn't steal the click)
            ImGui::SameLine();
            ImGui::BeginDisabled(!showSpectrum);            // Aurora only makes sense on the spectrum
            ImGui::Checkbox("Aurora", &showAurora);
            ImGui::EndDisabled();
            if(!showSpectrum)
            {
                ImGui::SameLine();
                ImGui::SetNextItemWidth(200.0f);
                ImGui::SliderInt("Samples", &helixSamplesShown, 16, fastFourierTransformSize, "%d", ImGuiSliderFlags_Logarithmic);
            }

            ImDrawList* drawList = ImGui::GetWindowDrawList();
            ImVec2 canvasPosition = ImGui::GetCursorScreenPos();
            ImVec2 canvasSize = ImGui::GetContentRegionAvail();

            // An invisible button covering the canvas catches the mouse: drag to rotate, double-click to reset
            ImGui::InvisibleButton("##Rotate3D", canvasSize);
            if(ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
            {
                viewYaw += ImGui::GetIO().MouseDelta.x * 0.01f;
                viewPitch = std::clamp(viewPitch + ImGui::GetIO().MouseDelta.y * 0.01f, IsometricProjection::minPitch, IsometricProjection::maxPitch); // Never look from below the floor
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
                drawIqHelix(drawList, projection, timeDomainRawSignal, timeAxis, helixSamplesShown); 
            }
            else 
            {
                // The spectrum ridges and Aurora particles
                spectrumRidgeView.draw(
                    drawList, 
                    projection, 
                    waterfallPlotMatrix, 
                    frequencyAxis, 
                    auroraActive ? &auroraRenderer : nullptr, 
                    static_cast<float>(ImGui::GetTime())
                );   // time is only used for the Aurora flicker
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
    // The destructor now does it automatically when `main` returns.

    return 0;   // destructor clean up: signalPrecessor first, then guiEngine
}

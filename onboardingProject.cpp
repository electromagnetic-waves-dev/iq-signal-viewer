#include <iostream>
#include <vector>
#define _USE_MATH_DEFINES       // Enable the definition of mathematical constants (like M_PI) in cmath
#include <cmath>
#include <complex>
#include <memory>
#include <algorithm>
#include <fftw3.h>              // brew install fftw. Installed package via vcpkg. Include the FFTW library for fast Fourier transforms. 
#include <GLFW/glfw3.h>         // Include the GLFW library for window management and OpenGL context creation.
#include "imgui.h"              // Include the Dear ImGui library for creating graphical user interfaces.
#include "imgui_impl_glfw.h"    // Include the Dear ImGui GLFW backend for integration with GLFW.
#include "imgui_impl_opengl3.h" // Include the Dear ImGui OpenGL3 backend for rendering with OpenGL 3.
#include "implot.h"             // Include the ImPlot library for creating plots and graphs within Dear ImGui.

// Definition of Pi 
//const double PI = 3.14159265358979323846;
const double PI = M_PI;

int main() 
{
    // 1. Initialize the window via GLFW and set up the OpenGL context for rendering.
    if(!glfwInit())
    {
        return -1; // Initialization failed
    }

    // macOS only provides OpenGL 3.2+ as a forward-compatible core profile (otherwise you get legacy OpenGL 2.1)
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);

    GLFWwindow* window = glfwCreateWindow(1280, 720, "Digital Signal Processing CAD-like viewer 3D", NULL, NULL);
    glfwMakeContextCurrent(window);     // Create an OpenGL context and make it current for the window
    glfwSwapInterval(1);                // Enable V-Sync (60 FPS)

    // 2. Initialize Dear ImGui and set up ImPlot for plotting.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    //ImGui_ImplOpenGL3_Init("#version 130");   // Use OpenGL 3
    ImGui_ImplOpenGL3_Init("#version 150");     // GLSL 1.50 matches OpenGL 3.2 core (required on macOS)

    // --------------------------------------
    // SYSTEM CONFIGURATION and PREALLOCATE MEMORY --------
    // --------------------------------------
    const int fastFourierTransformSize = 1024;  // Size of the FFT
    const double sampleRate = 1e6;  // 1 MHz from PySDR-scenario 
    const double frequencyOffset = 0.2e6;   // 200 kHz frequency offset (Carrier) 

    // Smart pointers for unique ownership of preallocated memorybuffers (No heap-fragmentation in the loop)
    auto timeDomainRawSignal = std::make_unique<std::complex<double>[]>(fastFourierTransformSize);      // Preallocate memory for time-domain raw signal
    auto windowedSignal = std::make_unique<std::complex<double>[]>(fastFourierTransformSize);           // Preallocate memory for windowed signal

    // Fast Fourier Transform West - FFTW specifics for preallocated buffers (input and output. Requires fftw_complex) 
    auto inputBufferFFTW = std::make_unique<fftw_complex[]>(fastFourierTransformSize);  // Preallocate memory for FFTW input buffer
    auto outputBufferFFTW = std::make_unique<fftw_complex[]>(fastFourierTransformSize); // Preallocate memory for FFTW output buffer

    // Create an execution plan for Fastest Fourier Transform in the West (FFTW library). Do once outside the loop for efficiency.
    fftw_plan plan = fftw_plan_dft_1d(fastFourierTransformSize, inputBufferFFTW.get(), outputBufferFFTW.get(), FFTW_FORWARD, FFTW_MEASURE); 

    // Preallocate coordinate axis for the ImPlot()-graphs (1D vector for X-axis) 
    //std::vector<double> timeAxis(fastFourierTransformSize); 
    //std::vector<double> frequencyAxis(fastFourierTransformSize);
    std::vector<float> timeAxis(fastFourierTransformSize); 
    std::vector<float> frequencyAxis(fastFourierTransformSize);

    // Preallocate signal vector (floats) for ImPlot can read directly into 60 FPS 
    std::vector<float> guiTimeInPhase(fastFourierTransformSize);
    std::vector<float> guiFrequencyMagnitude(fastFourierTransformSize); //in dB 

    // Calculate the x-axis time once for all samples before the loop starts (simplified complexity)
    for(int n = 0; n < fastFourierTransformSize; n++)
    {
        timeAxis[n] = (n / sampleRate) * 1e6; // Convert to microseconds (us) for better visualization in the GUI
        frequencyAxis[n] = ((sampleRate / -2.0) + (n * (sampleRate / fastFourierTransformSize))) / 1e6; // Frequency converted to MHz;
    }

    // Matrix for the Top view (Waterfall plot / I/Q constellation / Spectrogram Matrix) - Preallocate memory with silent noise (-100 dB) for the first frame to avoid visual artifacts in the GUI
    //std::vector<float> waterfallPlotMatrix(100 * fastFourierTransformSize, -100.0f); // 100 rows of FFT data (time evolution) with initial value of -100 dB
    const int waterfallRows = 100; // Number of FFT rows kept in history (time evolution)
    std::vector<float>waterfallPlotMatrix(waterfallRows * fastFourierTransformSize, -100.0f); // 100 rows of FFT data (time evolution) with initial value of -100 dB

    // 3D view camera angel (radians). Defaults reproduce the true isometric view: yaw 45°, pitch 35.26°
    float defaultViewYawValue = 0.785398f;
    float defaultViewPitchValue = 0.615480f; 
    float viewYaw = defaultViewYawValue;      // Rotation around the z axis, left and right
    float viewPitch = defaultViewPitchValue;    // Rotation around the x axis or y axis, up and down 

    // --------------------------------------
    // REAL-TIME RENDER LOOP (60 FPS the living loop, the system is alive and running) 
    // --------------------------------------
    while(!glfwWindowShouldClose(window))
    {
        glfwPollEvents(); // Poll for and process events (keyboard, mouse, etc.)

        // Start a new graphical frame for Dear ImGui and ImPlot
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame(); 

        // --------------------------------------
        // 3D-DIMENSION: DATA-GENERATING / RUNTIME-CURRENT (every frame generate carrier + noise) 
        // --------------------------------------
        for(int n = 0; n < fastFourierTransformSize; ++n)
        {
            double t = n / sampleRate;  // Time in seconds for each sample
            // Generate a complex sinus wave (I/Q-data): e^(j * 2*PI * f * t) 
            double inPhaseComponent = std::cos(2*PI * frequencyOffset * t);
            double quadratureComponent = std::sin(2*PI * frequencyOffset * t); 

            // Add some simulated white Gaussian noise to the signal (PySDR-scenarion)
            double noiseAmplitudeInPhase = ((double)rand() / RAND_MAX - 0.5) * 0.2;      // Noise amplitude for I-component
            double noiseAmplitudeQuadrature = ((double)rand() / RAND_MAX - 0.5) * 0.2;   // Noise amplitude for Q-component 

            timeDomainRawSignal[n] = std::complex<double>(inPhaseComponent + noiseAmplitudeInPhase, quadratureComponent + noiseAmplitudeQuadrature);

            // Copy the In-phase component (I) directly to the GUI vector for the Front view (Time-domain) visualization
            guiTimeInPhase[n] = static_cast<float>(timeDomainRawSignal[n].real());
        }

        // --------------------------------------
        // 2D-DIMENTION: SIGNAL-PROCESSING (windowing) / SIMPLYFED COMPLEXITY (the linear dataflow)
        // --------------------------------------
        // 1. Apply a Hanning window to the time-domain (to reduce spectral leakage)
        for(int n = 0; n < fastFourierTransformSize; ++n)
        {
            double hanningWindow = 0.54 - 0.46*std::cos(2*PI * n/(fastFourierTransformSize - 1));
            windowedSignal[n] = timeDomainRawSignal[n] * hanningWindow;

            // Copy the windowed signal to the FFTW input buffer (for FFT computation)
            inputBufferFFTW[n][0] = windowedSignal[n].real(); // I-component (real part)
            inputBufferFFTW[n][1] = windowedSignal[n].imag(); // Q-component (imaginary part)
        }

        // 2. Execute lightning-fast FFT (run machine code directly on the CPU) to transform the windowed time-domain signal into the frequency domain
        fftw_execute(plan); // Perform FFT using the precomputed plan

        // 3. Calculate the magnitude (dB) and perform a FFT shift (DC in the middle, DC component to the center of the spectrum)
        //auto frequencyDomainMagnitude = std::make_unique<double[]>(fastFourierTransformSize); // Preallocate memory for frequency-domain magnitude
        for(int n = 0; n < fastFourierTransformSize; ++n)
        {
            // Find the correct shifted index: (n + fastFourierTransformSize/2) % fastFourierTransformSize
            int shiftedIndex = (n + fastFourierTransformSize / 2) % fastFourierTransformSize;
            
            double realPart = outputBufferFFTW[shiftedIndex][0];
            double imaginaryPart = outputBufferFFTW[shiftedIndex][1];

            // Pythagoras theorem to calculate the magnitude (dB): sqrt(I^2 + Q^2) 
            double magnitude = std::sqrt(realPart * realPart + imaginaryPart * imaginaryPart);

            // Transform to logarithmic scale (dB view)
            //frequencyDomainMagnitude[n] = 10.0 * std::log10(magnitude * magnitude);

            // Save the result directly in our GUI vector for the LEFT view 
            guiFrequencyMagnitude[n] = static_cast<float>(10.0 * std::log10(magnitude * magnitude));
        }

        // 4. Roll the waterfall matrix one row down (time evolution) and write the newest spectrum into row 0
        std::copy_backward(waterfallPlotMatrix.begin(), waterfallPlotMatrix.end() - fastFourierTransformSize, waterfallPlotMatrix.end());
        std:copy(guiFrequencyMagnitude.begin(), guiFrequencyMagnitude.end(), waterfallPlotMatrix.begin());

        // --------------------------------------
        // SET THE GUI ARCHITUCTURE: The 4 projectionviews (time-domain, frequency-domain, waterfall I/Q-constellation, and Isometric 3D-view) Data to be visualized 
        // --------------------------------------
        /*std::cout << "--- DATA IS SENT TO THE GUI THREAD FOR VISUALIZATION (RENDERING BUFFER) ---" << std::endl;

        // VRA 1: Front view (Time domain view of the raw signal)
        std::cout << "[FRONT VIEW - TIME DOMAIN] (The first 3 samples of the raw signal):\n";
        for(int n = 0; n < 3; ++n)
        {
            std::cout << "    Sample " << n << " --> I (Real): " << timeDomainRawSignal[n].real() << ", Q (Imaginary): " << timeDomainRawSignal[n].imag() << std::endl;
        }

        // VIEW 2: Left view (Frequency domain)
        std::cout << "\n[LEFT VIEW - FREQUENCY DOMAIN, SPECTRUM] (Spikes around the carrier frequency 200kHz):\n";
        // Print the excerpt around the center to show the frequency spikes visually in the console (for demonstration purposes)
        for(int n = 450; n < 455; n++)
        {
            double frequencyMHz = ((sampleRate / -2.0) + (n * (sampleRate / fastFourierTransformSize))) / 1e6; // Convert to MHz
            std::cout << "    Frequency; " << frequencyMHz << " MHz --> Effect: " << frequencyDomainMagnitude[n] << " dB\n";
        }

        // VIEW 3: Top view (Waterfall plot / I/Q constellation / Spectrogram Matrix)
        std::cout << "\n[TOP VIEW - WATERFALL PLOT / I/Q CONSTELLATION / SPECTROGRAM MATRIX] (Send the FFT vector to the next available row:\n";
        std::cout << "    --> Memory copy (Memcpy) completed: frequency domain magnitude to row [n] n Spectrogram matrix.\n";
        std::cout << "    --> Roll the matrix down: time evolution forward in the Y-direction (Y-axis) to visualize the time evolution of the signal.\n";

        // VIEW 4: Isometic 3D view (The holistic view of the signal. The 3D view is a combination of the time-domain, frequency-domain, and waterfall plot. It provides a comprehensive understanding of the signal's behavior over time and frequency.)
        std::cout << "\n[3D ISOMETRIC OVERVIEW] (Cause-and-effect and damping behavior of the signal over time and distance):\n";
        std::cout << "    --> Generate vertices-buffer: X = Frequency, Y = Time (row), Z = Magnitude (dB).\n";
        std::cout << "    --> Result: A topographical 'wave mountain' is rendered by the GPU without jittering or tearing artifacts.\n";
        */
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
        ImGui::Begin("Digital Signal Processing (DSP) CAD like Dashboard", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);

        // Create 2 columns (Left and Right side)
        ImGui::Columns(2, "CadLikeLayout", true);

        // --------------------------------------
        // VRA 1: Front view (Time domain view of the raw signal via ImPlot)
        // --------------------------------------
        ImGui::Text("FRONT VIEW - TIME DOMAIN (raw signal)");
        if(ImPlot::BeginPlot("##TimeDomain", ImVec2(-1, 320)))
        {
            ImPlot::SetupAxes("Time (us)", "Amplitude (V)");
            ImPlot::PlotLine("I-component", timeAxis.data(), guiTimeInPhase.data(), fastFourierTransformSize);
            ImPlot::EndPlot();
        }

        ImGui::NextColumn(); // Move to the right column

        // --------------------------------------
        // VIEW 2: Left view (Frequency domain view via ImPlot)
        // --------------------------------------
        ImGui::Text("LEFT VIEW - FREQUENCY DOMAIN (FFT-Spectrum)");
        if(ImPlot::BeginPlot("##FrequencyDomain", ImVec2(-1, 320)))
        {
            ImPlot::SetupAxes("Frequency (MHz)", "Effect (dB)");
            ImPlot::PlotLine("Spectrum", frequencyAxis.data(), guiFrequencyMagnitude.data(), fastFourierTransformSize);
            ImPlot::EndPlot();
        }

        ImGui::NextColumn(); // Move to the next row, left column
        
        // --------------------------------------
        // VIEW 3: Top view (Waterfall plot / I/Q constellation / Spectrogram Matrix via ImPlot Heatmap)
        // --------------------------------------
        ImGui::Text("TOP VIEW - WATERFALL PLOT HISTORY");
        if(ImPlot::BeginPlot("##Waterfall", ImVec2(-1, 320)))
        {
            ImPlot::SetupAxes("Frequency (MHz)", "Time (History)");
            // Draw the matrix. For now static, but ready for a rolling loop!
            ImPlot::PlotHeatmap("Waterfall", waterfallPlotMatrix.data(), waterfallRows, fastFourierTransformSize, -100.0f, 20.0f, nullptr);
            ImPlot::EndPlot();
        }

        ImGui::NextColumn(); // Move to the last column (bottom right)

        // --------------------------------------
        // VIEW 4: Isometic 3D view (The holistic view of the signal. The 3D view is a combination of the time-domain, frequency-domain, and waterfall plot. It provides a comprehensive understanding of the signal's behavior over time and frequency.) 
        // [Placeholder for the digital Norrsken]
        // --------------------------------------
        /*ImGui::Text("3D ISOMETRIC VIEW - DIGITAL NORRSKEN");
        ImGui::Dummy(ImVec2(-1, 320));
        ImGui::TextWrapped("Here we integrate the next layer: Shaders and Vertex-buffers for transforming particles into a waving Norrsken");*/
        ImGui::Text("3D ISOMETRIC VIEW - Part one");
        //ImPlot is 2D only, so the 3D view is projected by hand onto an ImGui draw list (X = Frequency, Y = Time (row), Z = Magnitude (dB))
        if(ImGui::BeginChild("##3D Isometric", ImVec2(-1, 320), true))
        {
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

            if(ImGui::IsAnyItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                viewYaw = defaultViewYawValue;
                viewPitch = defaultViewPitchValue;
            }

            const float magnitudeMinDb = -20.0f;    // Floor of the Z-axis (dB)
            const float magnitudeMaxDb = 60.0f;     // Top of the Z-axis (dB)
            const int rowStep = 4;                  // Draw every 4th history row (25 ridge lines)
            const int binStep = 4;                  // Draw every 4th frequency bin (256 points per ridge line)

            // Isometric projection: X and Y axes 30 degress from horizontal, Z straight up. Fit the box inside the canvas. 
            const float cos30 = 0.8660254f;
            const float sin30 = 0.5f;
            float groundScale = std::min(canvasSize.x * 0.85f / (2.0f * cos30), canvasSize.y * 0.85f / 1.6f);
            float heightScale = groundScale * 0.6f;
            ImVec2 origin(canvasPosition.x + canvasSize.x * 0.5f, canvasPosition.y + (canvasSize.y - (groundScale + heightScale)) * 0.5f + heightScale);

            // Normalized coordinates [0, 1] : frequency (_fx), time (_ty, 0 = oldest/back, 1 = newest/front), magnitude (_mz)
            /*auto projection = [&](float _fx, float _ty, float _mz) 
            {
                //return ImVec2(origin.x + (_fx - _ty) * cos30 * groundScale, origin.y + (_fx + _ty) * sin30 * groundScale - _mz * heightScale);
                //return ImVec2(origin.x + (_ty - _fx) * cos30 * groundScale, origin.y + (_fx + _ty) * sin30 * groundScale - _mz * heightScale);
                float fxFlipped = 1.0f - _fx; // Reverse frequency so -0.5 MHz is on the left and +0.5 MHz on the right (as read on screen)
                return ImVec2(origin.x + (_ty - fxFlipped) * cos30 * groundScale, origin.y + (fxFlipped + _ty) * sin30 * groundScale - _mz * heightScale);
            };*/
            ImVec2 center(origin.x, origin.y + 0.5f * groundScale);
            float viewScale = groundScale * 1.2247f;        // Matches the old isometric size at the default angles 
            float cosYaw = std::cos(viewYaw);
            float sinYaw = std::sin(viewYaw);
            float heightFactor = heightScale * std::cos(viewPitch) / 0.8165f;
            auto projection = [&](float _fx, float _ty, float _mz)
            {
                float u = (1.0f - _fx) - 0.5f;              // Frequency, flipped as before, centred on 0
                float v = _ty - 0.5f;                       // Time, centred on 0
                float screenX = v * cosYaw - u * sinYaw;
                float depth = u * cosYaw + v * sinYaw;      // Distance toward the viewer along the ground

                return ImVec2(center.x + screenX * viewScale, center.y + depth * std::sin(viewPitch) * viewScale - _mz * heightFactor);
            };

            auto normalizeDb = [&](float _dB)
            {
                return std::clamp((_dB - magnitudeMinDb) / (magnitudeMaxDb - magnitudeMinDb), 0.0f, 1.0f);
            };

            // Axes from the back corner: Frequency, Time and Magnitude
            /*ImU32 axisColor = IM_COL32(180, 180, 190, 255);
            drawList->AddLine(projection(0, 0, 0), projection(0, 1, 0), axisColor);
            drawList->AddText(projection(0, 1.08f, 0), axisColor, "Time (History)");
            drawList->AddText(projection(0, 0, 1.08f), axisColor, "Magnitude (dB)");*/
            
            // Axes from the back corner: Time (right), Frequency (left) and Magnitude (up)
            /*ImU32 axisColor = IM_COL32(180, 180, 190, 255);
            drawList->AddLine(projection(0, 0, 0), projection(0, 1, 0), axisColor); // Time axis (now runs to the right)
            drawList->AddLine(projection(0, 0, 0), projection(1, 0, 0), axisColor); // Frequency axis (now runs to the left) 
            
            // Draw text with its right edge at the anchor point (used for labels on the left side and at the right border)
            auto addTextRightAligned = [&](ImVec2 _anchor, const char* _text)
            {
                ImVec2 textSize = ImGui::CalcTextSize(_text);
                drawList->AddText(ImVec2(_anchor.x - textSize.x, _anchor.y), axisColor, _text);
            }; 

            addTextRightAligned(projection(-1.0f, 0.8f, -1.0f), "Time (History)");
            addTextRightAligned(projection(1.08f, 0, 0), "Frequency (MHz)");
            drawList->AddText(projection(0, 0, 1.08f), axisColor, "Magnitude (dB)");*/

            // Axes from the back corner (fx = 1, ty = 0): Time (right), Frequency (left) and Magnitude (up)
            ImU32 axisColor = IM_COL32(180, 180, 190, 255);
            drawList->AddLine(projection(1, 0, 0), projection(1, 1, 0), axisColor);     // Time axis (back-right edge)
            drawList->AddLine(projection(1, 0, 0), projection(0, 0, 0), axisColor);     // Frequency axis (back-left edge)
            drawList->AddLine(projection(1, 0, 0), projection(1, 0, 1), axisColor);     // Magnitude axis (up)

            // Draw text with its right edge at the anchor point (used for labels on the left side and at the right border)
            auto addTextRightAligned = [&](ImVec2 _anchor, const char* _text)
            {
                ImVec2 textSize = ImGui::CalcTextSize(_text);
                drawList->AddText(ImVec2(_anchor.x - textSize.x, _anchor.y), axisColor, _text);
            };

            addTextRightAligned(projection(-0.08f, 0, 0), "Frequency (MHz)");          // Beyond the left corner
            drawList->AddText(projection(1, 1.18f, 0), axisColor, "Time (History)");    // Beyond the right corner
            drawList->AddText(projection(1, 0, 1.08f), axisColor, "Magnitude (dB)");    // Above the back corner

            // Ridge lines drawn back (oldest) to front (newest). Each segment is first filled with the background color so it hides the ridges behind it.
            ImU32 fillColor = IM_COL32(25, 25, 30, 255);
            /*for(int row = waterfallRows - 1; row >= 0; row -= rowStep)
            {*/
            bool newestInFront = sinYaw > 0.0f;     // Which end of the time axis faces the viewer
            int rowCount = (waterfallRows - 1) / rowStep + 1;
            for(int i = 0; i < rowCount; ++i)
            {
                int row = waterfallRows - 1 - (newestInFront ? i : rowCount - 1 - i) * rowStep;
                
                const float* spectrumRow = &waterfallPlotMatrix[row * fastFourierTransformSize];
                float ty = 1.0f - static_cast<float>(row) / (waterfallRows - 1);

                for(int n = 0; n + binStep < fastFourierTransformSize; n += binStep)
                {
                    float fx0 = static_cast<float>(n) / (fastFourierTransformSize - 1);
                    float fx1 = static_cast<float>(n + binStep) / (fastFourierTransformSize - 1);
                    float mz0 = normalizeDb(spectrumRow[n]);
                    float mz1 = normalizeDb(spectrumRow[n + binStep]);

                    ImVec2 top0 = projection(fx0, ty, mz0);
                    ImVec2 top1 = projection(fx1, ty, mz1);
                    drawList->AddQuadFilled(top0, top1, projection(fx1, ty, 0), projection(fx0, ty, 0), fillColor);

                    // Color the line by magnitude with the same colormap as the waterfall heatmap 
                    ImU32 lineColor = ImGui::GetColorU32(ImPlot::SampleColormap(0.5f * (mz0 + mz1)));
                    drawList->AddLine(top0, top1, lineColor, 1.5f);
                }
            }

            /*// Frequency tick labels along the front edge */ 
            // Frequency tick labels along the front-right edge, -0.50 (left) → +0.50 (right)
            char tickLabel[16];
            for(float fx = 0.0f; fx <= 1.0f; fx += 0.25f)
            {
                snprintf(tickLabel, sizeof(tickLabel), "%.2f", frequencyAxis.front() + fx * (frequencyAxis.back() - frequencyAxis.front()));
                drawList->AddText(projection(fx, 1.02f, 0), axisColor, tickLabel);
                //addTextRightAligned(projection(fx, 1.02f, 0), tickLabel);
            }
        }

        ImGui::EndChild();  // Close/end the window 
        ImGui::End(); // Close/end the window

        // --------------------------------------
        // SWAP BUFFERS AND RENDER WITH THE GPU
        // --------------------------------------
        ImGui::Render();
        int displayWidth;
        int displayHeight;
        glfwGetFramebufferSize(window, &displayWidth, &displayHeight);
        glViewport(0, 0, displayWidth, displayHeight);
        glClearColor(0.1f, 0.1f, 0.12f, 1.0f); // Dark space grey background
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }

    // --------------------------------------
    // MEMORY MANAGEMENT & CLEANUP 
    // --------------------------------------
    fftw_destroy_plan(plan);
    /*ImPlot::DestroyContext();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();*/
    
    ImGui_ImplOpenGL3_Shutdown();       // Shut down the renderer backend (releases its GPU resources)
    ImGui_ImplGlfw_Shutdown();          // Shut down the platform backend (removes its GLFW callbacks)
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    //std::cout << "--- SYSTEM STATUS: STABLE AND READY FOR THE NEXT VECTOR ITERATION ---" << std::endl;
    std::cout << "--- SYSTEM STATUS: clean shutdown complete ---" << std::endl;

    return 0;
}

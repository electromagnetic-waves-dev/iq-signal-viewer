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
#include <fstream>              // Include the fstream library for file input/output operations.

#include <RmlUi/Core.h>
#include <RmlUi_Platform_GLFW.h>
#include <RmlUi_Renderer_GL3.h>

#ifndef ASSET_DIR
#define ASSET_DIR "."           // Fall back to th ecurrent working directory
#endif

// Definition of Pi 
//const double PI = 3.14159265358979323846;
const double PI = M_PI;

// Function to read the next block of live I/Q data from a file into a buffer. The function takes the filename, a unique pointer to a complex double array, and the size of the block to read. It returns a boolean indicating success or failure.
bool readNextLiveBlock(const std::string& _filename, std::unique_ptr<std::complex<double>[]>& _buffer, int _size)
{
    // Static file drift pointer to keep the file open between every frame iteration
    static std::ifstream iqFile;
    static std::string currentFileName = "";

    // If the file is not open or we have switched file --> Open it binary
    if(!iqFile.is_open() || currentFileName != _filename)
    {
        iqFile.close();
        iqFile.open(_filename, std::ios::binary);
        currentFileName = _filename;
    }

    if(!iqFile)
    {
        return false; // File could not be found/opened or is corrupted
    }

    // We read the I/Q data in blocks of 32-bites (4 bytes) float, which is industry standard for SDR (Software Defined Radio) applications. 
    // Each I/Q sample consists of two 32-bit floats: one for the in-phase (I) component and one for the quadrature (Q) component.
    // Every sample requires 2 * sizeof(float) -> I and Q sequentially 
    std::vector<float> rawBlock(_size * 2);
    iqFile.read(reinterpret_cast<char*>(rawBlock.data()), _size * 2 * sizeof(float));

    // Check if we reached the end of the file. If so, rewind to the beginning for continuous playback.
    if(iqFile.gcount() < static_cast<std::streamsize>(_size * 2 * sizeof(float)))
    {
        iqFile.clear();
        iqFile.seekg(0, std::ios::beg);     // Loop back to the beginning 
        iqFile.read(reinterpret_cast<char*>(rawBlock.data()), _size * 2 * sizeof(float));
    }

    // Transfer the raw float pairs straight into the preallocated complex software buffer (I/Q data). The I component is the real part, and the Q component is the imaginary part.
    for(int n = 0; n < _size; n++)
    {
        double inPhaseComponent = static_cast<double>(rawBlock[2 * n]);
        double quadratureComponent = static_cast<double>(rawBlock[2 * n + 1]);

        _buffer[n] = std::complex<double>(inPhaseComponent, quadratureComponent);
    }

    return true;    // Successfully read a block of I/Q data into the buffer
}

// --------------------------------------
// Step 3: Structure for the digital aurora particles (1D-Logic)
// Layer 5: Update the structure for a realistisk Aurora (Motion Blur & Veil effect)
// --------------------------------------
struct AuroraParticle
{
    float frequencyNormalised;          // Normalise frequency [0.0, 1.0] (X-axis)
    float timeNormalised;               // Normalise time [0.0, 1.0] (Y-axis)
    float magnitudeNormalised;          // Normalise effect (Z-axis)
    //float speedY;                       // How fast the particle fades back in time
    float phaseOffset;                  // The particles unique phase movement in the sinus wave
    float lengthBlur;                   // Length of the particles vertical lightbeam (Motion blur)   
    float r, g, b, a;                   // Aurora colors and opacity (lifespan)
};

// --------------------------------------
// Wire up the buttons RmlUi
// --------------------------------------
struct SourceListener : Rml::EventListener 
{
    Rml::ElementDocument* rmlDocument;
    void ProcessEvent(Rml::Event& _event) override
    {
        bool simulate = _event.GetCurrentElement()->GetId() == "buttonSimulation";
        rmlDocument->GetElementById("buttonSimulation") ->SetClass("active", simulate);
        rmlDocument->GetElementById("buttonFile")       ->SetClass("active", !simulate);
        //bool useSimulation = false;       // your own flag that picks noise vs. /data/live.iq
    }
};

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

    GLFWwindow* window = glfwCreateWindow(1280, 720, "Digital Signal Processing CAD-like viewer 3D - Aurora edition", NULL, NULL);
    if(!window)
    {
        glfwTerminate();

        return -1;
    }
    glfwMakeContextCurrent(window);         // Create an OpenGL context and make it current for the window
    glfwSwapInterval(1);                    // Enable V-Sync (60 FPS)
    
    // RmlUi 
    Rml::String openGLMessage; 
    RmlGL3::Initialize(&openGLMessage);     // Loads the GL functions for RmlUi's renderer

    SystemInterface_GLFW rmlSystem(window); 
    RenderInterface_GL3 rmlRender;
    Rml::SetSystemInterface(&rmlSystem);
    Rml::SetRenderInterface(&rmlRender);
    Rml::Initialise();

    Rml::LoadFontFace(ASSET_DIR "/fonts/Lato-Regular.ttf");  // Put the .ttf here

    int frameBufferWidth, frameBufferHeight;
    glfwGetFramebufferSize(window, &frameBufferWidth, &frameBufferHeight);
    rmlRender.SetViewport(frameBufferWidth, frameBufferHeight);
    Rml::Context* rmlContext = Rml::CreateContext("main", {frameBufferWidth, frameBufferHeight});
    int windowWidth;
    int windowHeight;
    glfwGetWindowSize(window, &windowWidth, &windowHeight);

    Rml::ElementDocument* rmlDocument = rmlContext->LoadDocument(ASSET_DIR "/index.rml");
    rmlDocument->Show();        // the <link> loads auroraStyle.rcss automatically 

    SourceListener listener;
    listener.rmlDocument = rmlDocument;        // plain assignment, no designated initializer 
    rmlDocument->GetElementById("buttonSimulation") ->AddEventListener(Rml::EventId::Click, &listener);
    rmlDocument->GetElementById("buttonFile")       ->AddEventListener(Rml::EventId::Click, &listener);

    // Install the GLFW callbacks before ImGUI's init 
    glfwSetWindowUserPointer(window, rmlContext);
    glfwSetCursorPosCallback(window, [](GLFWwindow* _window, double _xPos, double _yPos)
    {
        auto* context = (Rml::Context*)glfwGetWindowUserPointer(_window);
        RmlGLFW::ProcessCursorPosCallback(context, _window, _xPos, _yPos, 0);
    });

    glfwSetMouseButtonCallback(window, [](GLFWwindow* _window, int _button, int _action, int _mods)
    {
        RmlGLFW::ProcessMouseButtonCallback((Rml::Context*) glfwGetWindowUserPointer(_window), _button, _action, _mods);
    });

    glfwSetFramebufferSizeCallback(window, [](GLFWwindow* _window, int _width, int _height)
    {
        RmlGLFW::ProcessFramebufferSizeCallback((Rml::Context*) glfwGetWindowUserPointer(_window), _width, _height);
    });

    // 2. Initialize Dear ImGui and set up ImPlot for plotting.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGui_ImplGlfw_InitForOpenGL(window, true); 
    ImGui_ImplOpenGL3_Init("#version 150");     // GLSL 1.50 matches OpenGL 3.2 core (required on macOS)

    // --------------------------------------
    // SYSTEM CONFIGURATION and PREALLOCATE MEMORY 
    // --------------------------------------
    const int fastFourierTransformSize = 1024;  // Size of the FFT
    const double sampleRate = 1e6;              // 1 MHz from PySDR-scenario 
    const double frequencyOffset = 0.2e6;       // 200 kHz frequency offset (Carrier) 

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

    // Preallocate particle buffer for the Digital Aurora (Keep max 5000 aktive sandparticles)
    std::vector<AuroraParticle> auroraCloud;
    const size_t maxParticles = 5000;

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
        glfwPollEvents();       // Poll for and process events (keyboard, mouse, etc.)
        rmlContext->Update();   // runs the layout, so cell positions are current

        glClear(GL_COLOR_BUFFER_BIT);
        rmlRender.BeginFrame();
        rmlContext->Render();       // Aurora background, panel, cells
        rmlRender.EndFrame();

        // Start a new graphical frame for Dear ImGui and ImPlot
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame(); 
        // For each cell, put an ImGui window over it 
        auto placeInCell = [&](const char* _cellId) 
        {
            Rml::Element* cell = rmlDocument->GetElementById(_cellId);
            Rml::Vector2f position = cell->GetAbsoluteOffset(Rml::BoxArea::Content);
            Rml::Vector2f size = cell->GetBox().GetSize(Rml::BoxArea::Content);
            float scaleFactor = frameBufferWidth / (float)windowWidth;    // Retina: RmlUi uses pixels, ImGui uses points
            ImGui::SetNextWindowPos({position.x / scaleFactor, position.y / scaleFactor});
            ImGui::SetNextWindowSize({size.x / scaleFactor, size.y / scaleFactor});
            ImGui::Begin(_cellId, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground);
        };

        //listener.useSimulation = true;
        //if(listener.useSimulation)
        //{
            //New block of live I/Q data from the file into the time-domain buffer (simulated real-time data acquisition)
            std::string iqPath = "data/live.iq";
            bool dataLoaded = readNextLiveBlock(iqPath, timeDomainRawSignal, fastFourierTransformSize);
        //}

        // Fall back if the file is missing or corrupted: Run a simulated signal generator (complex sinus wave with noise) so the system never crashes! A user can still see the GUI and the 3D Aurora, even if the live data is missing. This is a safety feature for demonstration purposes. 
        if(!dataLoaded)
        {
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
                //guiTimeInPhase[n] = static_cast<float>(timeDomainRawSignal[n].real());
            }
        }

        // Copy the In-phase component (I) directly to the GUI vector for the Front view (Time-domain) visualization
        for(int n = 0; n < fastFourierTransformSize; ++n)
        {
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
            //guiFrequencyMagnitude[n] = static_cast<float>(10.0 * std::log10(magnitude * magnitude));
            guiFrequencyMagnitude[n] = static_cast<float>(10.0 * std::log10(magnitude * magnitude + 1e-12)); // 1e-12 protects against log(0)
        }

        // 4. Roll the waterfall matrix one row down (time evolution) and write the newest spectrum into row 0
        std::copy_backward(waterfallPlotMatrix.begin(), waterfallPlotMatrix.end() - fastFourierTransformSize, waterfallPlotMatrix.end());
        std:copy(guiFrequencyMagnitude.begin(), guiFrequencyMagnitude.end(), waterfallPlotMatrix.begin());

        // --------------------------------------
        // Inject new sand particles in the Aurora cloud (2D-Structure)
        // --------------------------------------
        const float magnitudeMinDb = -20.0f;
        const float magnitudeMaxDb = 60.0f;

        // Sample for every 8:th frequency for an airy particle cloud  
        for(int n = 0; n < fastFourierTransformSize; n += 8) 
        {
            float dB = guiFrequencyMagnitude[n];
            if(dB > -10.0f)     // Threshold value: Create only particles where there is actual energy/noise
            {
                AuroraParticle particle;
                particle.frequencyNormalised = static_cast<float>(n) / (fastFourierTransformSize - 1);
                particle.timeNormalised = 1.0f;     // Born/Created at the very front, leading edge of time (at the user's end)
                particle.magnitudeNormalised = std::clamp((dB - magnitudeMinDb) / (magnitudeMaxDb - magnitudeMinDb), 0.0f, 1.0f);

                // Anomalydetection: If the signal is extremly strong (for example a Jammer > 40dB) -> Lights up in a cosmic purple/red!
                if(dB > 40.0f)
                {
                    // Intensive magenta
                    particle.r = 0.2f;
                    particle.g = 0.9f;
                    particle.b = 0.4f;
                }
                else 
                {
                    // Ideal image: Normal signal and noise shine in a beautiful aurora green
                    particle.r = 0.2f;
                    particle.g = 0.9f;
                    particle.b = 0.4f;
                }

                particle.a = 1.0f; // Full lightstrength(opacity) when born/created

                auroraCloud.push_back(particle);
            }
        }

        // Update particles positions and tone/fade them out (time evolution)
        for(auto& particle : auroraCloud)
        {
            particle.timeNormalised -= 0.005f;  // Rolles slowly backwards in time (against the back walls)
            particle.a -= 0.005f;               // Fades out smoothly into the background/surrounding
        } 

        // Clear/delete dead particles from the vector in order to keep the buffer/memory clean
        auroraCloud.erase(std::remove_if(auroraCloud.begin(), auroraCloud.end(), [](const AuroraParticle& _particle) { return _particle.timeNormalised <= 0.0f || _particle.a <= 0.0f; }), auroraCloud.end());

        // Limit the maximum amount of particles so we dont eat up the GPU memory
        if(auroraCloud.size() > maxParticles)
        {
            auroraCloud.erase(auroraCloud.begin(), auroraCloud.begin() + (auroraCloud.size() - maxParticles));
        }

        // --------------------------------------
        // Draw GUI-DASHBOARD (the linear window)
        // SET THE GUI ARCHITUCTURE: The 4 projectionviews (time-domain, frequency-domain, waterfall I/Q-constellation, and Isometric 3D-view) Data to be visualized 
        // --------------------------------------
        /*ImGui::SetNextWindowPos(ImVec2(0, 0));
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
            ImPlot::PlotHeatmap("Waterfall", waterfallPlotMatrix.data(), waterfallRows, fastFourierTransformSize, -100.0f, 20.0f, nullptr);
            ImPlot::EndPlot();
        }

        ImGui::NextColumn(); // Move to the last column (bottom right)

        // --------------------------------------
        // VIEW 4: Isometic 3D view (The holistic view of the signal. The 3D view is a combination of the time-domain, frequency-domain, and waterfall plot. It provides a comprehensive understanding of the signal's behavior over time and frequency.) 
        // With digital Aurora (3D runtime)
        // --------------------------------------
        ImGui::Text("3D ISOMETRIC VIEW - Digital Aurora (Rotation support via drag)");
        //ImPlot is 2D only, so the 3D view is projected by hand onto an ImGui draw list (X = Time, Y = Frequency (row), Z = Magnitude (dB))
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

            if(ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                viewYaw = defaultViewYawValue;
                viewPitch = defaultViewPitchValue;
            }

            / *const float magnitudeMinDb = -20.0f;    // Floor of the Z-axis (dB)
            const float magnitudeMaxDb = 60.0f;     // Top of the Z-axis (dB)
            const int rowStep = 4;                  // Draw every 4th history row (25 ridge lines)
            const int binStep = 4;                  // Draw every 4th frequency bin (256 points per ridge line)

            // Isometric projection: X and Y axes 30 degress from horizontal, Z straight up. Fit the box inside the canvas. 
            const float cos30 = 0.8660254f;
            const float sin30 = 0.5f;* /

            // Isometric projection: X and Y axes 30 degress from horizontal, Z straight up. Fit the box inside the canvas. 
            // Calculate camera projection dynamically from the users Sliders/Drag. Scaling and mathmatical center 
            float groundScale = std::min(canvasSize.x * 0.85f / 1.732f, canvasSize.y * 0.85f / 1.6f);
            float heightScale = groundScale * 0.5f;

            ImVec2 center(canvasPosition.x + canvasSize.x * 0.5f, canvasPosition.y + canvasSize.y * 0.55f);
            float viewScale = groundScale * 1.2247f;        // Matches the old isometric size at the default angles 
            float cosYaw = std::cos(viewYaw);
            float sinYaw = std::sin(viewYaw);
            float heightFactor = heightScale * std::cos(viewPitch);
            
            // Universall Lambda function for the projection: Transformes 3D (X=Frequency, Y=Time, Z=Amplitude) into 2D screen coordinates
            // _fx:, _ty:, _mz: [0, 1] (where 0 is the bottom, 0.5 the middle, 1 is the top of Z)
            auto projection = [&](float _fx, float _ty, float _mz)
            {
                float u = _fx - 0.5f;   //(1.0f - _fx) - 0.5f;              // Frequency, flipped as before, centred on 0
                float v = _ty - 0.5f;                       // Time, centred on 0
                float screenX = v * cosYaw - u * sinYaw;
                float depth = u * cosYaw + v * sinYaw;      // Distance toward the viewer along the ground

                //return ImVec2(center.x + screenX * viewScale, center.y + depth * std::sin(viewPitch) * viewScale - _mz * heightFactor);
                // _mz transformed so that 0.5 is the middle line (0.0 V) on the z-axis
                return ImVec2(center.x + screenX * viewScale, center.y + depth * std::sin(viewPitch) * viewScale - (_mz - 0.5) * heightFactor * 2.0f);
            };

            // Color definitions 
            / *ImU32 gridColor = IM_COL32(210, 210, 210, 127);
            ImU32 axisLineColor = IM_COL32(100, 100, 100, 255);
            ImU32 textLabelColor = IM_COL32(50, 50, 50, 255);
            ImU32 ridgeFillColor = IM_COL32(25, 25, 30, 200);

            // Draw 3D-Box and grid (floor and walls. MATPLOTLIB style) 
            // Floor grid (Constant Z = 0, which is -1.0 V)
            for(float f = 0.0f; f <= 1.0; f += 0.25f)
            {
                drawList->AddLine(projection(f, 0.0f, 0.0f), projection(f, 1.0f, 0.0f), gridColor, 1.0f);
            }

            for(float t = 0.0f; t <= 1.01f; t += 0.25f)
            {
                drawList->AddLine(projection(0.0f, t, 0.0f), projection(1.0f, t, 0.0f), gridColor, 1.0f);
            }

            // Back walls grid (frequency wall at Time = 1.0) and (Time wall at frequency = 1.0)
            for(float z = 0.0f; z <= 1.01f; z += 0.25f)
            {
                drawList->AddLine(projection(0.0f, 1.0f, z), projection(1.0f, 1.0f, z), gridColor, 1.0f);
            }

            for(float f = 0.0f; f <= 1.01f; f += 0.25f)
            {
                drawList->AddLine(projection(f, 1.0f, 0.0f), projection(f, 1.0f, 1.0f), gridColor, 1.0f);
            }

            for(float t = 0.0f; t <= 1.0f; t += 0.25f)
            {
                drawList->AddLine(projection(1.0f, t, 0.0f), projection(1.0f, t, 1.0f), gridColor, 1.0f);
            }
            
            // Draw the outer outline axes (the posts for the box). (fx = 1, ty = 0): Time (right), Frequency (left) and Magnitude (up) 
            drawList->AddLine(projection(0.0f, 0.0f, 0.0f), projection(0.0f, 0.0f, 0.0f), axisLineColor, 1.5f);     // Front left
            drawList->AddLine(projection(0.0f, 0.0f, 0.0f), projection(0.0f, 1.0f, 0.0f), axisLineColor, 1.5f);     // Front right
            drawList->AddLine(projection(1.0f, 1.0f, 1.0f), projection(1.0f, 1.0f, 1.0f), axisLineColor, 1.5f);     // Z axis main post (far right)

            // Draw axis-ticks and text labels
            char labelBuffer[32];
            
            // X-axis: Frequency (Hz) -> Goes from 200 to 1000 Hz along the leftside 
            for(float f = 0.0f; f <= 1.01f; f += 0.25f)
            {
                float frequencyHz = 200.0f + f * 800.0f;
                snprintf(labelBuffer, sizeof(labelBuffer), "%.0f", frequencyHz);
                ImVec2 tickPosition = projection(f, 0.0f, 0.0f);

                // Draw a small tick line out from the box
                drawList->AddLine(tickPosition, ImVec2(tickPosition.x - 5, tickPosition.y + 2), axisLineColor, 1.0f);
                drawList->AddText(ImVec2(tickPosition.x - 28, tickPosition.y + 4), textLabelColor, labelBuffer);
            }

            // Axis name Frequency
            ImVec2 frequencyLabelPosition = projection(0.5f, -0.08f, 0.0f);
            drawList->AddText(frequencyLabelPosition, textLabelColor, "frequency (Hz)");

            // Y-axis: Time (ms) -> Goes from 0.0 to 20.0 ms along the right side
            for(float t = 0.0f; t <= 1.01f; t += 0.25f)
            {
                float timeMs = t * 20.0f;
                snprintf(labelBuffer, sizeof(labelBuffer), "%.1f", timeMs);
                ImVec2 tickPosition = projection(0.0f, t, 0.0f);
                drawList->AddLine(tickPosition, ImVec2(tickPosition.x + 5, tickPosition.y + 2), axisLineColor, 1.0f);
                drawList->AddText(ImVec2(tickPosition.x + 8, tickPosition.y + 2), textLabelColor, labelBuffer);
            }

            // Axis name Time  
            ImVec2 timeLabelPosition = projection(-0.08f, 0.5f, 0.0f);
            drawList->AddText(timeLabelPosition, textLabelColor, "time (ms)");

            // Z-axis: Amplitude -> goes from -1.00 to 1.00 vertically at the farthest corner
            for(float z = 0.0f; z <= 1.01f; z += 0.25f)
            {
                float amplitudeValue = -1.0f + z * 2.0f;
                snprintf(labelBuffer, sizeof(labelBuffer), "%.2f", amplitudeValue);
                ImVec2 tickPosition = projection(1.0f, 1.0f, z);
                drawList->AddLine(tickPosition, ImVec2(tickPosition.x + 6, tickPosition.y), axisLineColor, 1.0f);
                drawList->AddText(ImVec2(tickPosition.x + 10, tickPosition.y - 6), textLabelColor, labelBuffer);
            } 

            // Axis name Amplitude
            ImVec2 amplitudeLabelPosition = projection(1.0f, 1.0f, 1.08f);
            drawList->AddText(ImVec2(amplitudeLabelPosition.x + 15, amplitudeLabelPosition.y - 15), textLabelColor, "Amplitude");
            * /

            / *
            // Draw text with its right edge at the anchor point (used for labels on the left side and at the right border)
            auto addTextRightAligned = [&](ImVec2 _anchor, const char* _text)
            {
                ImVec2 textSize = ImGui::CalcTextSize(_text);
                drawList->AddText(ImVec2(_anchor.x - textSize.x, _anchor.y), axisColor, _text);
            };

            addTextRightAligned(projection(-0.08f, 0, 0), "Frequency (MHz)");          // Beyond the left corner
            drawList->AddText(projection(1, 1.18f, 0), axisColor, "Time (History)");    // Beyond the right corner
            drawList->AddText(projection(1, 0, 1.08f), axisColor, "Magnitude (dB)");    // Above the back corner
            * /

            // Draw the static axes in the back corner (fx = 1, ty = 0): Time (right), Frequency (left) and Magnitude (up)
            ImU32 axisColor = IM_COL32(180, 180, 190, 100);                             // Weak alfa/opacity in order to let the Aurora pop up
            drawList->AddLine(projection(1, 0, 0), projection(1, 1, 0), axisColor);     // Time axis (back-right edge)
            drawList->AddLine(projection(1, 0, 0), projection(0, 0, 0), axisColor);     // Frequency axis (back-left edge)
            drawList->AddLine(projection(1, 0, 0), projection(1, 0, 1), axisColor);     // Magnitude axis (up)

            // The signals data / ridge lines (waterfall matrix in 3D)
            // Render layer 1: Ridge lines drawn back (oldest) to front (newest). Each segment is first filled with the background color so it hides the ridges behind it.
            // (The static topographic bottom)
            ImU32 fillColor = IM_COL32(25, 25, 30, 200);
            const int rowStep = 4;                  // Draw every 4th history row (25 ridge lines)
            const int binStep = 8;                  // Draw every 8th frequency bin (256 points per ridge line)
            bool newestInFront = sinYaw > 0.0f;     // Which end of the time axis faces the viewer
            int rowCount = (waterfallRows - 1) / rowStep + 1;

            //const float magnitudeMinDb = -20.0f;    // Floor of the Z-axis (dB)
            //const float magnitudeMaxDb = 60.0f;     // Top of the Z

            auto normalizeDb = [&](float _dB)
            {
                return std::clamp((_dB - magnitudeMinDb) / (magnitudeMaxDb - magnitudeMinDb), 0.0f, 1.0f);
            };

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

                    // Fill the surface under the line to hide the ridges behind it (the topographic surface)
                    //drawList->AddQuadFilled(top0, top1, projection(fx1, ty, 0.0f), projection(fx0, ty, 0.0f), ridgeFillColor);

                    // Color the line by magnitude with the same colormap as the waterfall heatmap 
                    ImU32 lineColor = ImGui::GetColorU32(ImPlot::SampleColormap(0.4f * (mz0 + mz1)));
                    drawList->AddLine(top0, top1, lineColor, 1.0f);
                }
            }

            // --------------------------------------
            // Render layer 2: Apply the digital Aurora particle cloud!
            // --------------------------------------
            for(const auto& particle : auroraCloud)
            {
                // Project the particles 3D position (Time, Frequency, Effect) to the screen
                ImVec2 screenPosition = projection(particle.frequencyNormalised, particle.timeNormalised, particle.magnitudeNormalised);
                // Convert the particle colors to the ImGui-colorformat (RGBA)
                ImU32 particleColor = IM_COL32(static_cast<int>(particle.r * 255), static_cast<int>(particle.g * 255), static_cast<int>(particle.b * 255), static_cast<int>(particle.a * 255));

                // Draw the particles like hovering sandparticles (circle with 2 pixels radie)
                drawList->AddCircleFilled(screenPosition, 2.0f, particleColor, 4);
                // Optional: Add a soft glowing "Aurora line" straight down towards the floor for deepth effect
                ImVec2 groundPosition = projection(particle.frequencyNormalised, particle.timeNormalised, 0.0f);
                drawList->AddLine(screenPosition, groundPosition, IM_COL32(static_cast<int>(particle.r * 255), static_cast<int>(particle.g * 255), static_cast<int>(particle.b * 255), static_cast<int>(particle.a * 35)), 1.0f);
            }

            // Frequency tick labels along the front-right edge, -0.50 (left) → +0.50 (right)
            / *char tickLabel[16];
            for(float fx = 0.0f; fx <= 1.0f; fx += 0.25f)
            {
                snprintf(tickLabel, sizeof(tickLabel), "%.2f", frequencyAxis.front() + fx * (frequencyAxis.back() - frequencyAxis.front()));
                drawList->AddText(projection(fx, 1.02f, 0), axisColor, tickLabel);
            }* /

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
        }*/

        placeInCell("viewFront");   // The time-domain ImPlot code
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

        placeInCell("viewLeft");    // Spectrum, Frequency domian
        if(ImPlot::BeginPlot("##FrequencyDomain", ImVec2(-1, -1)))
        {
            ImPlot::SetupAxes("Frequency (MHz)", "Effect (dB)");
            ImPlot::PlotLine("Spectrum", frequencyAxis.data(), guiFrequencyMagnitude.data(), fastFourierTransformSize);
            ImPlot::EndPlot();
        }
        ImGui::End();

        placeInCell("viewTop");     // waterfall
        if(ImPlot::BeginPlot("##Waterfall", ImVec2(-1, -1)))
        {
            ImPlot::SetupAxes("Frequency (MHz)", "Time (History)");
            ImPlot::PlotHeatmap("Waterfall", waterfallPlotMatrix.data(), waterfallRows, fastFourierTransformSize, -100.0f, 20.0f, nullptr);
            ImPlot::EndPlot();
        }
        ImGui::End();

        placeInCell("view3D");      // 3D Aurora draw list
        if(ImGui::BeginChild("##3D Isometric", ImVec2(-1, -1), true))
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

            if(ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                viewYaw = defaultViewYawValue;
                viewPitch = defaultViewPitchValue;
            }

            /*const float magnitudeMinDb = -20.0f;    // Floor of the Z-axis (dB)
            const float magnitudeMaxDb = 60.0f;     // Top of the Z-axis (dB)
            const int rowStep = 4;                  // Draw every 4th history row (25 ridge lines)
            const int binStep = 4;                  // Draw every 4th frequency bin (256 points per ridge line)

            // Isometric projection: X and Y axes 30 degress from horizontal, Z straight up. Fit the box inside the canvas. 
            const float cos30 = 0.8660254f;
            const float sin30 = 0.5f;*/

            // Isometric projection: X and Y axes 30 degress from horizontal, Z straight up. Fit the box inside the canvas. 
            // Calculate camera projection dynamically from the users Sliders/Drag. Scaling and mathmatical center 
            float groundScale = std::min(canvasSize.x * 0.85f / 1.732f, canvasSize.y * 0.85f / 1.6f);
            float heightScale = groundScale * 0.5f;

            ImVec2 center(canvasPosition.x + canvasSize.x * 0.5f, canvasPosition.y + canvasSize.y * 0.55f);
            float viewScale = groundScale * 1.2247f;        // Matches the old isometric size at the default angles 
            float cosYaw = std::cos(viewYaw);
            float sinYaw = std::sin(viewYaw);
            float heightFactor = heightScale * std::cos(viewPitch);
            
            // Universall Lambda function for the projection: Transformes 3D (X=Frequency, Y=Time, Z=Amplitude) into 2D screen coordinates
            // _fx:, _ty:, _mz: [0, 1] (where 0 is the bottom, 0.5 the middle, 1 is the top of Z)
            auto projection = [&](float _fx, float _ty, float _mz)
            {
                float u = _fx - 0.5f;   //(1.0f - _fx) - 0.5f;              // Frequency, flipped as before, centred on 0
                float v = _ty - 0.5f;                       // Time, centred on 0
                float screenX = v * cosYaw - u * sinYaw;
                float depth = u * cosYaw + v * sinYaw;      // Distance toward the viewer along the ground

                //return ImVec2(center.x + screenX * viewScale, center.y + depth * std::sin(viewPitch) * viewScale - _mz * heightFactor);
                // _mz transformed so that 0.5 is the middle line (0.0 V) on the z-axis
                return ImVec2(center.x + screenX * viewScale, center.y + depth * std::sin(viewPitch) * viewScale - (_mz - 0.5) * heightFactor * 2.0f);
            };

            // Color definitions 
            /*ImU32 gridColor = IM_COL32(210, 210, 210, 127);
            ImU32 axisLineColor = IM_COL32(100, 100, 100, 255);
            ImU32 textLabelColor = IM_COL32(50, 50, 50, 255);
            ImU32 ridgeFillColor = IM_COL32(25, 25, 30, 200);

            // Draw 3D-Box and grid (floor and walls. MATPLOTLIB style) 
            // Floor grid (Constant Z = 0, which is -1.0 V)
            for(float f = 0.0f; f <= 1.0; f += 0.25f)
            {
                drawList->AddLine(projection(f, 0.0f, 0.0f), projection(f, 1.0f, 0.0f), gridColor, 1.0f);
            }

            for(float t = 0.0f; t <= 1.01f; t += 0.25f)
            {
                drawList->AddLine(projection(0.0f, t, 0.0f), projection(1.0f, t, 0.0f), gridColor, 1.0f);
            }

            // Back walls grid (frequency wall at Time = 1.0) and (Time wall at frequency = 1.0)
            for(float z = 0.0f; z <= 1.01f; z += 0.25f)
            {
                drawList->AddLine(projection(0.0f, 1.0f, z), projection(1.0f, 1.0f, z), gridColor, 1.0f);
            }

            for(float f = 0.0f; f <= 1.01f; f += 0.25f)
            {
                drawList->AddLine(projection(f, 1.0f, 0.0f), projection(f, 1.0f, 1.0f), gridColor, 1.0f);
            }

            for(float t = 0.0f; t <= 1.0f; t += 0.25f)
            {
                drawList->AddLine(projection(1.0f, t, 0.0f), projection(1.0f, t, 1.0f), gridColor, 1.0f);
            }
            
            // Draw the outer outline axes (the posts for the box). (fx = 1, ty = 0): Time (right), Frequency (left) and Magnitude (up) 
            drawList->AddLine(projection(0.0f, 0.0f, 0.0f), projection(0.0f, 0.0f, 0.0f), axisLineColor, 1.5f);     // Front left
            drawList->AddLine(projection(0.0f, 0.0f, 0.0f), projection(0.0f, 1.0f, 0.0f), axisLineColor, 1.5f);     // Front right
            drawList->AddLine(projection(1.0f, 1.0f, 1.0f), projection(1.0f, 1.0f, 1.0f), axisLineColor, 1.5f);     // Z axis main post (far right)

            // Draw axis-ticks and text labels
            char labelBuffer[32];
            
            // X-axis: Frequency (Hz) -> Goes from 200 to 1000 Hz along the leftside 
            for(float f = 0.0f; f <= 1.01f; f += 0.25f)
            {
                float frequencyHz = 200.0f + f * 800.0f;
                snprintf(labelBuffer, sizeof(labelBuffer), "%.0f", frequencyHz);
                ImVec2 tickPosition = projection(f, 0.0f, 0.0f);

                // Draw a small tick line out from the box
                drawList->AddLine(tickPosition, ImVec2(tickPosition.x - 5, tickPosition.y + 2), axisLineColor, 1.0f);
                drawList->AddText(ImVec2(tickPosition.x - 28, tickPosition.y + 4), textLabelColor, labelBuffer);
            }

            // Axis name Frequency
            ImVec2 frequencyLabelPosition = projection(0.5f, -0.08f, 0.0f);
            drawList->AddText(frequencyLabelPosition, textLabelColor, "frequency (Hz)");

            // Y-axis: Time (ms) -> Goes from 0.0 to 20.0 ms along the right side
            for(float t = 0.0f; t <= 1.01f; t += 0.25f)
            {
                float timeMs = t * 20.0f;
                snprintf(labelBuffer, sizeof(labelBuffer), "%.1f", timeMs);
                ImVec2 tickPosition = projection(0.0f, t, 0.0f);
                drawList->AddLine(tickPosition, ImVec2(tickPosition.x + 5, tickPosition.y + 2), axisLineColor, 1.0f);
                drawList->AddText(ImVec2(tickPosition.x + 8, tickPosition.y + 2), textLabelColor, labelBuffer);
            }

            // Axis name Time  
            ImVec2 timeLabelPosition = projection(-0.08f, 0.5f, 0.0f);
            drawList->AddText(timeLabelPosition, textLabelColor, "time (ms)");

            // Z-axis: Amplitude -> goes from -1.00 to 1.00 vertically at the farthest corner
            for(float z = 0.0f; z <= 1.01f; z += 0.25f)
            {
                float amplitudeValue = -1.0f + z * 2.0f;
                snprintf(labelBuffer, sizeof(labelBuffer), "%.2f", amplitudeValue);
                ImVec2 tickPosition = projection(1.0f, 1.0f, z);
                drawList->AddLine(tickPosition, ImVec2(tickPosition.x + 6, tickPosition.y), axisLineColor, 1.0f);
                drawList->AddText(ImVec2(tickPosition.x + 10, tickPosition.y - 6), textLabelColor, labelBuffer);
            } 

            // Axis name Amplitude
            ImVec2 amplitudeLabelPosition = projection(1.0f, 1.0f, 1.08f);
            drawList->AddText(ImVec2(amplitudeLabelPosition.x + 15, amplitudeLabelPosition.y - 15), textLabelColor, "Amplitude");
            */

            /*
            // Draw text with its right edge at the anchor point (used for labels on the left side and at the right border)
            auto addTextRightAligned = [&](ImVec2 _anchor, const char* _text)
            {
                ImVec2 textSize = ImGui::CalcTextSize(_text);
                drawList->AddText(ImVec2(_anchor.x - textSize.x, _anchor.y), axisColor, _text);
            };

            addTextRightAligned(projection(-0.08f, 0, 0), "Frequency (MHz)");          // Beyond the left corner
            drawList->AddText(projection(1, 1.18f, 0), axisColor, "Time (History)");    // Beyond the right corner
            drawList->AddText(projection(1, 0, 1.08f), axisColor, "Magnitude (dB)");    // Above the back corner
            */

            // Draw the static axes in the back corner (fx = 1, ty = 0): Time (right), Frequency (left) and Magnitude (up)
            ImU32 axisColor = IM_COL32(180, 180, 190, 100);                             // Weak alfa/opacity in order to let the Aurora pop up
            drawList->AddLine(projection(1, 0, 0), projection(1, 1, 0), axisColor);     // Time axis (back-right edge)
            drawList->AddLine(projection(1, 0, 0), projection(0, 0, 0), axisColor);     // Frequency axis (back-left edge)
            drawList->AddLine(projection(1, 0, 0), projection(1, 0, 1), axisColor);     // Magnitude axis (up)

            // The signals data / ridge lines (waterfall matrix in 3D)
            // Render layer 1: Ridge lines drawn back (oldest) to front (newest). Each segment is first filled with the background color so it hides the ridges behind it.
            // (The static topographic bottom)
            ImU32 fillColor = IM_COL32(25, 25, 30, 200);
            const int rowStep = 4;                  // Draw every 4th history row (25 ridge lines)
            const int binStep = 8;                  // Draw every 8th frequency bin (256 points per ridge line)
            bool newestInFront = sinYaw > 0.0f;     // Which end of the time axis faces the viewer
            int rowCount = (waterfallRows - 1) / rowStep + 1;

            //const float magnitudeMinDb = -20.0f;    // Floor of the Z-axis (dB)
            //const float magnitudeMaxDb = 60.0f;     // Top of the Z

            auto normalizeDb = [&](float _dB)
            {
                return std::clamp((_dB - magnitudeMinDb) / (magnitudeMaxDb - magnitudeMinDb), 0.0f, 1.0f);
            };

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

                    // Fill the surface under the line to hide the ridges behind it (the topographic surface)
                    //drawList->AddQuadFilled(top0, top1, projection(fx1, ty, 0.0f), projection(fx0, ty, 0.0f), ridgeFillColor);

                    // Color the line by magnitude with the same colormap as the waterfall heatmap 
                    ImU32 lineColor = ImGui::GetColorU32(ImPlot::SampleColormap(0.4f * (mz0 + mz1)));
                    drawList->AddLine(top0, top1, lineColor, 1.0f);
                }
            }

            // --------------------------------------
            // Render layer 2: Apply the digital Aurora particle cloud!
            // --------------------------------------
            for(const auto& particle : auroraCloud)
            {
                // Project the particles 3D position (Time, Frequency, Effect) to the screen
                ImVec2 screenPosition = projection(particle.frequencyNormalised, particle.timeNormalised, particle.magnitudeNormalised);
                // Convert the particle colors to the ImGui-colorformat (RGBA)
                ImU32 particleColor = IM_COL32(static_cast<int>(particle.r * 255), static_cast<int>(particle.g * 255), static_cast<int>(particle.b * 255), static_cast<int>(particle.a * 255));

                // Draw the particles like hovering sandparticles (circle with 2 pixels radie)
                drawList->AddCircleFilled(screenPosition, 2.0f, particleColor, 4);
                // Optional: Add a soft glowing "Aurora line" straight down towards the floor for deepth effect
                ImVec2 groundPosition = projection(particle.frequencyNormalised, particle.timeNormalised, 0.0f);
                drawList->AddLine(screenPosition, groundPosition, IM_COL32(static_cast<int>(particle.r * 255), static_cast<int>(particle.g * 255), static_cast<int>(particle.b * 255), static_cast<int>(particle.a * 35)), 1.0f);
            }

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
        ImGui::EndChild();  // Close/end the window. The matching EndChild now sits inside the view3D window 
        ImGui::End(); // Close/end the window

        // --------------------------------------
        // SWAP BUFFERS AND RENDER WITH THE GPU
        // --------------------------------------
        ImGui::Render();
        int displayWidth;
        int displayHeight;
        glfwGetFramebufferSize(window, &displayWidth, &displayHeight);
        glViewport(0, 0, displayWidth, displayHeight);
        glClearColor(0.08f, 0.08f, 0.1f, 1.0f); // Dark space grey background
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);
    }

    // --------------------------------------
    // MEMORY MANAGEMENT & CLEANUP 
    // --------------------------------------
    fftw_destroy_plan(plan);
    
    Rml::Shutdown();                    // before ImGui shutdown and glfwTerminate 
    ImGui_ImplOpenGL3_Shutdown();       // Shut down the renderer backend (releases its GPU resources)
    ImGui_ImplGlfw_Shutdown();          // Shut down the platform backend (removes its GLFW callbacks)
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    std::cout << "--- SYSTEM STATUS: clean shutdown complete ---" << std::endl;

    return 0;
}

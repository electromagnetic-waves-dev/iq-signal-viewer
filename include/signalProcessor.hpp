// Logic for FFTW3, windowing and damping
#pragma once 

#include <complex>
#include <fstream>
#include <memory>
#include <string>
#include <vector>
#include <fftw3.h> // brew install fftw. Installed package via vcpkg. Include the FFTW library for fast Fourier transforms. 

/**
 * @brief all the math and physics, read in file (live.iq) and FFT logic with windowing and damping
 * 
 */
class SignalProcessor
{
public: 
    /**
     * @brief 
     * 
     * PREALLOCATE MEMORY 
     * 
     * @param _fastFourierTransformSize = 1024  // Size of the FFT
     * @param _sampleRate = 1e6                 // 1 MHz from PySDR-scenario 
     * @param _frequencyOffset = 0.2e6          // 200 kHz frequency offset (Carrier) 
     * @param _waterfallRows = 100              // Number of FFT rows kept in history (time evolution)
     * 
     * @usage
     * 
     */
    SignalProcessor(int _fastFourierTransformSize = 1024, 
        double _sampleRate = 1e6, 
        double _frequencyOffset = 0.2e6, 
        int _waterfallRows = 100);
    ~SignalProcessor();

    // Prevent accidental copying of large memory buffers and FFTW plans
    // Own an fftw_plan and open file -> no copies (a copy would destroy the plan twice)
    SignalProcessor(const SignalProcessor&) = delete;
    SignalProcessor& operator=(const SignalProcessor&) = delete;

    // Main function that runs one block per frame (60 FPS)
    // One block per frame: read (or simulate) I/Q --> window --> FFT --> dB + FFT shift --> roll waterfall
    void processNextBlock(const std::string& _iqFilePath = "data/live.iq");

    // Getters: gives/provides the GUI with direct read access to pre-calculated buffers (no copying)
    // Read-only access for the GUI / Aurora
    const std::complex<double>* getTimeDomainRawSignal() const { return timeDomainRawSignal.get(); }
    const std::vector<float>& getTimeAxis() const { return timeAxis; }
    const std::vector<float>& getFrequencyAxis() const { return frequencyAxis; }
    const std::vector<float>& getGuiTimeInPhase() const { return guiTimeInPhase; }
    const std::vector<float>& getGuiFrequencyMagnitude() const { return guiFrequencyMagnitude; }
    const std::vector<float>& getWaterfallPlotMatrix() const { return waterfallPlotMatrix; } 

private:
    bool readNextLiveBlock(const std::string& _filename);
    void generateSimulatedSignal();
    void copyInPhaseToGui();
    void applyWindow();
    void computeMagnitudeSpectrum();
    void rollWaterfall();

    // --------------------------------------
    // SYSTEM CONFIGURATION and PREALLOCATE MEMORY 
    // --------------------------------------
    const int fastFourierTransformSize;
    const double sampleRate;
    const double frequencyOffset = 0.2e6;
    const int waterfallRows;

    // Live file state for live.iq (thses were the static locals in readNextLiveBlock)
    std::ifstream iqFile;
    std::string currentFileName;

    // Smart pointers for unique ownership of preallocated memorybuffers
    // Preallocated C++ and FFTW3 memorybuffers (no heap fragmentation in the loop)
    std::unique_ptr<std::complex<double>[]> timeDomainRawSignal;
    std::unique_ptr<std::complex<double>[]> windowedSignal;
    
    // Fast Fourier Transform West - FFTW specifics for preallocated buffers (input and output. Requires fftw_complex) 
    std::unique_ptr<fftw_complex[]> inputBufferFFTW;
    std::unique_ptr<fftw_complex[]> outputBufferFFTW;

    // Create an execution plan for Fastest Fourier Transform in the West (FFTW library). Do once outside the loop for efficiency.
    fftw_plan plan;

    // Ready-made buffers for GUI rendering
    // GUI data (ImPlot read these directly). Preallocate coordinate axis for the ImPlot()-graphs (1D vector for X-axis) 
    std::vector<float> timeAxis;
    std::vector<float> frequencyAxis;
    // Preallocate signal vector (floats) for ImPlot can read directly into 60 FPS 
    std::vector<float> guiTimeInPhase;
    std::vector<float> guiFrequencyMagnitude; // in dB
    // Matrix for the Top view (Waterfall plot / I/Q constellation / Spectrogram Matrix) - Preallocate memory with silent noise (-100 dB) for the first frame to avoid visual artifacts in the GUI
    std::vector<float> waterfallPlotMatrix; 

    // Condition for anomaly detection (Envelope detector)
    /*float envelopeBaselineDb = 0.0f;
    bool envelopeBaselineReady = false;
    float noiseFloorDb = -100.0f;
    float eventLevel = 0.0f;*/
};
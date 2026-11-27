#include "signalProcessor.hpp"

#define _USE_MATH_DEFINES       // Enable the definition of mathematical constants (like M_PI) in cmath
#include <cmath>
#include <cstdlib>              // rand(), RAND_MAX
#include <algorithm>            // std::copy, std::copy_backward 

// Definition of Pi 
//const double PI = 3.14159265358979323846;
static const double PI = M_PI;

SignalProcessor::SignalProcessor(int _fastFourierTransformSize /*= 1024*/, 
    double _sampleRate /*= 1e6*/, 
    double _frequencyOffset /*= 0.2e6*/, 
    int _waterfallRows /*= 100*/) : fastFourierTransformSize(_fastFourierTransformSize),
    sampleRate(_sampleRate),
    frequencyOffset(_frequencyOffset),
    waterfallRows(_waterfallRows)
    /*timeDomainRawSignal(std::make_unique<std::complex<double>[]>(_fastFourierTransformSize)),
    windowedSignal(std::make_unique<std::complex<double>[]>(_fastFourierTransformSize)),
    inputBufferFFTW(std::make_unique<fftw_complex[]>(_fastFourierTransformSize)),
    outputBufferFFTW(std::make_unique<fftw_complex[]>(_fastFourierTransformSize)),
    timeAxis(_fastFourierTransformSize),
    frequencyAxis(_fastFourierTransformSize),
    guiTimeInPhase(_fastFourierTransformSize),
    guiFrequencyMagnitude(_fastFourierTransformSize),
    waterfallPlotMatrix(_waterfallRows * _fastFourierTransformSize, -100.0f)        // silent noise (-100 dB) for the first frame
    */
{
    // 1. Pre-allocate memory once at startup
    timeDomainRawSignal = std::make_unique<std::complex<double>[]>(_fastFourierTransformSize);  // Preallocate memory for time-domain raw signal
    windowedSignal = std::make_unique<std::complex<double>[]>(_fastFourierTransformSize);       // Preallocate memory for windowed signal
    inputBufferFFTW = std::make_unique<fftw_complex[]>(_fastFourierTransformSize);              // Preallocate memory for FFTW input buffer
    outputBufferFFTW = std::make_unique<fftw_complex[]>(_fastFourierTransformSize);             // Preallocate memory for FFTW output buffer

    // Create the FFT execution plan once, after the buffers exist
    plan = fftw_plan_dft_1d(fastFourierTransformSize, inputBufferFFTW.get(), outputBufferFFTW.get(), FFTW_FORWARD, FFTW_MEASURE);

    timeAxis.resize(_fastFourierTransformSize);
    frequencyAxis.resize(_fastFourierTransformSize);
    guiTimeInPhase.resize(_fastFourierTransformSize);
    guiFrequencyMagnitude.resize(_fastFourierTransformSize);
    waterfallPlotMatrix.resize(_waterfallRows * _fastFourierTransformSize, -100.0f);        // silent noise (-100 dB) for the first frame

    // Calculate the fixed x-axis time and frequency once  
    for(int n = 0; n < fastFourierTransformSize; n++)
    {
        timeAxis[n] = (n / sampleRate) * 1e6;   // microseconds (us)
        frequencyAxis[n] = ((sampleRate / -2.0f) + (n * (sampleRate / fastFourierTransformSize))) / 1e6;    // MHz
    }
}

SignalProcessor::~SignalProcessor()
{
    // Automatically cleans up FFTW resources when the object is destroyed 
    if(plan)
    {
        fftw_destroy_plan(plan);
    }
}

//void SignalProcessor::processNextBlock(const std::string& _iqFilePath = "data/live.iq")
void SignalProcessor::processNextBlock(const std::string& _iqFilePath)
{
    // New block of live I/Q data from the file (simulated real-time data acqusition)
    bool dataLoaded = readNextLiveBlock(_iqFilePath);

    // Fall back if the file is missing or corruped: run the simulated signal generator so the system never crashes
    if(!dataLoaded)
    {
        generateSimulatedSignal();
    }

    copyInPhaseToGui();
    applyWindow();                  // 1
    fftw_execute(plan);             // 2. Execute lightning-fast FFT (run machine code directly on the CPU) to transform the windowed time-domain signal into the frequency domain. Perform FFT using the precompted plan
    computeMagnitudeSpectrum();     // 3. 
    rollWaterfall();                // 4. 
}

bool SignalProcessor::readNextLiveBlock(const std::string& _filename)
{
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
    std::vector<float> rawBlock(fastFourierTransformSize * 2);
    iqFile.read(reinterpret_cast<char*>(rawBlock.data()), fastFourierTransformSize * 2 * sizeof(float));

    // Check if: End of file reached --> rewind to beginning for continuous playback
    if(iqFile.gcount() < static_cast<std::streamsize>(fastFourierTransformSize * 2 * sizeof(float)))
    {
        iqFile.clear();
        iqFile.seekg(0, std::ios::beg);     // Loop back to the beginning 
        iqFile.read(reinterpret_cast<char*>(rawBlock.data()), fastFourierTransformSize * 2 * sizeof(float));
    }

    // Transfer the raw float pairs straight into the preallocated complex software buffer (I/Q data). The I component is the real part, and the Q component is the imaginary part.
    for(int n = 0; n < fastFourierTransformSize; n++)
    {
        double inPhaseComponent = static_cast<double>(rawBlock[2 * n]);
        double quadratureComponent = static_cast<double>(rawBlock[2 * n + 1]);

        //Buffer
        timeDomainRawSignal[n] = std::complex<double>(inPhaseComponent, quadratureComponent);
    }

    return true;    // Successfully read a block of I/Q data into the buffer
}

void SignalProcessor::generateSimulatedSignal()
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
    }
}

void SignalProcessor::copyInPhaseToGui()
{
    // Copy the In-phase component (I) directly to the GUI vector for the Front view (Time-domain) visualization
    for(int n = 0; n < fastFourierTransformSize; ++n)
    {
        guiTimeInPhase[n] = static_cast<float>(timeDomainRawSignal[n].real());
    }
}

void SignalProcessor::applyWindow()
{
    // --------------------------------------
    // 2D-DIMENTION: SIGNAL-PROCESSING (windowing) / SIMPLYFED COMPLEXITY (the linear dataflow)
    // --------------------------------------
    // 1. Apply a Hamming window to the time-domain (to reduce spectral leakage)
    for(int n = 0; n < fastFourierTransformSize; ++n)
    {
        double hammingWindow = 0.54 - 0.46*std::cos(2*PI * n/(fastFourierTransformSize - 1));
        windowedSignal[n] = timeDomainRawSignal[n] * hammingWindow;

        // Copy the windowed signal to the FFTW input buffer (for FFT computation)
        inputBufferFFTW[n][0] = windowedSignal[n].real(); // I-component (real part)
        inputBufferFFTW[n][1] = windowedSignal[n].imag(); // Q-component (imaginary part)
    }
}

void SignalProcessor::computeMagnitudeSpectrum()
{
    // 3. Calculate the magnitude (dB) and perform a FFT shift (DC in the middle, DC component to the center of the spectrum)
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
}

void SignalProcessor::rollWaterfall()
{
    // 4. Roll the waterfall matrix one row down (time evolution) and write the newest spectrum into row 0
    std::copy_backward(waterfallPlotMatrix.begin(), waterfallPlotMatrix.end() - fastFourierTransformSize, waterfallPlotMatrix.end());
    std::copy(guiFrequencyMagnitude.begin(), guiFrequencyMagnitude.end(), waterfallPlotMatrix.begin());
}
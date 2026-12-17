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

    rawFileBlock.resize(_fastFourierTransformSize * 2);                                     // Preallocate memory for raw I/Q per sample
    timeAxis.resize(_fastFourierTransformSize);
    frequencyAxis.resize(_fastFourierTransformSize);
    guiTimeInPhase.resize(_fastFourierTransformSize);
    guiFrequencyMagnitude.resize(_fastFourierTransformSize);
    powerSum.resize(_fastFourierTransformSize);
    powerMax.resize(_fastFourierTransformSize);
    guiFrequencyPeak.resize(_fastFourierTransformSize); 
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

void SignalProcessor::processNextBlock(bool _useSimulation, const std::string& _iqFilePath /*= "data/live.iq"*/, double _elapsedSeconds /*= 0.0*/)
{
    std::fill(powerSum.begin(), powerSum.end(), 0.0);
    std::fill(powerMax.begin(), powerMax.end(), 0.0);
    int blockCount = 0;

    if(!_useSimulation && openLiveFile(_iqFilePath))
    {
        // All samples that "arrive" since the last frame, as whole FFT blocks (at least one). 
        // _elapsedSeconds <= 0 --> advance exactly one block (fastFourierTransformSize samples) for the next frame. (Used by the unit tests to simulate a fixed frame rate.)
        const double advance = (_elapsedSeconds > 0.0) ? sampleRate * _elapsedSeconds : static_cast<double>(fastFourierTransformSize);
        const int blocksToRead = std::max(1, static_cast<int>(advance / fastFourierTransformSize));
        
        const std::streamoff start = static_cast<std::streamoff>(playbackPosition);
        for(int b = 0; b < blocksToRead; b++)
        {
            if(!readBlockAt(start + static_cast<std::streamoff>(b) * fastFourierTransformSize))
            {
                break;
            }
            transformAndAccumulate();
            ++blockCount;
        }

        playbackPosition = std::fmod(playbackPosition + advance, static_cast<double>(fileSampleCount));
    }

    // Simulation selected --> don't touch the file att all.
    // Or File selected --> read the next block; if the file is missing or corrupted, fall back to simulation (one simulation block) so the system never craches 
    // Fall back if the file is missing or corruped: run the simulated signal generator so the system never crashes
    if(blockCount == 0)
    {
        generateSimulatedSignal();
        transformAndAccumulate();
        blockCount = 1;
    }

    copyInPhaseToGui();             // time view + helix: the LAST (newest) block of this frame
    finishSpectrum(blockCount);     // average --> guiFrequencyMagnitude, max --> guiFrequencyPeak 
    rollWaterfall();                // waterfall row = peak, so no short pulse disappears
    blocksInLastFrame = blockCount;
}

bool SignalProcessor::openLiveFile(const std::string& _filename)
{
    constexpr std::streamoff bytesPerSample = 2 * sizeof(float);        // I + Q, float32 each (a sample is 2 * 4 bytes = 8 bytes)
    // If the file is not open or we have switched file --> Open it binary
    // Open (or switch) file: measure its length once and start from the beginning. The file is assumed to be a continuous stream of I/Q samples (float32 pairs).
    if(!iqFile.is_open() || currentFileName != _filename)
    {
        iqFile.close();
        iqFile.open(_filename, std::ios::binary);
        currentFileName = _filename;
        playbackPosition = 0.0;     // Reset the playback position to the beginning of the file
        fileSampleCount = 0;        // Reset the sample count to zero

        if(iqFile)
        {
            iqFile.seekg(0, std::ios::end);
            fileSampleCount = static_cast<std::streamoff>(iqFile.tellg()) / bytesPerSample;
        }
    }

    return iqFile && fileSampleCount >= fastFourierTransformSize;
}

bool SignalProcessor::readBlockAt(std::streamoff _start)
{
    constexpr std::streamoff bytesPerSample = 2 * sizeof(float);

    // Wrap around the file; a block that would run past the end starts over at 0 (countinuous playback)
    _start %= fileSampleCount;
    if(_start + fastFourierTransformSize > fileSampleCount)
    {
        _start = 0;                 // Loop back to the beginning of the file
    }

    // We read the I/Q data in blocks of 32-bites (4 bytes) float, which is industry standard for SDR (Software Defined Radio) applications. 
    // Each I/Q sample consists of two 32-bit floats: one for the in-phase (I) component and one for the quadrature (Q) component.
    iqFile.seekg(_start * bytesPerSample, std::ios::beg);
    iqFile.read(reinterpret_cast<char*>(rawFileBlock.data()), fastFourierTransformSize * bytesPerSample);

    // Check if: End of file reached --> rewind to beginning for continuous playback
    if(iqFile.gcount() < static_cast<std::streamsize>(fastFourierTransformSize * bytesPerSample))
    {
        iqFile.clear();

        return false; 
    }

    // Transfer the raw float pairs straight into the preallocated complex software buffer (I/Q data). The I component is the real part, and the Q component is the imaginary part.
    for(int n = 0; n < fastFourierTransformSize; n++)
    {
        double inPhaseComponent = static_cast<double>(rawFileBlock[2 * n]);
        double quadratureComponent = static_cast<double>(rawFileBlock[2 * n + 1]);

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

void SignalProcessor::transformAndAccumulate()
{
    applyWindow();              // 1
    fftw_execute(plan);         // 2

    // 3. Perform a FFT shift (DC in the middle, DC component to the center of the spectrum)
    for(int n = 0; n < fastFourierTransformSize; ++n)
    {
        // Find the correct shifted index: (n + fastFourierTransformSize/2) % fastFourierTransformSize
        const int shiftedIndex = (n + fastFourierTransformSize / 2) % fastFourierTransformSize;         // FFT shift: DC in the center
        
        double realPart = outputBufferFFTW[shiftedIndex][0];
        double imaginaryPart = outputBufferFFTW[shiftedIndex][1];

        const double power = realPart * realPart + imaginaryPart * imaginaryPart;           // |X|^2, linear 

        powerSum[n] += power;                           // average: add LINEAR power, never dB
        powerMax[n] = std::max(powerMax[n], power);     // peak hold
    }
}

void SignalProcessor::finishSpectrum(int _blockCount)
{
    for(int n = 0; n < fastFourierTransformSize; ++n)
    {
        // Transform to logarithmic scale (dB view)
        // Save the result directly in our GUI vector for the LEFT view 
        guiFrequencyMagnitude[n] = static_cast<float>(10.0 * std::log10(powerSum[n] / _blockCount + 1e-12)); // 1e-12 protects against log(0)
        guiFrequencyPeak[n] = static_cast<float>(10.0 * std::log10(powerMax[n] + 1e-12));
    }
}

void SignalProcessor::rollWaterfall()
{
    // 4. Roll the waterfall matrix one row down (time evolution) and write the newest spectrum into row 0
    std::copy_backward(waterfallPlotMatrix.begin(), waterfallPlotMatrix.end() - fastFourierTransformSize, waterfallPlotMatrix.end());
    std::copy(guiFrequencyPeak.begin(), guiFrequencyPeak.end(), waterfallPlotMatrix.begin());       // Peak, so short pulses stay visible
}
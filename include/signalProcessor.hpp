// Logic for FFTW3, windowing and damping
#pragma once 

#include <complex>
#include <fstream>
#include <memory>
#include <string>
#include <vector>
#include <fftw3.h> // brew install fftw. Installed package via vcpkg. Include the FFTW library for fast Fourier transforms. 

/**
 * @brief Turns I/Q samples (live.iq or simulated) into GUI-ready data: a time view, an averaged
 *        spectrum, a peak-hold spectrum and a waterfall, played back in real time.
 * 
 * @details
 * Every frame, processNextBlock() processes all whole blocks of N = fastFourierTransformSize samples
 * that arrived since the last frame (sampleRate × elapsed time, at least one block):
 *   1. Acquire   Read consecutive, non-overlapping blocks of N interleaved float32 I/Q pairs from the
 *                binary file (rewinds at EOF). If the file is missing or unreadable, generate one simulated
 *                block instead: a complex carrier e^(j*2*PI*f*t) at frequencyOffset plus uniform noise (PySDR scenario).
 *   2. Window    Hamming window per block, w[n] = 0.54 - 0.46*cos(2*PI*n/(N-1)), to reduce spectral leakage.
 *   3. FFT       Forward complex FFT per block with a precomputed FFTW plan (FFTW_MEASURE),
 *                FFT shift so DC (0 Hz) sits in the center bin N/2.
 *   4. Spectrum  Linear power |X|^2 per bin, averaged over the frame's blocks (Bartlett/Welch, 0 % overlap)
 *                and max-held for the peak spectrum; both converted once to dB: 10*log10(P + 1e-12).
 *   5. Waterfall Roll the history matrix one row down and write the peak spectrum into row 0
 *                (peak, so short pulses between frames stay visible).
 * The time view (guiTimeInPhase) always shows the last, newest block of the frame.
 * 
 * Axes: timeAxis in microseconds (us), frequencyAxis in MHz from -sampleRate/2 to +sampleRate/2 - sampleRate/N.
 * dB values are relative (unnormalized), not calibrated dBm.
 * 
 * @note  All buffers and the FFTW plan are preallocated once in the constructor (no allocations in the render loop).
 *        Getters return read-only references/pointers (no copying) that stay valid for the object's lifetime.
 * @note  Non-copyable: it owns an fftw_plan and an open std::ifstream (a copy would destroy the plan twice).
 * @note  Not thread-safe: call processNextBlock() and the getters from the same (render) thread.
 * 
 * @par Usage
 * @code
 * SignalProcessor processor(1024, 1e6, 0.2e6, 100);
 * 
 * // Once per frame: real-time playback, all blocks of the last ~16.7 ms (16 blocks at 1 MHz / 60 FPS)
 * processor.processNextBlock(false, "data/live.iq", ImGui::GetIO().DeltaTime);
 * 
 * const std::vector<float>& freqMHz   = processor.getFrequencyAxis();
 * const std::vector<float>& averageDb = processor.getGuiFrequencyMagnitude();   // averaged spectrum
 * const std::vector<float>& peakDb    = processor.getGuiFrequencyPeak();        // peak hold of this frame
 * const std::vector<float>& waterfall = processor.getWaterfallPlotMatrix();     // 100 rows x 1024 columns, row 0 = newest peak
 * @endcode
 * 
 * @see processNextBlock()
 */
class SignalProcessor
{
public:     
    /**
     * @brief Construct a new Signal Processor object
     *        PREALLOCATE MEMORY 
     * 
     * @param _fastFourierTransformSize = 1024      Size of the FFT
     * @param _sampleRate = 1e6                     1 MHz from PySDR-scenario 
     * @param _frequencyOffset = 0.2e6              200 kHz frequency offset (Carrier) 
     * @param _waterfallRows = 100                  Number of FFT rows kept in history (time evolution)
     * 
     * @throws std::bad_alloc               If preallocating the time-domain, windowed, FFTW or GUI buffers fails (out of memory)
     * @throws std::bad_array_new_length    If _fastFourierTransformSize is negative (std::make_unique<T[]>)
     * @throws std::length_error            If _waterfallRows * _fastFourierTransformSize is negative or exceeds vector::max_size()
     * @note   The arguments are not validated. Pass _fastFourierTransformSize > 0, _sampleRate > 0 and _waterfallRows > 0.
     *         fftw_plan_dft_1d() does not throw. If it fails, plan is nullptr.
     *         The constructor can be slow: it uses FFTW_MEASURE, which times several FFT algorithms to pick the fastest.
     *         fftw_plan_dft_1d is a C function, so it never throws. When it fails, it returns NULL. 
     *         The destructor already checks if(plan), but processNextBlock would still run with a null plan. 
     * 
     * @par Usage 
     * @code 
     * // Default PySDR scenario: 1024-point FFT, 1 MHz sample rate, 200 kHz carrier, 100 waterfall rows
     * SignalProcessor processor;
     * 
     * // Custom configuration (as in the unit tests)
     * SignalProcessor processor(1024, 1e6, 0.2e6, 4);
     * 
     * // Once per frame (60 FPS)
     * processor.processNextBlock(true);                    // simulated signal
     * processor.processNextBlock(false, "data/live.iq");   // live I/Q from file
     * 
     * // Read-only access for the GUI (no copies)
     * const std::vector<float>& spectrum = processor.getGuiFrequencyMagnitude();
     * @endcode
     * 
     */
    SignalProcessor(int _fastFourierTransformSize = 1024, 
        double _sampleRate = 1e6, 
        double _frequencyOffset = 0.2e6, 
        int _waterfallRows = 100);

    /**
     * @brief Destructor - Destroy the Signal Processor object
     *        Releases the FFTW plan; all other resources are released automatically (RAII).
     * 
     * @details Cleanup order:
     *   1. Destructor body: fftw_destroy_plan(plan), only if the plan was created (plan != nullptr).
     *   2. Members, in reverse declaration order (automatic):
     *      - std::vector GUI buffers (waterfall, spectrum, time/frequency axes) free their memory.
     *      - std::unique_ptr buffers (FFTW input/output, windowed and raw time-domain signal) delete[] their arrays.
     *      - std::ifstream iqFile closes live.iq if it is open.
     * 
     * @throws None. The destructor is implicitly noexcept.
     * @warning Any pointer or reference returned by the getters (e.g. getWaterfallPlotMatrix())
     *          dangles after destruction. Do not keep them beyond the object's lifetime.
     * 
     */
    ~SignalProcessor();

    // Prevent accidental copying of large memory buffers and FFTW plans
    // Own an fftw_plan and open file -> no copies (a copy would destroy the plan twice)
    SignalProcessor(const SignalProcessor&) = delete;
    SignalProcessor& operator=(const SignalProcessor&) = delete;

    /**
     * @brief Process one GUI frame: every whole FFT block that arrived since the last call is
     *        averaged into the spectrum (Bartlett/Welch, 0 % overlap) and max-held into the peak spectrum.
     * 
     * @details Pipeline per frame:
     *   1. Acquire   File mode: blocksToRead = max(1, floor(sampleRate × _elapsedSeconds / N)) consecutive,
     *                non-overlapping blocks of N = fastFourierTransformSize samples, starting at the playback position.
     *                Simulation mode (or a missing/unreadable file): exactly one simulated block.
     *   2. Per block Hamming window --> FFT --> FFT shift --> add linear power |X|^2 to the sum and the per-bin max.
     *   3. Spectrum  Average power (sum / blocks) --> guiFrequencyMagnitude (dB),
     *                max power --> guiFrequencyPeak (dB). Averaging is done on linear power, never on dB.
     *   4. Time view guiTimeInPhase holds the LAST (newest) block of the frame.
     *   5. Waterfall Roll one row down and write the PEAK spectrum into row 0, so short pulses stay visible.
     * 
     * @param _useSimulation    true  = generate one simulated carrier block (the file is never touched)
     *                          false = read interleaved float32 I/Q from _iqFilePath at the current playback position
     * @param _iqFilePath       Path to the binary I/Q file (default "data/live.iq"). Only used when _useSimulation is false.
     *                          Opening a different file restarts playback at sample 0. At end of file it rewinds (continuous playback).
     * @param _elapsedSeconds   Real time in seconds since the last call (e.g. ImGui::GetIO().DeltaTime).
     *                          Advances the playback position by sampleRate × _elapsedSeconds samples, so the file plays
     *                          in real time regardless of frame rate. Example: 1 MHz at 60 FPS ≈ 16 667 samples
     *                          = 16 whole 1024-blocks processed, the remaining 283 samples are skipped.
     *                          <= 0 (default) = advance and process exactly one block (used by the unit tests).
     *                          Ignored when _useSimulation is true.
     * 
     * @throws std::bad_alloc   Only if the file name copy cannot be allocated (when the file changes).
     *                          File errors do not throw: if no block could be read, one simulated block is used instead,
     *                          so the render loop never crashes.
     * @pre    The FFTW plan was created successfully in the constructor (plan != nullptr).
     * @post   getGuiTimeInPhase() (newest block), getGuiFrequencyMagnitude() (average), getGuiFrequencyPeak() (max),
     *         getWaterfallPlotMatrix() (row 0 = peak) and getBlocksInLastFrame() describe this frame.
     * 
     * @par Usage
     * @code 
     * SignalProcessor processor;   // 1024-point FFT, 1 MHz, 200 kHz carrier, 100 waterfall rows
     * 
     * // Inside the render loop (once per frame, after ImGui::NewFrame())
     * while(running)
     * {
     *     const double frameSeconds = std::min(ImGui::GetIO().DeltaTime, 0.1f);   // cap: no jump after a window drag
     *     processor.processNextBlock(useSimulation, ASSET_DIR "/data/live.iq", frameSeconds);
     * 
     *     const std::vector<float>& average = processor.getGuiFrequencyMagnitude();  // dB, FFT-shifted
     *     const std::vector<float>& peak    = processor.getGuiFrequencyPeak();       // dB, max-hold of this frame
     *     const std::vector<float>& waterfall = processor.getWaterfallPlotMatrix();  // rows x FFT size
     *     // ... plot with ImPlot ...
     * }
     * 
     * // Unit test: step exactly one block per call (no real time)
     * processor.processNextBlock(false, path);
     * 
     * // Unit test: 0.5 s at 1 kHz with N = 64 --> 500 samples --> 7 whole blocks
     * processor.processNextBlock(false, path, 0.5);
     * @endcode
     * 
     * @see transformAndAccumulate(), finishSpectrum(), rollWaterfall()
     */
    void processNextBlock(bool _useSimulation, const std::string& _iqFilePath = "data/live.iq", double _elapsedSeconds = 0.0);
    
    /**
     * @name Getters (read-only access for the GUI)
     * Direct references to the preallocated buffers, no copying.
     * Contents are updated by processNextBlock(). References stay valid for the object's lifetime.
     */
    ///@{
    /// Raw I/Q samples of the current block (complex: real = I, imag = Q). Array of fastFourierTransformSize elements.
    const std::complex<double>* getTimeDomainRawSignal() const { return timeDomainRawSignal.get(); }
    /// Time of every sample in microseconds (us), 0 to (N-1)/sampleRate. Constant, computed once in the constructor.
    const std::vector<float>& getTimeAxis() const { return timeAxis; }
    /// Frequency of every FFT bin in MHz, -sampleRate/2 to +sampleRate/2 (DC in the center). Constant.
    const std::vector<float>& getFrequencyAxis() const { return frequencyAxis; }
    /// In-phase component (I) of the current block, before windowing (Front view, time domain).
    const std::vector<float>& getGuiTimeInPhase() const { return guiTimeInPhase; }
    /// Power spectrum of the current block in relative dB, FFT-shifted to match getFrequencyAxis().
    const std::vector<float>& getGuiFrequencyMagnitude() const { return guiFrequencyMagnitude; }
    /// Waterfall history, row-major waterfallRows x fastFourierTransformSize. Row 0 = newest spectrum (dB). Starts at -100 dB.
    const std::vector<float>& getWaterfallPlotMatrix() const { return waterfallPlotMatrix; }
    /// Peak-hold spectrum of the last frame in relative dB: the max power per bin over all blocks of the frame. 
    const std::vector<float>& getGuiFrequencyPeak() const { return guiFrequencyPeak; }
    /// Number of FFT blocks processed in the last processNextBlock() call (1 for simulation and unit-test stepping).
    int getBlocksInLastFrame() const { return blocksInLastFrame; }
    ///@}

private:
    /// open the file (or reopen it when _filename changes) and measure its length. false = missing or shorter than one block. Playback position is reset to 0.
    bool openLiveFile(const std::string& _filename);

    /// Read one block of fastFourierTransformSize samples starting at sample _start (wraps to 0 at the end) into timeDomainRawSignal.
    bool readBlockAt(std::streamoff _start);

    /// Window + FFT the current timeDomainRawSignal and add its power to powerSum / powerMax (FFT-shifted). Called once per block in processNextBlock().
    void transformAndAccumulate();

    /// powerSum / _blockCount --> guiFrequencyMagnitude (dB), powerMax --> guiFrequencyPeak (dB). Called once per frame in processNextBlock().
    void finishSpectrum(int _blockCount);
    
    /// Generate a simulated complex carrier e^(j*2*PI*frequencyOffset*t) plus uniform noise (+-0.1) into timeDomainRawSignal.
    void generateSimulatedSignal();

    /// Copy the in-phase component (I, real part) of timeDomainRawSignal into guiTimeInPhase (Front view, before windowing).
    void copyInPhaseToGui();

    /// Apply a Hamming window to timeDomainRawSignal (reduces spectral leakage) and copy the result into the FFTW input buffer.
    void applyWindow();
    
    /// Shift the waterfall matrix one row down (oldest row dropped) and write the newest spectrum into row 0.
    void rollWaterfall();

    // --------------------------------------
    // SYSTEM CONFIGURATION and PREALLOCATE MEMORY 
    // --------------------------------------
    const int fastFourierTransformSize;
    const double sampleRate;
    const double frequencyOffset = 0.2e6;
    const int waterfallRows;

    // Live file state for live.iq (these were the static locals in readNextLiveBlock)
    std::ifstream iqFile;
    std::string currentFileName;
    std::vector<float> rawFileBlock;        // float32 I/Q read buffer (2 * fastFourierTransformSize), reused every frame (no allocations in the loop)
    std::streamoff fileSampleCount = 0;     // Number of I/Q samples in the open file (not bytes, but pairs of floats). Used to rewind at EOF.
    double playbackPosition = 0.0;          // read position in samples, advanced by real time (sampleRate) and rewound at EOF. 
    std::vector<double> powerSum;           // linear power per bin, summed over the blocks of one frame (average). Accumulate the power spectrum over all blocks in the frame (FFT-shifted). Cleared at the start of each frame.
    std::vector<double> powerMax;           // linear power per bin, max over the blocks of one frame (peak-hold). Cleared at the start of each frame.
    int blocksInLastFrame = 0;              // number of FFT blocks processed in the last processNextBlock() call.  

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
    std::vector<float> guiFrequencyPeak;      // in dB, peak-hold spectrum in dB (faint line + waterfall): the max power per bin over all blocks of the frame. Cleared at the start of each frame.
    // Matrix for the Top view (Waterfall plot / I/Q constellation / Spectrogram Matrix) - Preallocate memory with silent noise (-20 dB) for the first frame to avoid visual artifacts in the GUI
    std::vector<float> waterfallPlotMatrix; 
};
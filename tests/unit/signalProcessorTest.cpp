#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>
#include "signalProcessor.hpp"

namespace 
{
    // Index of the stronget bin in the (already FFT-shifted) db spectrum
    int peakBin(const std::vector<float>& _spectrum)
    {
        return static_cast<int>(std::distance(_spectrum.begin(), std::max_element(_spectrum.begin(), _spectrum.end())));
    }

    // Write a pure complex tone e^(j*2*pi*k*n/N) as interleaved float32 I/Q (same format as live.iq)
    std::string writeToneFile(const std::string& _name, int _fastFourierTransformSize, int _toneBin)
    {
        std::string path = ::testing::TempDir() + _name;
        std::ofstream out(path, std::ios::binary);
        for(int n = 0; n < _fastFourierTransformSize; ++n)
        {
            double phase = 2.0 * M_PI * _toneBin * n / _fastFourierTransformSize;
            float iq[2] = { static_cast<float>(std::cos(phase)), static_cast<float>(std::sin(phase)) };
            out.write(reinterpret_cast<const char*>(iq), sizeof(iq));
        }

        return path;
    }

    // fs / N = 1 kHz per bin --> a 256 kHz carrier lands exactly on bin +256.
    // After FFT-shift DC sits at N/2 = 512, so the peak must be at 512 + 256 = 768.
    TEST(SignalProcessorTest, SimulatedCarrierLandsInExactShiftedBin) 
    {
        constexpr int N = 1024;
        constexpr double sampleRate = 1.024e6;
        constexpr double carrier = 256e3;

        std::srand(42);     // simulation add rand() noise --> make it deterministic
        SignalProcessor processor(N, sampleRate, carrier, 4);
        processor.processNextBlock(/*_useSimulation=*/true);

        const auto& spectrum = processor.getGuiFrequencyMagnitude();
        const int peak = peakBin(spectrum);

        EXPECT_EQ(peak, N / 2 + 256);
        EXPECT_NEAR(processor.getFrequencyAxis()[peak], 0.256f, 1e-6f);     // MHz
        // The carrier must clearly stand above the noise floor (far from the peak)
        EXPECT_GT(spectrum[peak] - spectrum[N / 2 -256], 30.0f); 
    }

    // Negative frequency + file path: a noise-free tone at bin -128 must end up at 512 - 128 = 384.
    // Catches a shift in the wrong direction (that would put it at 640).
    TEST(SignalProcessorTest, NegativeToneFromFileLandsLeftOfDc)
    {
        constexpr int N = 1024;
        const std::string path = writeToneFile("negativeTone.iq", N, -128);

        SignalProcessor processor(N, 1.024e6, 0.0, 4);
        processor.processNextBlock(/*_useSimulation=*/false, path);

        const auto& spectrum = processor.getGuiFrequencyMagnitude();
        EXPECT_EQ(peakBin(spectrum), N / 2 - 128);
        EXPECT_NEAR(processor.getFrequencyAxis()[N / 2 -128], -0.128f, 1e-6f);

        // Newest peak spectrum is written into waterfall row 0
        const auto& waterfall = processor.getWaterfallPlotMatrix();
        const auto& peak = processor.getGuiFrequencyPeak();
        EXPECT_TRUE(std::equal(peak.begin(), peak.end(), waterfall.begin()));
        
        std::remove(path.c_str());
    }

    // A pure DC signal (I = 1, Q = 0) must peak in the exact center bin, whose axis value is 0 MHz.
    TEST(SignalProcessorTest, DcSignalLandsInCenterBin)
    {
        constexpr int N = 512;
        const std::string path = writeToneFile("dc.iq", N, 0);

        SignalProcessor processor(N, 1e6, 0.0, 4);
        processor.processNextBlock(false, path);

        EXPECT_EQ(peakBin(processor.getGuiFrequencyMagnitude()), N / 2);
        EXPECT_NEAR(processor.getFrequencyAxis()[N / 2], 0.0f, 1e-6f);

        std::remove(path.c_str());
    }

    TEST(SignalProcessorTest, PlaybackAdvancesByElapsedTime)
    {
        const int N = 64;
        const double sampleRate = 1000.0;
        const int fileSamples = 2000;    // 2 seconds of samples

        const std::string path = ::testing::TempDir() + "ramp.iq";
        {
            std::ofstream out(path, std::ios::binary);
            for(int n = 0; n < fileSamples; n++)
            {
                float iq[2] = { static_cast<float>(n), 0.0f };  // I = ramp (sample index = n), Q = 0
                out.write(reinterpret_cast<const char*>(iq), sizeof(iq));
            }
        }

        SignalProcessor processor(N, sampleRate, 0.0, 4);
        processor.processNextBlock(false, path, 0.5);   // reads from 0, then advances 0.5 s * 1000 = 500 samples
        processor.processNextBlock(false, path, 0.5);   // reads 7 blocks starting from 500, then advances to 884 (7 blocks: 6*64=384, 500 + 384 = 884) 
        EXPECT_EQ(processor.getBlocksInLastFrame(), 7); // 500 samples / 64 = 7 whole blocks 
        EXPECT_DOUBLE_EQ(processor.getTimeDomainRawSignal()[0].real(), 884.0); // newest block: 500 + 6*64 = 884 
        std::remove(path.c_str());
    }

    // Silence everywhere, except one block (~1 ms) with a tone at bin +10  
    std::string writePulseFile(const std::string& _name, int _N, int _blockCount, int _pulseBlock, int _toneBin)
    {
        std::string path = ::testing::TempDir() + _name;
        std::ofstream out(path, std::ios::binary);
        for(int n = 0; n < _N * _blockCount; n++)
        {
            float iq[2] = { 0.0f, 0.0f };
            if(n / _N == _pulseBlock)
            {
                double phase = 2.0 * M_PI * _toneBin * n / _N;
                iq[0] = static_cast<float>(std::cos(phase));
                iq[1] = static_cast<float>(std::sin(phase));
            }
            out.write(reinterpret_cast<const char*>(iq), sizeof(iq));
        }

        return path;
    }

    // A ~1 ms pulse in 1 of 16 blocks: peak hold shows it, sample mode (one block) misses it.
    TEST(SignalProcessorTest, ShortPulseIsVisibleInPeakHoldButNotInSampleMode)
    {
        constexpr int N = 64;
        constexpr double sampleRate = 65536.0;                  // N / fs ≈ 1 ms per block; power of 2 --> exact elapsed time 
        constexpr int blocks = 16;
        constexpr int toneBin = 10;
        constexpr int shiftedBin = N / 2 + toneBin;             // after FFT shift  
        const double frameSeconds = blocks * N / sampleRate;    // exactly 16 blocks  
        const std::string path = writePulseFile("pulse.iq", N, blocks, /*_pulseBlock=*/9, toneBin);

        // Peak + average: all 16 blocks in one frame 
        SignalProcessor processor(N, sampleRate, 0.0, 4);
        processor.processNextBlock(false, path, frameSeconds);

        EXPECT_EQ(processor.getBlocksInLastFrame(), blocks);
        EXPECT_EQ(peakBin(processor.getGuiFrequencyPeak()), shiftedBin);
        
        const float peakDb = processor.getGuiFrequencyPeak()[shiftedBin];
        const float averageDb = processor.getGuiFrequencyMagnitude()[shiftedBin];
        EXPECT_NEAR(peakDb - averageDb, 10.0 * std::log10(blocks), 0.1);    // 1 of 16 blocks --> average is 12 dB lower 

        // Sample mode (the old behaviour): one block per frame --> block 0 is silence, the pulse is missed
        SignalProcessor sampler(N, sampleRate, 0.0, 4);
        sampler.processNextBlock(false, path);
        EXPECT_LT(sampler.getGuiFrequencyPeak()[shiftedBin], peakDb - 60.0f);

        std::remove(path.c_str());
    }
}
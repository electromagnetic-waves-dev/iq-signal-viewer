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
    TEST(SignalProcessor, NegativeToneFromFileLandsLeftOfDc)
    {
        constexpr int N = 1024;
        const std::string path = writeToneFile("negativeTone.iq", N, -128);

        SignalProcessor processor(N, 1.024e6, 0.0, 4);
        processor.processNextBlock(/*_useSimulation=*/false, path);

        const auto& spectrum = processor.getGuiFrequencyMagnitude();
        EXPECT_EQ(peakBin(spectrum), N / 2 - 128);
        EXPECT_NEAR(processor.getFrequencyAxis()[N / 2 -128], -0.128f, 1e-6f);

        // Newest spectrum is written into waterfall row 0
        const auto& waterfall = processor.getWaterfallPlotMatrix();
        EXPECT_TRUE(std::equal(spectrum.begin(), spectrum.end(), waterfall.begin()));
        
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
        const int N = 1024;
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
        processor.processNextBlock(false, path, 0.5);   // reads from 500, then advances to 1000

        EXPECT_DOUBLE_EQ(processor.getTimeDomainRawSignal()[0].real(), 500.0);
        std::remove(path.c_str());
    }
}
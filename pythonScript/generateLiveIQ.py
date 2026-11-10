import os
import numpy    #uv add numpy

def generateComplexIQDataFile():
    # 1. SYSTEMCONFIGURATION 
    sampleRate = 1e6            # 1 MHz sample rate
    duration = 5.0              # Create 5 seconds measurement data
    numberOfSamples = int(sampleRate * duration)

    time = numpy.arange(numberOfSamples) / sampleRate   # time vector

    # 2. GENERATE THE IDEAL SIGNAL (Carrierwave + white noise)
    carrierFrequency = 0.2e6    # The famous radar/carrierwave frequency of 200 kHz
    
    # Generate e^(j * 2 * pi * f * t) for complex I/Q data
    signal = numpy.exp(2j * numpy.pi * carrierFrequency * time)

    # Generate white Gaussian noise on both the I and Q channnels 
    noiseI = numpy.random.normal(0, 0.1, numberOfSamples)
    noiseQ = numpy.random.normal(0, 0.1, numberOfSamples)
    noise = noiseI + 1j * noiseQ

    combinedStream = signal + noise

    # 3. Apply the hidden threat (a pulsing jammer at -300 kHz)
    # We let the jammer activate after 1.5 seconds and let it run for 2 seconds 
    jammerFrequency = -0.3e6 
    jammerStart = int(sampleRate * 1.5)
    jammerEnd = int(sampleRate * 3.5)

    # A violent powerful jammer (Amplitude 4.0 compared to the carrier wave 1.0)
    jammerSignal = 4.0 * numpy.exp(2j * numpy.pi * jammerFrequency * time[jammerStart:jammerEnd])

    # Inject the threat in the real time stream
    combinedStream[jammerStart:jammerEnd] += jammerSignal 

    # 4. EXPORT TO INDUSTRIAL BINARY FORMAT (I, Q, I, Q, ...)
    # Convert to 32 bits floats (float32) which is standard for SDR/SigMF
    iqInterleaved = numpy.empty(numberOfSamples * 2, dtype=numpy.float32)
    iqInterleaved[0::2] = combinedStream.real       # Odd index = I
    iqInterleaved[1::2] = combinedStream.imag       # Even index = Q

    # Create the folder "data" if it does not exist 
    outputDirectory = "../data"
    if not os.path.exists(outputDirectory):
        os.makedirs(outputDirectory)

    outputPath = os.path.join(outputDirectory, "live.iq")

    # Print out the raw data binary to the harddrive 
    with open(outputPath, "wb") as file:
        file.write(iqInterleaved.tobytes())

    print(f"Success! Generate {duration} seconds I/Q data i: {outputPath}")
    print(f"Total amount of float values saved: {len(iqInterleaved)}")

if __name__ == "__main__":
    generateComplexIQDataFile()
     
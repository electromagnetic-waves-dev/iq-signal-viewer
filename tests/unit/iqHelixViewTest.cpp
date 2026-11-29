#include <gtest/gtest.h>
#include "iqHelixView.hpp"

TEST(IqHelixViewTest, SampleCountIsClampedToValidRange)
{
    constexpr int fastFourierTransformSize = 1024;
    EXPECT_EQ(helixSampleCount(100, fastFourierTransformSize), 100);    // inside range: unchanged
    EXPECT_EQ(helixSampleCount(5000, fastFourierTransformSize), fastFourierTransformSize);  // never read past the buffer
    EXPECT_EQ(helixSampleCount(1, fastFourierTransformSize), 2);    // need >= 2 points: toFx divides by (count - 1)
    EXPECT_EQ(helixSampleCount(-7, fastFourierTransformSize), 2);
    EXPECT_EQ(helixSampleCount(10, 1), 2);      // _available < 2: no undefined behavior, lower bound wins
}
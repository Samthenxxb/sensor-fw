// Proves the host test setup works. Real tests (filter, CRC, packets) come later.
#include <gtest/gtest.h>

TEST(Smoke, HostTestsRun)
{
    EXPECT_EQ(1 + 1, 2);
}

#include <gtest/gtest.h>
#include <thread>
#include "comms/ring_buffer.hpp"

using comms::RingBuffer;

TEST(RingBuffer, StartsEmpty)
{
    RingBuffer<int, 4> rb;
    EXPECT_TRUE(rb.empty());
    EXPECT_EQ(rb.size(), 0u);
    int x;
    EXPECT_FALSE(rb.pop(x));
}

TEST(RingBuffer, KeepsFifoOrder)
{
    RingBuffer<int, 4> rb;
    ASSERT_TRUE(rb.push(1));
    ASSERT_TRUE(rb.push(2));
    ASSERT_TRUE(rb.push(3));
    int x;
    ASSERT_TRUE(rb.pop(x)); EXPECT_EQ(x, 1);
    ASSERT_TRUE(rb.pop(x)); EXPECT_EQ(x, 2);
    ASSERT_TRUE(rb.pop(x)); EXPECT_EQ(x, 3);
    EXPECT_TRUE(rb.empty());
}

TEST(RingBuffer, RejectsPushWhenFull)
{
    RingBuffer<int, 4> rb;
    for (int i = 0; i < 4; ++i) { ASSERT_TRUE(rb.push(i)); }
    EXPECT_TRUE(rb.full());
    EXPECT_FALSE(rb.push(99));
    int x;
    ASSERT_TRUE(rb.pop(x));
    EXPECT_EQ(x, 0);                 // oldest item is untouched by the rejected push
    EXPECT_TRUE(rb.push(99));        // room again after one pop
}

TEST(RingBuffer, WrapsAroundManyTimes)
{
    RingBuffer<std::uint8_t, 8> rb;
    std::uint8_t expected = 0, next = 0, x;
    for (int round = 0; round < 1000; ++round) {
        for (int i = 0; i < 5; ++i) { ASSERT_TRUE(rb.push(next++)); }
        for (int i = 0; i < 5; ++i) { ASSERT_TRUE(rb.pop(x)); ASSERT_EQ(x, expected++); }
    }
    EXPECT_TRUE(rb.empty());
}

// One producer thread and one consumer thread, like a task feeding the UART interrupt.
TEST(RingBuffer, SingleProducerSingleConsumerThreads)
{
    RingBuffer<int, 64> rb;
    constexpr int kCount = 200000;
    std::thread producer([&] {
        for (int i = 0; i < kCount;) {
            if (rb.push(i)) { ++i; }
        }
    });
    int expected = 0, x;
    while (expected < kCount) {
        if (rb.pop(x)) {
            ASSERT_EQ(x, expected);
            ++expected;
        }
    }
    producer.join();
    EXPECT_TRUE(rb.empty());
}

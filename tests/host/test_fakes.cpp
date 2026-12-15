// Checks that the PC fakes behave like the hardware the drivers will talk to.
// Phase 5's sensor driver tests and Phase 7's packet tests are built on these.
#include <gtest/gtest.h>
#include "fakes/fake_i2c_bus.hpp"
#include "fakes/fake_serial_link.hpp"

using drivers::Status;

TEST(FakeI2cBus, ReadsRegistersWithAutoIncrement)
{
    fakes::FakeI2cBus bus;
    bus.add_device(0x44);
    bus.set_register(0x44, 0x10, 0xAB);
    bus.set_register(0x44, 0x11, 0xCD);

    const std::uint8_t reg = 0x10;
    std::uint8_t rx[2] = {};
    ASSERT_EQ(bus.write_read(0x44, &reg, 1, rx, 2), Status::Ok);
    EXPECT_EQ(rx[0], 0xAB);
    EXPECT_EQ(rx[1], 0xCD);
    EXPECT_EQ(bus.transactions, 1);
}

TEST(FakeI2cBus, WritesRegisters)
{
    fakes::FakeI2cBus bus;
    bus.add_device(0x44);
    const std::uint8_t tx[] = {0x20, 0x01, 0x02};   // write 0x01, 0x02 starting at register 0x20
    ASSERT_EQ(bus.write(0x44, tx, sizeof tx), Status::Ok);
    EXPECT_EQ(bus.reg(0x44, 0x20), 0x01);
    EXPECT_EQ(bus.reg(0x44, 0x21), 0x02);
}

TEST(FakeI2cBus, NacksUnknownAddress)
{
    fakes::FakeI2cBus bus;
    std::uint8_t rx;
    EXPECT_EQ(bus.read(0x50, &rx, 1), Status::Nack);
}

TEST(FakeI2cBus, InjectsFailures)
{
    fakes::FakeI2cBus bus;
    bus.add_device(0x44);
    bus.fail_next(2, Status::Timeout);
    std::uint8_t rx;
    EXPECT_EQ(bus.read(0x44, &rx, 1), Status::Timeout);
    EXPECT_EQ(bus.read(0x44, &rx, 1), Status::Timeout);
    EXPECT_EQ(bus.read(0x44, &rx, 1), Status::Ok);
}

// A driver only sees the interface, never the fake
static std::size_t send_hello(drivers::ISerialLink& link)
{
    static const std::uint8_t msg[] = {'h', 'e', 'l', 'l', 'o'};
    return link.write(msg, sizeof msg);
}

TEST(FakeSerialLink, CapturesBytesThroughTheInterface)
{
    fakes::FakeSerialLink link;
    EXPECT_EQ(send_hello(link), 5u);
    EXPECT_EQ(link.sent, "hello");
}

TEST(FakeSerialLink, SimulatesPartialWrites)
{
    fakes::FakeSerialLink link;
    link.set_accept_limit(3);
    EXPECT_EQ(send_hello(link), 3u);
    EXPECT_EQ(link.sent, "hel");
}

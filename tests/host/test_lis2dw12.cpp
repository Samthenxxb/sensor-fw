// LIS2DW12 accelerometer driver, tested against the simulated I2C bus (no hardware, no Renode).
#include <gtest/gtest.h>
#include "drivers/lis2dw12.hpp"
#include "fakes/fake_i2c_bus.hpp"

using drivers::Lis2dw12;
using drivers::Status;

namespace {

constexpr std::uint8_t kAddr = Lis2dw12::kDefaultAddress;

// Puts a raw 14-bit count into an axis's output registers, left-aligned like the real chip
void set_axis(fakes::FakeI2cBus& bus, std::uint8_t lo_reg, int counts)
{
    const auto raw16 = static_cast<std::uint16_t>(static_cast<std::int16_t>(counts * 4));
    bus.set_register(kAddr, lo_reg, raw16 & 0xFF);
    bus.set_register(kAddr, lo_reg + 1, raw16 >> 8);
}

class Lis2dw12Test : public ::testing::Test {
protected:
    void SetUp() override
    {
        bus.add_device(kAddr);
        bus.set_register(kAddr, Lis2dw12::kRegWhoAmI, Lis2dw12::kWhoAmIValue);
    }
    fakes::FakeI2cBus bus;
    Lis2dw12 sensor{bus};
};

} // namespace

TEST_F(Lis2dw12Test, InitWritesConfiguration)
{
    ASSERT_EQ(sensor.init(), Status::Ok);
    EXPECT_EQ(bus.reg(kAddr, Lis2dw12::kRegCtrl1), 0x94);   // 1600 Hz, high performance
    EXPECT_EQ(bus.reg(kAddr, Lis2dw12::kRegCtrl2), 0x0C);   // BDU + auto-increment
    EXPECT_EQ(bus.reg(kAddr, Lis2dw12::kRegCtrl6), 0x00);   // +/-2 g
    EXPECT_EQ(bus.reg(kAddr, Lis2dw12::kRegFifoCtrl), 0x00); // FIFO bypass
}

TEST_F(Lis2dw12Test, InitRejectsWrongChip)
{
    bus.set_register(kAddr, Lis2dw12::kRegWhoAmI, 0x33);    // some other device
    EXPECT_EQ(sensor.init(), Status::Error);
    EXPECT_EQ(bus.reg(kAddr, Lis2dw12::kRegCtrl1), 0x00);   // must not configure it
}

TEST_F(Lis2dw12Test, InitReportsMissingSensor)
{
    fakes::FakeI2cBus empty_bus;
    Lis2dw12 absent{empty_bus};
    EXPECT_EQ(absent.init(), Status::Nack);
}

TEST(Lis2dw12Conversion, ScalesCountsToG)
{
    // 4098 counts * 0.244 mg = 0.99991 g; stored left-aligned as 0x4008
    EXPECT_NEAR(Lis2dw12::raw_to_g(0x08, 0x40), 0.99991f, 1e-5f);
    EXPECT_FLOAT_EQ(Lis2dw12::raw_to_g(0x00, 0x00), 0.0f);
}

TEST(Lis2dw12Conversion, KeepsTheSign)
{
    // -1024 counts -> -0.249856 g; 16-bit two's complement 0xF000
    EXPECT_NEAR(Lis2dw12::raw_to_g(0x00, 0xF0), -0.249856f, 1e-5f);
    // Most negative 14-bit value: -8192 counts = -1.998848 g
    EXPECT_NEAR(Lis2dw12::raw_to_g(0x00, 0x80), -1.998848f, 1e-5f);
}

TEST_F(Lis2dw12Test, ReadsZAxis)
{
    set_axis(bus, Lis2dw12::kRegOutZL, 2049);   // 0.499956 g
    float z = 0.0f;
    ASSERT_EQ(sensor.read(z), Status::Ok);
    EXPECT_NEAR(z, 0.499956f, 1e-5f);
    EXPECT_EQ(sensor.torn_read_retries(), 0u);
}

TEST_F(Lis2dw12Test, ReadsAllThreeAxes)
{
    set_axis(bus, Lis2dw12::kRegOutXL, 100);
    set_axis(bus, Lis2dw12::kRegOutXL + 2, -200);
    set_axis(bus, Lis2dw12::kRegOutZL, 4098);
    float x, y, z;
    ASSERT_EQ(sensor.read_xyz(x, y, z), Status::Ok);
    EXPECT_NEAR(x, 0.0244f, 1e-5f);
    EXPECT_NEAR(y, -0.0488f, 1e-5f);
    EXPECT_NEAR(z, 0.99991f, 1e-5f);
}

// The sensor produces a new measurement between the first high-byte read and the low-byte read.
// The driver must notice the high byte changed and read again, never mixing the two measurements.
TEST_F(Lis2dw12Test, RetriesWhenSensorUpdatesMidRead)
{
    set_axis(bus, Lis2dw12::kRegOutZL, 0x0FF);   // old measurement: high byte 0x03
    bool updated = false;
    bus.on_register_read = [&](std::uint8_t, std::uint8_t reg) {
        if (!updated && reg == Lis2dw12::kRegOutZL + 1) {   // right after the first Z_H read
            set_axis(bus, Lis2dw12::kRegOutZL, 0x100);      // new measurement: high byte 0x04
            updated = true;
        }
    };
    float z = 0.0f;
    ASSERT_EQ(sensor.read(z), Status::Ok);
    EXPECT_NEAR(z, 0x100 * 0.244e-3f, 1e-6f);      // exactly the new value, not a mix
    EXPECT_EQ(sensor.torn_read_retries(), 1u);
}

TEST_F(Lis2dw12Test, PassesBusErrorsUp)
{
    bus.fail_next(1, Status::Timeout);
    float z = 0.0f;
    EXPECT_EQ(sensor.read(z), Status::Timeout);
}

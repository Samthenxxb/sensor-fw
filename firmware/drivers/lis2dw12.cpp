#include "drivers/lis2dw12.hpp"

namespace drivers {

Status Lis2dw12::write_reg(std::uint8_t reg, std::uint8_t value)
{
    const std::uint8_t tx[2] = {reg, value};
    return bus_.write(addr_, tx, sizeof tx);
}

Status Lis2dw12::read_reg(std::uint8_t reg, std::uint8_t& value)
{
    return bus_.write_read(addr_, &reg, 1, &value, 1);
}

Status Lis2dw12::init()
{
    std::uint8_t who = 0;
    if (auto s = read_reg(kRegWhoAmI, who); s != Status::Ok) {
        return s;
    }
    if (who != kWhoAmIValue) {
        return Status::Error;   // something answered, but it isn't a LIS2DW12
    }
    // Block data update + auto-increment first, so later multi-byte reads are consistent
    if (auto s = write_reg(kRegCtrl2, kCtrl2_BduAutoInc); s != Status::Ok) { return s; }
    if (auto s = write_reg(kRegCtrl6, kCtrl6_2g); s != Status::Ok) { return s; }
    if (auto s = write_reg(kRegFifoCtrl, kFifoBypass); s != Status::Ok) { return s; }
    return write_reg(kRegCtrl1, kCtrl1_1600Hz_HighPerf);   // start measuring last
}

Status Lis2dw12::read_axis(std::uint8_t lo_reg, float& g)
{
    const std::uint8_t hi_reg = lo_reg + 1;
    for (int attempt = 0; attempt < kMaxReadAttempts; ++attempt) {
        std::uint8_t hi1 = 0, lo = 0, hi2 = 0;
        if (auto s = read_reg(hi_reg, hi1); s != Status::Ok) { return s; }
        if (auto s = read_reg(lo_reg, lo); s != Status::Ok) { return s; }
        if (auto s = read_reg(hi_reg, hi2); s != Status::Ok) { return s; }
        if (hi1 == hi2) {
            g = raw_to_g(lo, hi1);   // high byte stable, so lo belongs with it
            return Status::Ok;
        }
        ++retries_;                  // the sensor updated mid-read; try again
    }
    return Status::Busy;
}

Status Lis2dw12::read_xyz(float& x_g, float& y_g, float& z_g)
{
    if (auto s = read_axis(kRegOutXL, x_g); s != Status::Ok) { return s; }
    if (auto s = read_axis(kRegOutXL + 2, y_g); s != Status::Ok) { return s; }
    return read_axis(kRegOutZL, z_g);
}

Status Lis2dw12::read(float& z_g)
{
    return read_axis(kRegOutZL, z_g);
}

} // namespace drivers

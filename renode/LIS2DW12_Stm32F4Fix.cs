//
// LIS2DW12 accelerometer model for use behind Renode 1.16.1's STM32F4 I2C controller.
//
// That controller never tells the device that a transaction has ended (it never calls
// FinishTransmission). Renode's LIS2DW12 model relies on that call to know the next byte is a new
// register address, so without it, every write after the first lands in the wrong register.
//
// Real I2C devices reset on every new transaction. This controller hands each transaction's
// write bytes to the device in exactly one Write() call, so starting every Write() with a reset
// gives the same behaviour. Everything else (registers, properties such as AccelerationZ) is
// inherited unchanged.
//
// Loaded by renode/platform.repl ("preinit: include"); Renode compiles it at start-up.
// This replaces a Python write-hook that did the same job but made Renode's memory grow by
// ~70 MB per simulated second (every I2C register write ran a Python script).
//
using System.Reflection;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.I2C;
using Antmicro.Renode.Time;
using Antmicro.Renode.Utilities.RESD;

namespace Antmicro.Renode.Peripherals.Sensors
{
    public class LIS2DW12_Stm32F4Fix : LIS2DW12, II2CPeripheral
    {
        public LIS2DW12_Stm32F4Fix(IMachine machine) : base(machine)
        {
            var flags = BindingFlags.Instance | BindingFlags.NonPublic;
            onSample = typeof(LIS2DW12).GetMethod("HandleAccelerationSample", flags);
            onStreamEnded = typeof(LIS2DW12).GetMethod("HandleAccelerationSampleEnded", flags);
        }

        // Re-implements II2CPeripheral.Write so the controller calls this version
        public new void Write(byte[] data)
        {
            base.FinishTransmission();   // a new transaction: expect a register address first
            base.Write(data);
        }

        // RESD playback finds its sample handlers by reflection on this class, which can't see the
        // base class's private handlers, so declare them here and pass each sample on.
        [OnRESDSample(SampleType.Acceleration)]
        [BeforeRESDSample(SampleType.Acceleration)]
        private void ForwardAccelerationSample(AccelerationSample sample, TimeInterval timestamp)
        {
            onSample.Invoke(this, new object[] { sample, timestamp });
        }

        [AfterRESDSample(SampleType.Acceleration)]
        private void ForwardAccelerationSampleEnded(AccelerationSample sample, TimeInterval timestamp)
        {
            onStreamEnded.Invoke(this, new object[] { sample, timestamp });
        }

        private readonly MethodInfo onSample;
        private readonly MethodInfo onStreamEnded;
    }
}

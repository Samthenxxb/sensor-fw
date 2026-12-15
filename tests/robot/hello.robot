*** Settings ***
Documentation     Phase 8 tests: FreeRTOS boots, the accelerometer is found, Thread 1 samples at 500 Hz
...               without errors, values read back correctly, Thread 2 filters every block and removes
...               the 1 g baseline, Thread 3 sends a packet per block without drops, and no safety
...               hook fires, and the health report (CPU, stacks, queues, heap) is within its targets.
...               Values are checked on the console (USART2); the binary data link
...               (USART3) is checked by tools/uart_decoder.py --run.
...               Run from the project root:  renode-test tests/robot/hello.robot

*** Variables ***
${UART}           sysbus.usart2
${ACCEL}          sysbus.i2c1.accel
${MACHINE}        @${CURDIR}/../../renode/machine.resc
${ELF}            @${CURDIR}/../../build/target/firmware.elf

*** Keywords ***
Create Machine
    Execute Command          $bin=${ELF}
    Execute Command          include ${MACHINE}
    Create Terminal Tester   ${UART}

*** Test Cases ***
Should Boot FreeRTOS At 168 MHz
    Create Machine
    Start Emulation
    Wait For Line On Uart    FreeRTOS V\\d+\\.\\d+\\.\\d+ on STM32F407 @ 168 MHz    timeout=2    treatAsRegex=true

Should Find The Accelerometer
    Create Machine
    Start Emulation
    Wait For Line On Uart    sampler: sensor OK, sampling every 2 ms    timeout=2

Should Sample At 500 Hz Without Errors
    Create Machine
    Start Emulation
    Wait For Line On Uart    stats: samples 500 \\(\\+500/s\\) \\| read errors 0 .*\\| dropped 0 \\| gaps 0    timeout=3    treatAsRegex=true
    Wait For Line On Uart    stats: samples 1000 \\(\\+500/s\\) \\| read errors 0 .*\\| dropped 0 \\| gaps 0    timeout=3    treatAsRegex=true

Should Read Back The Acceleration Set In The Simulator
    Create Machine
    Execute Command          ${ACCEL} AccelerationZ 0.5
    Start Emulation
    # 0.5 g -> 2049 counts -> 0.49996 g, printed with 4 decimals
    Wait For Line On Uart    last raw 0\\.5000 g    timeout=2    treatAsRegex=true
    Execute Command          ${ACCEL} AccelerationZ -0.25
    # -0.25 g -> -1024 counts -> -0.24986 g: checks negative values survive the whole path
    Wait For Line On Uart    last raw -0\\.2499 g    timeout=3    treatAsRegex=true

DSP Should Filter Every Block In Time
    Create Machine
    Start Emulation
    # 500 samples/s in blocks of 32 = 15.6 blocks/s; none may be dropped
    Wait For Line On Uart    stats: dsp blocks 31 \\| dropped blocks 0 \\| cycles/block    timeout=3    treatAsRegex=true

Filter Should Remove The 1 g Baseline
    Create Machine
    Execute Command          ${ACCEL} AccelerationZ 1.0
    Start Emulation
    # Raw stays at 1 g (0.9999 after quantisation). The filter's output also starts near 0 (it
    # ramps up, then decays), so check the 4000 ms report, by when it has settled below 1 mg.
    Wait For Line On Uart    \\[\\s+4000\\] stats: tx .*last raw 0\\.9999 g, filtered -?0\\.000\\d g    timeout=6    treatAsRegex=true

Data Link Should Send Every Block Without Drops
    Create Machine
    Start Emulation
    # 15.6 data packets/s plus 1 stats packet/s, none dropped
    Wait For Line On Uart    \\[\\s+3000\\] stats: tx packets \\d+ \\(\\+1[67]/s\\) \\| tx dropped 0    timeout=5    treatAsRegex=true

Health Report Should Be Within Targets
    Create Machine
    Start Emulation
    # Every task at least 25% stack free, queues at most half full, heap at least 25% free, no drops
    Wait For Line On Uart    health: sampler .*% free\\)    timeout=7    treatAsRegex=true
    Wait For Line On Uart    health: OK    timeout=2

No Safety Hook Should Fire In 5 Seconds
    Create Machine
    Start Emulation
    Should Not Be On Uart    !!!    timeout=5

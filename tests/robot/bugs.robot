*** Settings ***
Documentation     Phase 10: the safety nets catch every planted bug (docs/debugging_lab.md).
...               Each test boots a firmware built with -DFW_BUG=<name> and checks that the console
...               reports the problem: hooks, the fault handler and the health monitor must not
...               go quiet. Build the variants first (tools/bug.sh <name> --build-only, or CI).
...               Run from the project root:  renode-test tests/robot/bugs.robot
...               The leak test needs ~60 s of simulated time; the others under 6 s each.

*** Variables ***
${UART}           sysbus.usart2
${MACHINE}        @${CURDIR}/../../renode/machine.resc
${SIGNAL}         @${CURDIR}/../../renode/signal.resc
${BUILD}          ${CURDIR}/../../build

*** Keywords ***
Boot Bug Build
    [Arguments]              ${bug}
    Execute Command          $bin=@${BUILD}/bug-${bug}/firmware.elf
    Execute Command          include ${MACHINE}
    Execute Command          include ${SIGNAL}
    Create Terminal Tester   ${UART}
    Start Emulation

*** Test Cases ***
Stack Overflow Is Caught By The Hook
    Boot Bug Build           stack_overflow
    Wait For Line On Uart    !!! STACK OVERFLOW in task: stats    timeout=5

Memory Leak Is Reported Before The Heap Runs Out
    Boot Bug Build           leak
    # start-up heap use differs between compilers, so don't pin the first value
    Wait For Line On Uart    heap min free \\d+ B    timeout=6    treatAsRegex=true
    Wait For Line On Uart    health: WARN.*heap=\\d+%    timeout=70    treatAsRegex=true
    Wait For Line On Uart    !!! MALLOC FAILED    timeout=30

Deadlock Shows Up As A Full Queue
    Boot Bug Build           deadlock
    Wait For Line On Uart    health: WARN.*queue:raw=8/8    timeout=6    treatAsRegex=true

Priority Inversion Makes The DSP Wait Too Long
    Boot Bug Build           priority_inversion
    # more than 10 ms for a lock that is held for 2 ms
    Wait For Line On Uart    bug: dsp waited up to [1-9]\\d+\\.\\d ms    timeout=2    treatAsRegex=true
    Wait For Line On Uart    health: WARN    timeout=6

Priority Inheritance Fixes The Inversion
    Boot Bug Build           priority_inversion_fixed
    Wait For Line On Uart    bug: dsp waited up to [0-4]\\.\\d ms    timeout=2    treatAsRegex=true
    Wait For Line On Uart    health: OK    timeout=6

Race Condition Loses Updates
    Boot Bug Build           race
    Wait For Line On Uart    \\([1-9]\\d* updates lost\\)    timeout=2    treatAsRegex=true

Bad Function Pointer Is Reported As A UsageFault
    Boot Bug Build           hardfault
    Wait For Line On Uart    !!! FAULT: UsageFault    timeout=5
    Wait For Line On Uart    cfsr.00020000    timeout=1    treatAsRegex=true    # (a literal "=" would be taken as a named argument)

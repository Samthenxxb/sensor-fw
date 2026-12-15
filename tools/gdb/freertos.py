# FreeRTOS-aware GDB commands (Python). Loaded by tools/gdb/renode.gdb, or by hand:
#   (gdb) source tools/gdb/freertos.py
#
#   rtos-tasks     every task: state, priority (current/base), stack use, and what it is blocked on
#   rtos-queues    every named queue, mutex and semaphore: fill level, holder, waiting tasks
#   heap-info      FreeRTOS heap_4: free now / lowest ever, allocations vs. frees
#   heap-blocks    walk the heap and list every allocated block
#   heap-track     count pvPortMalloc / vPortFree calls per calling function while running
#   heap-report    show what heap-track collected
#   fault-info     decode the last fault recorded by bsp/fault.cpp (g_fault)
#
# Written for FreeRTOS V11 (single core) as configured in firmware/rtos/FreeRTOSConfig.h.

import gdb

STACK_FILL = 0xA5A5A5A5          # FreeRTOS fills new stacks with 0xA5 bytes
QUEUE_TYPES = {0: "queue", 1: "mutex", 2: "counting sem", 3: "binary sem", 4: "recursive mutex"}


def _val(expr):
    return gdb.parse_and_eval(expr)


def _tcb_type():
    return gdb.lookup_type("TCB_t").pointer()


def _queue_type():
    return gdb.lookup_type("struct QueueDefinition").pointer()


def _name(tcb):
    return tcb["pcTaskName"].string() if int(tcb) else "-"


def _walk(lst):
    """Yields the owner (TCB*) of every item in a FreeRTOS List_t value."""
    end = int(lst["xListEnd"].address)
    item = lst["xListEnd"]["pxNext"]
    for _ in range(64):                       # guard against a corrupted list
        if int(item) == end:
            return
        yield item["pvOwner"].cast(_tcb_type())
        item = item["pxNext"]


def _registry():
    """Named objects from vQueueAddToRegistry: list of (name, Queue_t*)."""
    out = []
    reg = _val("xQueueRegistry")
    for i in range(reg.type.range()[1] + 1):
        handle = reg[i]["xHandle"]
        if int(handle):
            out.append((reg[i]["pcQueueName"].string(), handle.cast(_queue_type())))
    return out


def _waiting_on(tcb, objects):
    """Describes what a blocked task waits for, from the list its event item sits in."""
    container = int(tcb["xEventListItem"]["pvContainer"])
    if container:
        for name, q in objects:
            qt = int(q["ucQueueType"])
            if container == int(q["xTasksWaitingToReceive"].address):
                if qt in (1, 4):
                    holder = q["u"]["xSemaphore"]["xMutexHolder"].cast(_tcb_type())
                    return f'mutex "{name}" (held by {_name(holder)})'
                if qt in (2, 3):
                    return f'semaphore "{name}"'
                return f'data on queue "{name}"'
            if container == int(q["xTasksWaitingToSend"].address):
                return f'space on queue "{name}"'
        return f"an unnamed object (event list at {container:#x})"
    if int(tcb["ucNotifyState"][0]) == 1:
        return "a task notification"
    return ""


def _stack_use(tcb):
    base = int(tcb["pxStack"])
    size = int(tcb["pxEndOfStack"]) - base + 4
    words = size // 4
    mem = gdb.selected_inferior().read_memory(base, size)
    raw = bytes(mem)
    unused = 0
    for i in range(words):
        if int.from_bytes(raw[4 * i:4 * i + 4], "little") != STACK_FILL:
            break
        unused += 1
    return words - unused, words


class RtosTasks(gdb.Command):
    """List all FreeRTOS tasks: state, priority (current/base), stack use, what each waits on."""

    def __init__(self):
        super().__init__("rtos-tasks", gdb.COMMAND_USER)

    def invoke(self, arg, from_tty):
        current = int(_val("pxCurrentTCB"))
        objects = _registry()
        rows = []
        ready = _val("pxReadyTasksLists")
        for p in range(ready.type.range()[1] + 1):
            for t in _walk(ready[p]):
                rows.append((t, "Running" if int(t) == current else "Ready"))
        for lst in ("*pxDelayedTaskList", "*pxOverflowDelayedTaskList"):
            for t in _walk(_val(lst)):
                rows.append((t, "Blocked (timeout)" if int(t["xEventListItem"]["pvContainer"]) else "Delayed"))
        for t in _walk(_val("xSuspendedTaskList")):
            waiting = int(t["xEventListItem"]["pvContainer"]) or int(t["ucNotifyState"][0]) == 1
            rows.append((t, "Blocked (forever)" if waiting else "Suspended"))
        for t in _walk(_val("xPendingReadyList")):
            rows.append((t, "Ready (pending)"))

        print(f"{'task':<10} {'state':<18} {'prio':<7} {'stack used':<14} waiting for")
        for t, state in sorted(rows, key=lambda r: int(r[0]["uxTCBNumber"])):
            prio, base = int(t["uxPriority"]), int(t["uxBasePriority"])
            prio_s = f"{prio}" if prio == base else f"{prio}<-{base}"   # inherited priority
            used, words = _stack_use(t)
            stack_s = f"{used}/{words} W"
            if int(t["pxTopOfStack"]) < int(t["pxStack"]):
                stack_s += " OVERFLOW"           # saved stack pointer is below the stack
            wait = _waiting_on(t, objects) if state.startswith("Blocked") else ""
            print(f"{_name(t):<10} {state:<18} {prio_s:<7} {stack_s:<14} {wait}")
        print("(prio a<-b: running at inherited priority a, base priority b)")


class RtosQueues(gdb.Command):
    """List named queues, mutexes and semaphores with fill level, holder and waiting tasks."""

    def __init__(self):
        super().__init__("rtos-queues", gdb.COMMAND_USER)

    def invoke(self, arg, from_tty):
        print(f"{'name':<16} {'type':<16} {'items':<8} {'holder':<10} waiting")
        for name, q in _registry():
            qt = int(q["ucQueueType"])
            items = f"{int(q['uxMessagesWaiting'])}/{int(q['uxLength'])}"
            holder = ""
            if qt in (1, 4):
                h = q["u"]["xSemaphore"]["xMutexHolder"].cast(_tcb_type())
                holder = _name(h) if int(h) else "(free)"
            waiters = [_name(t) for t in _walk(q["xTasksWaitingToReceive"])]
            waiters += [_name(t) + " (to send)" for t in _walk(q["xTasksWaitingToSend"])]
            print(f"{name:<16} {QUEUE_TYPES.get(qt, '?'):<16} {items:<8} {holder:<10} {', '.join(waiters)}")


class HeapInfo(gdb.Command):
    """FreeRTOS heap_4 summary."""

    def __init__(self):
        super().__init__("heap-info", gdb.COMMAND_USER)

    def invoke(self, arg, from_tty):
        total = int(_val("sizeof(ucHeap)"))
        free = int(_val("xFreeBytesRemaining"))
        low = int(_val("xMinimumEverFreeBytesRemaining"))
        allocs = int(_val("xNumberOfSuccessfulAllocations"))
        frees = int(_val("xNumberOfSuccessfulFrees"))
        print(f"heap size {total} B | free now {free} B | lowest ever {low} B")
        print(f"allocations {allocs} | frees {frees} | still allocated {allocs - frees}")


class HeapBlocks(gdb.Command):
    """Walk the heap_4 arena and list every allocated block (size and first bytes)."""

    def __init__(self):
        super().__init__("heap-blocks", gdb.COMMAND_USER)

    def invoke(self, arg, from_tty):
        start = int(_val("&ucHeap[0]"))
        start = (start + 7) & ~7                     # heap_4 aligns the first block to 8 bytes
        end = int(_val("pxEnd"))
        if end == 0:
            print("heap not initialised yet (nothing allocated so far)")
            return
        inf = gdb.selected_inferior()
        addr, n, used = start, 0, 0
        while addr < end:
            hdr = bytes(inf.read_memory(addr, 8))
            size_field = int.from_bytes(hdr[4:8], "little")
            size = size_field & 0x7FFFFFFF
            if size == 0:
                break
            if size_field & 0x80000000:
                data = bytes(inf.read_memory(addr + 8, min(16, size - 8))).hex(" ")
                print(f"  {addr + 8:#010x}  {size - 8:5d} B  {data}")
                n += 1
                used += size
            addr += size
        print(f"{n} allocated blocks, {used} B including 8-byte headers")


_track = {"malloc": {}, "free": 0, "bps": []}


def _caller():
    """First function up the stack that isn't part of the allocator itself."""
    f = gdb.newest_frame()
    skip = ("pvPortMalloc", "operator new", "__wrap_", "malloc", "calloc")
    for _ in range(6):
        f = f.older()
        if f is None:
            return "?"
        name = f.name() or "?"
        if not any(s in name for s in skip):
            return name
    return "?"


class _MallocBP(gdb.Breakpoint):
    def stop(self):
        size = int(gdb.parse_and_eval("xWantedSize"))
        key = (_caller(), size)
        _track["malloc"][key] = _track["malloc"].get(key, 0) + 1
        return False                                  # record and keep running


class _FreeBP(gdb.Breakpoint):
    def stop(self):
        if int(gdb.parse_and_eval("pv")):
            _track["free"] += 1
        return False


class HeapTrack(gdb.Command):
    """heap-track on|off: count heap allocations per caller while the target runs."""

    def __init__(self):
        super().__init__("heap-track", gdb.COMMAND_USER)

    def invoke(self, arg, from_tty):
        for bp in _track["bps"]:
            bp.delete()
        _track["bps"] = []
        if arg.strip() == "off":
            print("heap tracking off")
            return
        _track["malloc"].clear()
        _track["free"] = 0
        _track["bps"] = [_MallocBP("pvPortMalloc", internal=True), _FreeBP("vPortFree", internal=True)]
        print("heap tracking on: 'continue', let it run, interrupt, then 'heap-report'")


class HeapReport(gdb.Command):
    """Show allocations per caller collected by heap-track."""

    def __init__(self):
        super().__init__("heap-report", gdb.COMMAND_USER)

    def invoke(self, arg, from_tty):
        total = sum(_track["malloc"].values())
        print(f"pvPortMalloc calls: {total} | vPortFree calls: {_track['free']}")
        for (caller, size), count in sorted(_track["malloc"].items(), key=lambda kv: -kv[1]):
            print(f"  {count:5d} x {size:4d} B  from {caller}")


CFSR_BITS = [
    (0, "IACCVIOL: instruction fetch from a no-execute region"),
    (1, "DACCVIOL: data access to a protected region"),
    (7, "MMARVALID: MMFAR holds the faulting address"),
    (8, "IBUSERR: bus error on instruction fetch"),
    (9, "PRECISERR: precise data bus error (BFAR valid)"),
    (10, "IMPRECISERR: imprecise data bus error"),
    (15, "BFARVALID: BFAR holds the faulting address"),
    (16, "UNDEFINSTR: undefined instruction"),
    (17, "INVSTATE: invalid execution state (branch to an address with bit 0 clear?)"),
    (18, "INVPC: invalid EXC_RETURN / PC load"),
    (19, "NOCP: coprocessor (FPU) access while disabled"),
    (24, "UNALIGNED: unaligned access trap"),
    (25, "DIVBYZERO: divide by zero trap"),
]


class FaultInfo(gdb.Command):
    """Decode the fault recorded by bsp/fault.cpp in g_fault."""

    def __init__(self):
        super().__init__("fault-info", gdb.COMMAND_USER)

    def invoke(self, arg, from_tty):
        f = _val("g_fault")
        regs = {k: int(f[k]) for k in ("pc", "lr", "cfsr", "hfsr", "mmfar", "bfar")}
        if not (regs["cfsr"] or regs["hfsr"]):
            # Not recorded yet (e.g. stopped at the start of hard_fault_report): read the live
            # fault status registers and, if available, the stacked exception frame.
            mem = gdb.selected_inferior()
            rd = lambda a: int.from_bytes(bytes(mem.read_memory(a, 4)), "little")
            regs.update(cfsr=rd(0xE000ED28), hfsr=rd(0xE000ED2C), mmfar=rd(0xE000ED34), bfar=rd(0xE000ED38))
            try:
                frame = int(gdb.selected_frame().read_var("frame"))
                regs.update(lr=rd(frame + 20), pc=rd(frame + 24))
            except (ValueError, RuntimeError):
                pass
        cfsr, hfsr = regs["cfsr"], regs["hfsr"]
        if not (cfsr or hfsr):
            print("no fault recorded")
            return
        for reg in ("pc", "lr"):
            addr = regs[reg]
            sal = gdb.find_pc_line(addr & ~1)
            where = f"{sal.symtab.filename}:{sal.line}" if sal.symtab else "?"
            sym = gdb.execute(f"info symbol {addr & ~1:#x}", to_string=True).strip()
            label = "faulting pc" if reg == "pc" else "return (lr)"
            print(f"{label:<12} {addr:#010x}  {sym}  [{where}]")
        print(f"CFSR {cfsr:#010x}  HFSR {hfsr:#010x}")
        for bit, text in CFSR_BITS:
            if cfsr & (1 << bit):
                print(f"  - {text}")
        if hfsr & (1 << 30):
            print("  - HFSR.FORCED: a configurable fault escalated to HardFault")
        if cfsr & (1 << 7):
            print(f"  MMFAR = {regs['mmfar']:#010x}")
        if cfsr & (1 << 15):
            print(f"  BFAR  = {regs['bfar']:#010x}")


for _cmd in (RtosTasks, RtosQueues, HeapInfo, HeapBlocks, HeapTrack, HeapReport, FaultInfo):
    _cmd()
print("FreeRTOS helpers loaded: rtos-tasks, rtos-queues, heap-info, heap-blocks, heap-track, heap-report, fault-info")

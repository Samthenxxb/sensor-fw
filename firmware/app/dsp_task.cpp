#include "app/dsp_task.hpp"
#include "app/bugs.hpp"
#include "bsp/cycle_counter.hpp"

namespace app {

void DspTask::run()
{
    std::uint32_t expected_seq = 0;
    std::size_t n = 0;
    bool gap_pending = false;
    for (;;) {
        Sample s{};
        in_.receive(s);   // sleeps until the sampler delivers something

        if (s.seq != expected_seq) {
            // Samples went missing. The filter carries on (its state is from older samples,
            // so the output is briefly off); the counter makes the problem visible.
            gaps_.fetch_add(1, std::memory_order_relaxed);
            n = 0;        // start a fresh block so timestamps inside a block stay evenly spaced
            gap_pending = true;
        }
        expected_seq = s.seq + 1;

        if (n == 0) {
            block_.first_seq = s.seq;
            block_.first_t_ms = s.t_ms;
            block_.flags = gap_pending ? FilteredBlock::kFlagGapBefore : 0;
            gap_pending = false;
        }
        block_.raw[n++] = s.value;
        if (n < kBlockSize) {
            continue;
        }

        const std::uint32_t start = bsp::cycles();
        filter_.process_block(block_.raw, block_.filtered, kBlockSize);
        const std::uint32_t used = bsp::cycles() - start;

        block_.dsp_cycles = used;
        last_cycles_.store(used, std::memory_order_relaxed);
        if (used > max_cycles_.load(std::memory_order_relaxed)) {
            max_cycles_.store(used, std::memory_order_relaxed);
        }
        if (!out_.send(block_, 0)) {
            dropped_.fetch_add(1, std::memory_order_relaxed);   // UART side too slow: drop, never block
        }
        blocks_.fetch_add(1, std::memory_order_relaxed);
        n = 0;
        bugs::on_dsp_block();
    }
}

} // namespace app

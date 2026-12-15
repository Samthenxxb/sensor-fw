#include "app/sampler_task.hpp"
#include "app/bugs.hpp"
#include "app/log.hpp"

namespace app {

void SamplerTask::run()
{
    // Wait for the sensor to answer before starting the fixed-rate loop
    while (sensor_.init() != drivers::Status::Ok) {
        log::printf("sampler: sensor not responding, retrying\n");
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    log::printf("sampler: sensor OK, sampling every %lu ms\n", static_cast<unsigned long>(period_ms_));

    TickType_t last_wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(period_ms_));   // fixed rate, no drift

        float value = 0.0f;
        if (sensor_.read(value) != drivers::Status::Ok) {
            read_errors_.fetch_add(1, std::memory_order_relaxed);
            continue;
        }
        const Sample s{seq_.load(std::memory_order_relaxed), xTaskGetTickCount(), value};
        seq_.fetch_add(1, std::memory_order_relaxed);   // every successful read gets a number

        if (!out_.send(s, 0)) {
            dropped_.fetch_add(1, std::memory_order_relaxed);   // the queue tracks its own peak
        }
        bugs::on_sample();
    }
}

} // namespace app

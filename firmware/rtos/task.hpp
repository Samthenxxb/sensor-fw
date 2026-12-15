#pragma once
#include <cstdint>
#include "FreeRTOS.h"
#include "task.h"

namespace rtos {

// Base class for a statically allocated FreeRTOS task.
//
//   class BlinkTask : public rtos::Task<256> {
//   public:
//       BlinkTask() : Task("blink", 2) {}
//   private:
//       void run() override { for (;;) { ... } }
//   };
//   BlinkTask g_blink;      // global, so its stack is fixed at link time
//   g_blink.start();        // in main(), before vTaskStartScheduler()
//
// Memory layout inside the object (Cortex-M stacks grow downwards):
//   higher addresses   [ tcb   ]  task control block sits ABOVE the stack, out of an overflow's path
//                      [ stack ]
//   lower addresses    [ guard ]  128-byte band that absorbs a small overflow so FreeRTOS's
//                                 check (configCHECK_FOR_STACK_OVERFLOW = 2) can still report it
template <std::uint32_t StackWords>
class Task {
public:
    static constexpr std::uint32_t kStackWords = StackWords;

    Task(const Task&) = delete;
    Task& operator=(const Task&) = delete;

    void start()
    {
        handle_ = xTaskCreateStatic(&Task::entry, name_, StackWords, this, priority_, stack_, &tcb_);
        configASSERT(handle_ != nullptr);
    }

    TaskHandle_t handle() const { return handle_; }
    const char* name() const { return name_; }

    // Smallest amount of stack that has stayed unused since the task started (in words)
    std::uint32_t stack_free_words() const { return uxTaskGetStackHighWaterMark(handle_); }

protected:
    Task(const char* name, UBaseType_t priority) : name_(name), priority_(priority) {}
    ~Task() = default;   // tasks live forever; never deleted through a base pointer

    virtual void run() = 0;   // the task body; normally an endless loop

private:
    static void entry(void* self)
    {
        static_cast<Task*>(self)->run();
        vTaskDelete(nullptr);   // if run() ever returns, clean up instead of running off the end
    }

    static constexpr std::uint32_t kGuardWords = 32;

    const char* name_;
    UBaseType_t priority_;
    TaskHandle_t handle_ = nullptr;
    StackType_t guard_[kGuardWords] = {};
    StackType_t stack_[StackWords] = {};
    StaticTask_t tcb_ = {};
};

} // namespace rtos

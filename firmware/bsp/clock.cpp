#include "bsp/clock.hpp"
#include "stm32f4xx.h"

namespace bsp {

void clock_init_168mhz()
{
    // 1. Turn on the external 8 MHz crystal (HSE) and wait until it is stable
    RCC->CR |= RCC_CR_HSEON;
    while ((RCC->CR & RCC_CR_HSERDY) == 0) {}

    // 2. Power interface clock on; voltage scale 1 is required for 168 MHz
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    PWR->CR |= PWR_CR_VOS;

    // 3. Flash needs 5 wait states at 168 MHz; also enable caches and prefetch
    FLASH->ACR = FLASH_ACR_LATENCY_5WS | FLASH_ACR_ICEN | FLASH_ACR_DCEN | FLASH_ACR_PRFTEN;

    // 4. Bus prescalers: AHB /1, APB1 /4 (42 MHz), APB2 /2 (84 MHz)
    RCC->CFGR |= RCC_CFGR_HPRE_DIV1 | RCC_CFGR_PPRE1_DIV4 | RCC_CFGR_PPRE2_DIV2;

    // 5. PLL: 8 MHz / M(8) * N(336) / P(2) = 168 MHz; Q(7) gives 48 MHz for USB
    RCC->PLLCFGR = (8U << RCC_PLLCFGR_PLLM_Pos)
                 | (336U << RCC_PLLCFGR_PLLN_Pos)
                 | (0U << RCC_PLLCFGR_PLLP_Pos)        // 0 means divide by 2
                 | RCC_PLLCFGR_PLLSRC_HSE
                 | (7U << RCC_PLLCFGR_PLLQ_Pos);
    RCC->CR |= RCC_CR_PLLON;
    while ((RCC->CR & RCC_CR_PLLRDY) == 0) {}

    // 6. Switch the system clock to the PLL and wait for the switch to take effect
    RCC->CFGR = (RCC->CFGR & ~RCC_CFGR_SW) | RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) {}

    SystemCoreClockUpdate();   // recomputes SystemCoreClock (should be 168000000)
}

} // namespace bsp

/* Yalnizca bagimsiz proje icin. CubeMX kendi startup dosyasini saglar. */
#include <stdint.h>
extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;
extern int main(void);
void Reset_Handler(void);
static void fault(void) { for (;;) {} }
__attribute__((section(".isr_vector"), used))
const uintptr_t vectors[128] = {
    (uintptr_t)&_estack, (uintptr_t)Reset_Handler,
    [2 ... 127] = (uintptr_t)fault
};
void Reset_Handler(void)
{
    volatile uint32_t *dst;
    const uint32_t *src = &_sidata;
    for (dst = &_sdata; dst < &_edata; ) *dst++ = *src++;
    for (dst = &_sbss; dst < &_ebss; ) *dst++ = 0;
    (void)main();
    fault();
}

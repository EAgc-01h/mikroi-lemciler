/*
 * Otomatik tank - NUCLEO-F411RE (STM32F411RET6)
 * Bu dosya Core/Src/main.c dosyasinin TAMAMININ yerine gecer.
 * HAL baslatma kodu gerekmez. Saat ve cevre birimleri burada ayarlanir.
 * Kart -> LabVIEW: P,0000,4095\n  (A0, A1 / 12 bit / her 50 ms)
 * LabVIEW -> kart: V0500\n  (vana %50, alarm 0). Satir sonu LF.
 * D10 yalnizca kontrol sinyalidir. Servoya karttan guc vermeyin.
 */
#include <stdint.h>

/* STM32F411, RM0383. Tum adresler 32 bitlik cevre birimi yazmaclaridir. */
#define REG(a)       (*(volatile uint32_t *)(uintptr_t)(a))
#define BIT(n)       (1u << (n))
#define RCC_CR       REG(0x40023800u)
#define RCC_CFGR     REG(0x40023808u)
#define AHB1ENR      REG(0x40023830u)
#define APB1ENR      REG(0x40023840u)
#define APB2ENR      REG(0x40023844u)
#define PA_MODE      REG(0x40020000u)
#define PA_PULL      REG(0x4002000Cu)
#define PA_BSRR      REG(0x40020018u)
#define PA_AFRL      REG(0x40020020u)
#define PB_MODE      REG(0x40020400u)
#define PB_AFRL      REG(0x40020420u)
#define ADC_SR       REG(0x40012000u)
#define ADC_CR1      REG(0x40012004u)
#define ADC_CR2      REG(0x40012008u)
#define ADC_SMPR2    REG(0x40012010u)
#define ADC_SQR1     REG(0x4001202Cu)
#define ADC_SQR3     REG(0x40012034u)
#define ADC_DR       REG(0x4001204Cu)
#define ADC_CCR      REG(0x40012304u)
#define UART_SR      REG(0x40004400u)
#define UART_DR      REG(0x40004404u)
#define UART_BRR     REG(0x40004408u)
#define UART_CR1     REG(0x4000440Cu)
#define T2_CR1       REG(0x40000000u)
#define T2_EGR       REG(0x40000014u)
#define MS           REG(0x40000024u)
#define T2_PSC       REG(0x40000028u)
#define T2_ARR       REG(0x4000002Cu)
#define T4_CR1       REG(0x40000800u)
#define T4_EGR       REG(0x40000814u)
#define T4_CCMR1     REG(0x40000818u)
#define T4_CCER      REG(0x40000820u)
#define T4_PSC       REG(0x40000828u)
#define T4_ARR       REG(0x4000082Cu)
#define T4_CCR1      REG(0x40000834u)

enum { FRAME_MS = 50, TIMEOUT_MS = 750, CLOSED_US = 1100, OPEN_US = 1900 };

static void valve(uint32_t percent, uint32_t alarm)
{
    T4_CCR1 = CLOSED_US + percent * ((OPEN_US - CLOSED_US) / 100u);
    PA_BSRR = alarm ? BIT(5) : BIT(21);   /* PA5 = kartin yesil LD2 LED'i */
}

void Error_Handler(void)
{
    valve(0, 1);
    for (;;) { }
}

static void init_board(void)
{
    /* Dahili osilator: SYSCLK = HCLK = PCLK1 = PCLK2 = 16 MHz. */
    RCC_CR |= BIT(0);
    while ((RCC_CR & BIT(1)) == 0u) { }
    RCC_CFGR &= ~3u;
    while ((RCC_CFGR & 12u) != 0u) { }
    RCC_CFGR &= ~0xFCF0u;
    AHB1ENR |= BIT(0) | BIT(1);
    APB1ENR |= BIT(0) | BIT(2) | BIT(17);
    APB2ENR |= BIT(8);
    (void)APB2ENR;

    /* A0 ve A1 analog. PA2 ve PA3 USART2 AF7. PA5 cikis. SWD korunur. */
    PA_AFRL = (PA_AFRL & ~0xFF00u) | 0x7700u;
    PA_PULL &= ~0xFFu;
    PA_MODE = (PA_MODE & ~0xCFFu) | 0x4AFu;
    PB_AFRL = (PB_AFRL & ~(15u << 24)) | (2u << 24);
    PB_MODE = (PB_MODE & ~(3u << 12)) | (2u << 12); /* PB6 = D10 */

    /* TIM2: 32 bit serbest sayac, 1 ms. */
    T2_PSC = 15999;
    T2_ARR = 0xFFFFFFFFu;
    T2_EGR = 1;
    T2_CR1 = 1;

    /* TIM4 CH1: 1 us/adim, 20000 us periyot, PWM1, on yukleme. */
    T4_PSC = 15;
    T4_ARR = 19999;
    T4_CCMR1 = (6u << 4) | BIT(3);
    valve(0, 0);
    T4_CCER = 1;
    T4_EGR = 1;
    T4_CR1 = 1;

    /* USART2, ST-LINK sanal COM, 115200, 8 veri, paritesiz, 1 dur. */
    UART_BRR = (16000000u + 57600u) / 115200u;
    UART_CR1 = BIT(13) | BIT(3) | BIT(2);

    /* ADC1: 4 MHz, 12 bit, tek taramada once IN0 sonra IN1.
       Her donusumden sonra EOC. Her iki giriste 84 cevrim ornekleme. */
    ADC_CCR = BIT(16);
    ADC_SMPR2 = 4u | (4u << 3);
    ADC_SQR1 = BIT(20);
    ADC_SQR3 = 1u << 5;
    ADC_CR1 = BIT(8);
    ADC_CR2 = BIT(10) | BIT(0);
}

/* Her okuma 0..4095. ADC durursa motor kapali konuma doner. */
static uint32_t read_sample(void)
{
    uint32_t start = MS;
    while ((ADC_SR & BIT(1)) == 0u) {
        if (MS - start >= 2u) Error_Handler();
    }
    if ((ADC_SR & BIT(5)) != 0u) Error_Handler();
    return ADC_DR & 4095u;
}

static void four_digits(char *out, uint32_t n)
{
    for (unsigned i = 4; i > 0; --i) {
        out[i-1] = (char)('0' + n % 10u);
        n /= 10u;
    }
}

/* V + uc haneli yuzde + alarm biti + LF. Eksik veya hatali paket
   yeni komut sayilmaz. Yeni V ile her zaman yeniden eszamanlanir. */
static int receive(void)
{
    static unsigned pos, value, alarm;
    uint32_t status = UART_SR;
    if ((status & 0x2Fu) == 0u) return 0;
    uint32_t c = UART_DR & 255u; /* SR, DR sirasi hata bayraklarini temizler */
    if (status & 15u) { pos = 0; return 0; }
    if (c == 'V') { pos = 1; value = 0; return 0; }
    if (pos >= 1 && pos <= 3 && c >= '0' && c <= '9') {
        value = value * 10u + (c - '0');
        ++pos;
    } else if (pos == 4 && c >= '0' && c <= '1') {
        alarm = c - '0';
        pos = 5;
    } else {
        int valid = pos == 5 && c == '\n' && value <= 100u;
        pos = 0;
        if (valid) { valve(value, alarm); return 1; }
    }
    return 0;
}

int main(void)
{
    static char tx[13] = "P,0000,0000\n";
    unsigned next = 12;
    uint32_t last_frame = 0, last_command = 0;
    int timed_out = 0;
    init_board();
    for (;;) {
        uint32_t now = MS;
        if (receive()) { last_command = now; timed_out = 0; }
        if (!timed_out && now - last_command >= TIMEOUT_MS) {
            valve(0, 1);
            timed_out = 1;
        }
        if (now - last_frame >= FRAME_MS && next == 12) {
            last_frame = now;
            ADC_CR2 |= BIT(30); /* SWSTART */
            uint32_t a0 = read_sample();
            uint32_t a1 = read_sample();
            four_digits(tx + 2, a0);
            four_digits(tx + 7, a1);
            next = 0;
        }
        /* TXE kontrolu sayesinde veri alimi gonderim boyunca surer. */
        if (next < 12 && (UART_SR & BIT(7))) UART_DR = (uint8_t)tx[next++];
    }
}

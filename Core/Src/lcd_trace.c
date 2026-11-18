/*
 * lcd_trace.c
 *
 * 见 lcd_trace.h。只做一件事：把 LCD 本该发到 SPI 的字节，打包从 USART2 发出，
 * 交给 PC 端的 ST7735S 模拟器。不改变任何显示逻辑。
 */
#include "lcd_trace.h"

#if LCD_TRACE

#include "usart.h"

#define TRACE_BAUD   2000000u
#define TRACE_BUF    1024u

static uint8_t  tx[TRACE_BUF];
static uint16_t tx_len;

/* 把缓冲区里的内容一次性发走 */
static void trace_flush(void)
{
    if (tx_len == 0) {
        return;
    }
    HAL_UART_Transmit(&huart2, tx, tx_len, 200);
    tx_len = 0;
}

void LCD_Trace_Init(void)
{
    uint32_t pclk = HAL_RCC_GetPCLK1Freq();

    tx_len = 0;

    /* F103 的 USART 只有 16 倍过采样：BRR = pclk / baud */
    huart2.Instance->BRR = (uint16_t)((pclk + (TRACE_BAUD >> 1)) / TRACE_BAUD);
    huart2.Instance->CR1 |= USART_CR1_TE | USART_CR1_RE;
    huart2.Instance->CR1 |= USART_CR1_UE;

    /* 排空可能残留的接收字节，避免把控制包当图像数据 */
    while (huart2.Instance->SR & USART_SR_RXNE) {
        (void)huart2.Instance->DR;
    }
}

void LCD_Trace_Write(uint8_t dc, const uint8_t *data, uint16_t len)
{
    while (len > 0) {
        uint16_t n;

        /* 留 5 字节头 */
        if ((uint16_t)(TRACE_BUF - tx_len) < 5u) {
            trace_flush();
            continue;
        }

        n = len;
        if (n > (uint16_t)(TRACE_BUF - tx_len - 5u)) {
            n = (uint16_t)(TRACE_BUF - tx_len - 5u);
        }
        if (n == 0) {
            trace_flush();
            continue;
        }

        tx[tx_len++] = 0xA5u;
        tx[tx_len++] = 0x5Au;
        tx[tx_len++] = (uint8_t)(n & 0xFFu);
        tx[tx_len++] = (uint8_t)(n >> 8);
        tx[tx_len++] = dc;

        for (uint16_t i = 0; i < n; i++) {
            tx[tx_len++] = data[i];
        }

        data += n;
        len = (uint16_t)(len - n);

        /* 缓冲快满就发，避免下一块没有足够空间 */
        if (tx_len > (TRACE_BUF - 600u)) {
            trace_flush();
        }
    }
}

#endif /* LCD_TRACE */

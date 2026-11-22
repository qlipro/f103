/*
 * display_mode.h
 *
 * 屏幕展示模式（func>display>）：
 *   - 全屏黑底 + 提示字符，点按退出；
 *   - 从 USART2（或 USB CDC）接收图像帧并直接刷到 ST7735；
 *   - 连续 DISP_IDLE_MS（默认 5 秒）没有新字节，回到默认提示画面
 *     （仍留在展示模式等数据；v1/v3 等静态单帧不受影响）。
 */

#ifndef INC_DISPLAY_MODE_H_
#define INC_DISPLAY_MODE_H_

#include <stdint.h>

/* cmd_process 执行 func>display> 时置 1，主循环负责进入 */
extern volatile uint8_t display_mode_request;

/* 是否正在展示模式 */
uint8_t Display_IsActive(void);

/* 进入 / 退出展示模式（进入后全屏黑底并画提示） */
void Display_Enter(void);
void Display_Exit(void);

/* 主循环轮询：收帧头 / 搬像素，每次只处理一块，保证按键能退出 */
void Display_Poll(void);

/* 展示模式期间的收帧统计。退出展示模式后画在屏幕上，用来判断
 * “是链路误码”还是“板子来不及收（环形缓冲被覆盖）”：
 *   ne/fe/ore = UART 噪声/帧错/溢出 -> 链路或波特率不可靠
 *   ovf       = RX 环形缓冲被 DMA 绕过（丢数据）-> 板子跟不上串口速度
 * 三个都为 0 说明硬件这条链路是干净的，剩下的撕裂只是渐进刷新的物理下限。 */
void Display_LineErrors(uint32_t *ne, uint32_t *fe, uint32_t *ore, uint32_t *ovf);

#ifdef USE_USB_CDC
/* USB CDC 收到的字节直接喂给显示模式的解析器（替代 USART2 的 DMA 环） */
uint32_t Display_UsbRx(const uint8_t *p, uint32_t n);
uint16_t Display_UsbRxFree(void);
#endif

#endif /* INC_DISPLAY_MODE_H_ */

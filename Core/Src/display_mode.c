/*
 * display_mode.c
 *
 * 屏幕展示模式
 * ----------------
 * 进入方式：命令模式 func>display>（掩码 0x53）
 * 退出方式：按键点按（主循环里检测）
 * 空闲返回：连续 DISP_IDLE_MS（默认 5 秒）没有新字节，清掉画面回到本模式
 *          默认提示（黑底 + DISPLAY MODE），仍留在展示模式继续等数据；
 *          v1 / v3 / 带保持位的 v4 单帧图（hold_forever）不参与空闲恢复。
 *
 * 链路（两种构建共用本文件）：
 *   - 串口版：USART2 8N1，默认 2 Mbps；运行期可用 'L' 'F' 'B' idx 0x5A 切档，
 *     退出恢复 115200。
 *   - USB 版（USE_USB_CDC）：F103 原生 USB CDC（VID:PID 0483:5740），
 *     CDC 收到的字节直接进同一个 RX 环；波特率参数无意义。
 *   - RX 环：串口版 1536 B（DMA1_Channel6 循环写），USB 版 768 B（RAM 更紧）。
 *
 * 帧头 8 字节：
 *   'L' 'F' '1' 'M' + w(LE16) + h(LE16)
 *       v1：负载 = w*h*2 字节，RGB565 高字节在前；收到即 hold_forever=1
 *   'L' 'F' '2' mode + w(LE16) + h(LE16)
 *       mode=0：原始 RGB332，w*h 字节；mode=1：RLE RGB332，(count, color)
 *   'L' 'F' '3' mode + w(LE16) + h(LE16)
 *       同 v2，但视为单帧静态图：hold_forever=1，不被空闲清屏
 *   'L' 'F' '4' color + tile_cnt + len_lo + len_hi + seq
 *       图块增量：color bit0=颜色（0=RGB332，1=RGB565），bit7=静态标记；
 *       seq 仅作序号，板子不校验。
 * 图像画在 (0,0)，全屏 128x160；连续发帧就是动图。
 *
 * 为什么不整屏缓冲：128*160 的 RGB565 要 40 KB，F103 只有 20 KB RAM。
 * 所以采用分带原子刷新（见 DISP_BAND_ROWS）：解出的 RGB332 先写进 band_buf，
 * 攒满一条横带（默认 8 行）再整条 DMA 刷进面板；屏幕上只会看到带边界，
 * 不会出现"整帧从上往下连续扫过去"的撕裂。
 *
 * 图块模式（v4）不经过分带缓冲：每个 16x16 块用 set_window 定位后整块流式写入，
 * 所以它和分带模式互斥（tile_buf 直接复用 band_buf2）。
 */

#include "display_mode.h"
#include "LCD.h"
#include "spi.h"
#ifdef USE_USB_CDC
volatile uint32_t dbg_cyc_loop;
volatile uint32_t dbg_cyc_wait;
volatile uint32_t dbg_bytes;
volatile uint32_t dbg_bands;
volatile uint32_t dbg_frames;
#endif

#include "usart.h"
#include <string.h>
#include <stdio.h>

volatile uint8_t display_mode_request = 0;

/* 临时 RX 诊断开关：1 = 屏幕上显示接收计数/寄存器并把收到的字节回显。 */
#ifndef DISP_RX_DIAG
#define DISP_RX_DIAG 0
#endif

#define DISP_HDR_LEN   8
#define DISP_CHUNK     256
#ifdef USE_USB_CDC
#define DISP_RX_BUF    768
#else
#define DISP_RX_BUF    1536
#endif
/* 空闲多久没数据就恢复默认画面（黑屏+提示）。hold_forever（v1/v3/带保持位的 v4）不生效 */
#define DISP_IDLE_MS   5000u
#define DISP_OUT_BUF   512

/* 展示模式波特率。默认 2M（2026-11-17 实测通过：n/f/o/v 全 0，板子跟得上）。
 * 需要别的档位时编译覆盖，例如 -DDISP_BAUD_FAST=1500000u；
 * PCLK1=36MHz 下 1.5M/2M 的 BRR 都是整除，两端都没有误差。
 * F103 的 USART 上限是 fPCLK/16 = 2.25Mbps，2M 已在规格顶格。 */
#ifndef DISP_BAUD_FAST
#define DISP_BAUD_FAST    2000000u
#endif
#define DISP_BAUD_NORMAL  115200u

/* UART 线路错误计数（诊断用，退出展示模式后显示） */
static uint32_t err_ne  = 0;
static uint32_t err_fe  = 0;
static uint32_t err_ore = 0;

/* ---------------- 运行期改波特率 ----------------
 * 工具发控制包： 'L' 'F' 'B' idx 0x5A   （5 字节，和图像帧头不会混淆）
 * idx 是 disp_baud_table[] 的下标；收到就切，不用重烧固件。
 * 展示模式**重新进入**（按键退出再进）会回到编译默认档 —— 这也是两边速率
 * 对不上时的复位办法：按一下按键退出、再进 display> 即可。 */
#define DISP_CTL_MARK  0x5Au
static const uint32_t disp_baud_table[5] = {
        921600u, 1152000u, 1500000u, 2000000u, 3000000u
};
static uint32_t disp_baud  = DISP_BAUD_FAST;
static uint8_t  ctl_left   = 0;   /* 控制包还差几个字节 */
static uint8_t  ctl_idx    = 0;

/* RX 环形缓冲溢出计数：
 * DMA 是循环写的，板子来不及消费时新数据会直接覆盖还没读的旧数据，
 * 而 UART 硬件标志是干净的（NE/FE/ORE 都不报）——所以必须软件数。
 * rx_overrun 记的是**被覆盖掉的字节数**（不是次数），这样能直接看出严重程度。 */
static uint32_t rx_written  = 0;   /* DMA 累计写入字节 */
static uint32_t rx_used     = 0;   /* 累计消费字节 */
static uint32_t rx_overrun  = 0;   /* 累计丢失字节 */
static uint16_t rx_last_head = 0;
#define FM_V1       0
#define FM_RAW332   1
#define FM_RLE332   2
#define FM_TILE     3

#define TILE_W      16
#define TILE_H      16
#define TILE_COLS   (128 / TILE_W)
#define TILE_ROWS   (160 / TILE_H)
#define TILE_BYTES  (TILE_W * TILE_H * 2)

static uint8_t  tile_active;
static uint8_t  tile_color;
static uint8_t  tile_count;
static uint8_t  tile_stage;
static uint8_t  tile_hdr[5];
static uint8_t  tile_hdr_n;
static uint8_t  tile_tx, tile_ty, tile_enc;
static uint16_t tile_left, tile_pos;
/* 分带原子刷新：每条横带的行数（缓冲按 RGB565 存 = 2 字节/像素）。
 * 0 = 关闭，退回 out_ring 边收边画的旧流水线。
 *
 * 关键约束：一条带的"写面板时间"必须明显小于"收这条带的时间"，
 * 否则 RX 环形缓冲会被冲爆（早期就踩过这个坑）。
 *   8 行/带 = 128*8 = 1024 像素 = 2048B，18MHz SPI 一次 DMA 约 0.9ms；
 *   同样 2048B 走 2 Mbps 要收约 8.2ms，USB 版更快 -> 余量充足。
 * 分带缓冲从 lcd_scratch[] 借（开机清屏与展示模式时间上互斥），
 * 另加 band_buf3 凑成三块轮转队列，见 band_flush()。
 * 之前用 12 行 RGB332 + 阻塞 HAL_SPI_Transmit，实测扫一屏要 100~150ms
 * （比 96ms 的串口还慢），既掉帧又会冲爆 RX，见 诊断_显示撕裂根因.md §10。 */
#ifndef DISP_BAND_ROWS
#define DISP_BAND_ROWS  8
#endif

#if DISP_BAND_ROWS > 0
#define tile_buf band_buf2
#else
static uint8_t  tile_buf[TILE_BYTES];
#endif
static uint8_t  tile_chunk[64];
static uint16_t tile_chunk_n;

#define DISP_BAND_PX    (128 * DISP_BAND_ROWS)

static uint8_t  disp_active = 0;
static uint8_t  streaming   = 0;
static uint8_t  at_default  = 1;   /* 当前屏幕是否就是默认提示画面（避免重复清屏闪一下） */
static uint32_t last_frame_ms = 0;       /* 半帧超时用：最后一次收到字节的时刻 */
static uint32_t last_rx_ms    = 0;       /* 空闲返回用：最后一次收到串口字节的时刻 */
static uint8_t  hold_forever = 0;    /* v1/v3/带保持位的 v4：豁免空闲恢复，一直显示 */
static uint8_t  v1_half = 0;   /* v1(RGB565)：0=等高字节 1=已收高字节 */
static uint8_t  v1_hi   = 0;
static uint8_t  hdr[DISP_HDR_LEN];
static uint8_t  hdr_len     = 0;
static uint16_t img_w       = 0;
static uint16_t img_h       = 0;

static uint8_t  frame_mode  = FM_V1;
static uint8_t  frame_done  = 0;
static uint32_t left_bytes  = 0;      /* v1：剩余负载字节 */
static uint32_t done_px     = 0;      /* v2：已解码像素 */
static uint32_t total_px    = 0;

static uint8_t  rle_state   = 0;      /* 0=等 count，1=等 color */
static uint8_t  run_left    = 0;
static uint16_t pend_px     = 0;      /* 待输出的像素数（RLE 展开中） */
static uint8_t  pend_col    = 0;

/* 分带原子刷新状态（v1/v2 都用；v4 图块走自己的 window 路径）。
 * 存 RGB565 大端字节，直接喂 DMA。 */
#if DISP_BAND_ROWS > 0
#define band_buf  (lcd_scratch[0])
#define band_buf2 (lcd_scratch[1])

static uint8_t band_buf3[DISP_BAND_PX * 2];

static uint8_t *band_p = band_buf;             /* 当前正在填充的那块 */

static uint8_t *band_ring[3] = { band_buf, band_buf2, band_buf3 };
static uint8_t  band_ring_i = 0;
static uint8_t *band_qp[3];
static uint16_t band_qlen[3];
static uint8_t  band_qh = 0, band_qt = 0, band_qn = 0;
static uint16_t band_px      = 0;     /* 每带像素数 = band_rows * img_w */
static uint16_t band_fill    = 0;     /* 本带已存像素数 */
#endif

/* 输出：CPU 写 out_ring，DMA 从 dma_buf 发 */
static uint8_t  out_ring[DISP_OUT_BUF];
static uint16_t out_w = 0;
static uint16_t out_r = 0;
static uint8_t  dma_buf[DISP_CHUNK];

#if !DISP_RX_DIAG
static uint8_t  rx_buf[DISP_RX_BUF];
static uint16_t rx_tail = 0;
static DMA_HandleTypeDef hdma_usart2_rx;
static uint8_t  rx_dma_ready = 0;
#endif

static void uart_set_baud(uint32_t baud)
{
    uint32_t pclk = HAL_RCC_GetPCLK1Freq();
    uint32_t brr;

    if (baud > (pclk / 16u)) {
        return;
    }

    huart2.Init.BaudRate = baud;

    brr = (pclk + (baud >> 1)) / baud;

    huart2.Instance->BRR = (uint16_t)brr;

    while (huart2.Instance->SR & USART_SR_RXNE) {
        (void)huart2.Instance->DR;
    }
}

static uint8_t spi_ready(void)
{
    return (HAL_SPI_GetState(&hspi2) == HAL_SPI_STATE_READY) ? 1 : 0;
}

#if !DISP_RX_DIAG
#ifndef USE_USB_CDC
static void rx_dma_init(void)
{
    if (!rx_dma_ready) {
        __HAL_RCC_DMA1_CLK_ENABLE();

        hdma_usart2_rx.Instance = DMA1_Channel6;
        hdma_usart2_rx.Init.Direction = DMA_PERIPH_TO_MEMORY;
        hdma_usart2_rx.Init.PeriphInc = DMA_PINC_DISABLE;
        hdma_usart2_rx.Init.MemInc = DMA_MINC_ENABLE;
        hdma_usart2_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
        hdma_usart2_rx.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
        hdma_usart2_rx.Init.Mode = DMA_CIRCULAR;
        hdma_usart2_rx.Init.Priority = DMA_PRIORITY_HIGH;
        HAL_DMA_Init(&hdma_usart2_rx);

        rx_dma_ready = 1;
    }

    HAL_DMA_Start(&hdma_usart2_rx, (uint32_t)&USART2->DR, (uint32_t)rx_buf, DISP_RX_BUF);
    SET_BIT(USART2->CR3, USART_CR3_DMAR);
}

static void rx_dma_stop(void)
{
    if (!rx_dma_ready) {
        return;
    }
    CLEAR_BIT(USART2->CR3, USART_CR3_DMAR);
    HAL_DMA_Abort(&hdma_usart2_rx);
}

static uint16_t rx_head(void)
{
    uint16_t left = (uint16_t)__HAL_DMA_GET_COUNTER(&hdma_usart2_rx);

    return (uint16_t)(DISP_RX_BUF - left);
}

static void rx_flush(void)
{
    rx_tail = rx_head();
}

static uint16_t rx_count(void)
{
    return (uint16_t)((rx_head() - rx_tail + DISP_RX_BUF) % DISP_RX_BUF);
}

static uint8_t rx_peek(uint8_t *b)
{
    if (rx_tail == rx_head()) {
        return 0;
    }
    *b = rx_buf[rx_tail];
    return 1;
}

static void rx_drop(void)
{
    rx_tail = (uint16_t)((rx_tail + 1) % DISP_RX_BUF);
    rx_used++;
}

/* 跟踪 DMA 写指针，检测环形缓冲被绕过（= 板子来不及消费） */
static void rx_update(void)
{
    uint16_t h = rx_head();

    rx_written += (uint16_t)((h - rx_last_head + DISP_RX_BUF) % DISP_RX_BUF);
    rx_last_head = h;

    if ((uint32_t)(rx_written - rx_used) > (uint32_t)(DISP_RX_BUF - 1u)) {
        uint32_t backlog = (uint32_t)(rx_written - rx_used);

        rx_overrun += backlog - (uint32_t)(DISP_RX_BUF - 1u);   /* 记字节数 */
        rx_used = rx_written - (uint32_t)(DISP_RX_BUF - 1u);
    }
}

static void rx_flush_sync(void)
{
    rx_flush();
    rx_last_head = rx_head();
    rx_written = 0;
    rx_used = 0;
}
#else
static volatile uint16_t usb_w = 0;

/* USB CDC 版：CDC 中断把收到的字节直接写进 display 的 RX 环。
 * usbd_cdc_if.c 只在环里剩余空间 >= 64 B（一个满包）时才重新挂 OUT 端点，
 * 否则让主机吃 NAK —— 这是 USB 版"不丢字节"的流控来源，别改成无条件 re-arm。 */
uint16_t Display_UsbRxFree(void)
{
    uint16_t used = (uint16_t)((usb_w + DISP_RX_BUF - rx_tail) % DISP_RX_BUF);

    return (uint16_t)(DISP_RX_BUF - 1u - used);
}

uint32_t Display_UsbRx(const uint8_t *p, uint32_t n)
{
    uint32_t i = 0;

    while (i < n) {
        uint16_t next = (uint16_t)((usb_w + 1u) % DISP_RX_BUF);

        if (next == rx_tail) {
            break;
        }
        rx_buf[usb_w] = p[i++];
        usb_w = next;
    }
    if (i < n) {
        rx_overrun += (n - i);
    }
    return i;
}

static void rx_dma_init(void) { }
static void rx_dma_stop(void) { }
static uint16_t rx_head(void) { return usb_w; }
static void rx_update(void) { }
static void rx_flush_sync(void) { rx_tail = usb_w; }
static void rx_flush(void) { rx_tail = usb_w; }

static uint16_t rx_count(void)
{
    return (uint16_t)((rx_head() - rx_tail + DISP_RX_BUF) % DISP_RX_BUF);
}

static uint8_t rx_peek(uint8_t *b)
{
    if (rx_tail == rx_head()) {
        return 0;
    }
    *b = rx_buf[rx_tail];
    return 1;
}

static void rx_drop(void)
{
    rx_tail = (uint16_t)((rx_tail + 1) % DISP_RX_BUF);
#ifdef USE_USB_CDC
    dbg_bytes++;
#endif
}
#endif

#endif /* !DISP_RX_DIAG */

/* 采一次 UART 线路错误标志。NE/FE 是被"读 SR + 读 DR"清掉的，
 * 所以这里只在真的置位时才读 DR（避免和 RX DMA 抢字节）。 */
static void rx_line_errors(void)
{
    uint32_t sr = USART2->SR;

    if (sr & (USART_SR_NE | USART_SR_FE | USART_SR_ORE)) {
        (void)USART2->DR;
        if (sr & USART_SR_NE)  { err_ne++;  }
        if (sr & USART_SR_FE)  { err_fe++;  }
        if (sr & USART_SR_ORE) { err_ore++; }
    }
}

void Display_LineErrors(uint32_t *ne, uint32_t *fe, uint32_t *ore, uint32_t *ovf)
{
    if (ne)  { *ne  = err_ne;     }
    if (fe)  { *fe  = err_fe;     }
    if (ore) { *ore = err_ore;    }
    if (ovf) { *ovf = rx_overrun; }
}

#if !DISP_RX_DIAG
#define DISP_TLM_MARK 0xA5u
static uint32_t tlm_ms  = 0;
static uint16_t tlm_ovf = 0;

#ifdef USE_USB_CDC
#include "usbd_cdc_if.h"
#else
static void tlm_byte(uint8_t b)
{
    uint32_t guard = 0;

    while (!(USART2->SR & USART_SR_TXE)) {
        if (++guard > 200000u) {
            return;
        }
    }
    USART2->DR = b;
}
#endif

/* 链路遥测：每 100 ms 回 7 字节
 *   A5 05 flags backlog_lo backlog_hi ovf_lo ovf_hi
 * flags bit0 = 自上次上报以来 rx_overrun 有增加；backlog = RX 环里未消费字节。
 * 串口版走 USART2 TX，USB 版走 CDC_Transmit_FS（格式完全一致）。 */
static void tlm_poll(void)
{
    uint32_t now = HAL_GetTick();
    uint16_t backlog;
    uint16_t ovf;
    uint8_t flags = 0;

    if ((uint32_t)(now - tlm_ms) < 100u) {
        return;
    }
    tlm_ms = now;

    backlog = rx_count();
    ovf = (uint16_t)(rx_overrun & 0xFFFFu);
    if (ovf != tlm_ovf) {
        flags = 0x01u;
        tlm_ovf = ovf;
    }

    {
        uint8_t f[7];

        f[0] = DISP_TLM_MARK;
        f[1] = 0x05u;
        f[2] = flags;
        f[3] = (uint8_t)(backlog & 0xFFu);
        f[4] = (uint8_t)(backlog >> 8);
        f[5] = (uint8_t)(ovf & 0xFFu);
        f[6] = (uint8_t)(ovf >> 8);
#ifdef USE_USB_CDC
        (void)CDC_Transmit_FS(f, (uint16_t)sizeof(f));
#else
        {
            uint8_t i;
            for (i = 0; i < (uint8_t)sizeof(f); i++) {
                tlm_byte(f[i]);
            }
        }
#endif
    }
}
#endif

/* ---------------- 输出环形缓冲（v1 用；分带模式只走 band_buf） ---------------- */

static uint16_t out_free(void)
{
    return (uint16_t)((out_r - out_w - 1 + DISP_OUT_BUF) % DISP_OUT_BUF);
}

static uint8_t out_put(uint8_t b)
{
    uint16_t next = (uint16_t)((out_w + 1) % DISP_OUT_BUF);

    if (next == out_r) {
        return 0;                   /* 满 */
    }
    out_ring[out_w] = b;
    out_w = next;
    return 1;
}

/* DMA 空闲就把 out_ring 的数据搬一块出去发 */
static void out_service(void)
{
    uint16_t n = 0;

    if (!spi_ready() || out_r == out_w) {
        return;
    }

    while (n < DISP_CHUNK && out_r != out_w) {
        dma_buf[n++] = out_ring[out_r];
        out_r = (uint16_t)((out_r + 1) % DISP_OUT_BUF);
    }

    /* spi.c 的 TxCplt 回调在 DMA_OP_NONE 时会 CS_SET1()，所以每块开头
     * 必须重新拉低，否则第 2 块起都在 CS 拉高的状态下打时钟。 */
    CS_SET0();
    HAL_SPI_Transmit_DMA(&hspi2, dma_buf, n);
}

/* RGB332 -> RGB565 */
static uint16_t px332_to_565(uint8_t c)
{
    uint8_t r3 = (uint8_t)((c >> 5) & 0x07);
    uint8_t g3 = (uint8_t)((c >> 2) & 0x07);
    uint8_t b2 = (uint8_t)(c & 0x03);
    uint8_t r5 = (uint8_t)((r3 << 2) | (r3 >> 1));
    uint8_t g6 = (uint8_t)((g3 << 3) | g3);
    uint8_t b5 = (uint8_t)((b2 << 3) | (b2 << 1) | (b2 >> 1));

    return (uint16_t)(((uint16_t)r5 << 11) | ((uint16_t)g6 << 5) | b5);
}

#if DISP_BAND_ROWS > 0
/* 队列头有块且 SPI 空闲时，启动一次整条 DMA；不等待发送完成。 */
static void band_kick(void)
{
    if (band_qn == 0 || !spi_ready()) {
        return;
    }
    DC_SET1();
    CS_SET0();
    if (HAL_SPI_Transmit_DMA(&hspi2, band_qp[band_qh], band_qlen[band_qh]) == HAL_OK) {
        band_qh = (uint8_t)((band_qh + 1) % 3);
        band_qn--;
    }
}

/* 把当前攒满的一条横带入队并尽快启动 DMA。
 *
 * 三块轮转（band_buf / band_buf2 / band_buf3）：一块正在 DMA、一块在队列里等、
 * 一块正在填充。队列里已有待发块时先等它被 DMA 取走，保证最多一块排队。
 *
 * 必须整条 DMA 一次发完：阻塞 HAL_SPI_Transmit() 分 256B 小块发，实测有效
 * 带宽只有 ~270KB/s（18MHz SPI 的 12%），扫一屏 100~150ms，比串口还慢 ->
 * 每帧都掉数据、画面串帧。一条 8 行带 = 2048B，18MHz 约 0.9ms。
 *
 * 注意：这里**不重设窗口**。帧头已经把窗口设成整个 w×h，各带严格按行
 * 从上到下写入，ST7735 的 GRAM 地址指针会自己顺延下去。
 * 之前每条带都调 set_window()，而它内部是 11 次单字节 HAL_SPI_Transmit
 * （每次调用开销 ~120us）-> 40 条带要 70ms/帧，1.5Mbps 都跟不上。 */
static void band_flush(void)
{
    if (band_fill == 0) {
        return;
    }

#ifdef USE_USB_CDC
    uint32_t _t_wait = DWT->CYCCNT;
#endif
    while (band_qn >= 1) {
        if (spi_ready()) {
            band_kick();
        }
    }

#ifdef USE_USB_CDC
    dbg_cyc_wait += DWT->CYCCNT - _t_wait;
    dbg_bands++;
#endif

    band_qp[band_qt] = band_p;
    band_qlen[band_qt] = (uint16_t)(band_fill * 2u);
    band_qt = (uint8_t)((band_qt + 1) % 3);
    band_qn++;

    band_ring_i = (uint8_t)((band_ring_i + 1) % 3);
    band_p = band_ring[band_ring_i];
    band_fill = 0;

    band_kick();
}

/* 帧首/退出时清空三块轮转队列（丢弃还没发出去的带）。 */
static void band_reset(void)
{
    band_fill = 0;
    band_ring_i = 0;
    band_p = band_ring[0];
    band_qh = 0;
    band_qt = 0;
    band_qn = 0;
}
#endif

/* RGB332 -> RGB565（大端）；空间不够返回 0 */
static uint8_t out_px332(uint8_t c)
{
#if DISP_BAND_ROWS > 0
    /* 分带模式：先存后刷，输出永远不会"满"，满一条带就地刷掉 */
    uint16_t v;

    if (band_fill >= band_px) {
        band_flush();
    }
    v = px332_to_565(c);
    band_p[band_fill * 2u] = (uint8_t)(v >> 8);
    band_p[band_fill * 2u + 1u] = (uint8_t)v;
    band_fill++;
    return 1;
#else
    uint16_t v = px332_to_565(c);

    if (out_free() < 2) {
        return 0;
    }
    (void)out_put((uint8_t)(v >> 8));
    (void)out_put((uint8_t)v);
    return 1;
#endif
}

/* 取一个输入字节并解出一部分输出；返回 0 表示这次没有进展 */
static uint8_t dec_step(void)
{
    uint8_t b;

    /* 先把上一轮的 RLE 展开补完 */
    if (pend_px > 0) {
#if DISP_BAND_ROWS > 0
        /* 整段 run 一次填完，而不是一个像素调一次 dec_step：
         * 同色的 RGB565 只算一次，然后按 2 字节/像素（大端）连续写进 band_buf。
         * 原来 20480 像素要 20480 次函数调用 + 20480 次换算，1.5M 下板子
         * 跟不上（退出展示模式会看到 v>0 = RX 环被绕过）。 */
        uint32_t n = (uint32_t)pend_px;
        uint32_t room = (uint32_t)(band_px - band_fill);
        uint16_t v = px332_to_565(pend_col);
        uint8_t hi = (uint8_t)(v >> 8);
        uint8_t lo = (uint8_t)v;
        uint8_t *p;
        uint32_t i;

        if (n > room) {
            n = room;
        }
        if (n > (total_px - done_px)) {
            n = total_px - done_px;
        }
        p = &band_p[band_fill * 2u];
        for (i = 0; i < n; i++) {
            *p++ = hi;
            *p++ = lo;
        }
        band_fill = (uint16_t)(band_fill + n);
        pend_px = (uint16_t)(pend_px - n);
        done_px += n;

        if (band_fill >= band_px) {
            band_flush();
        }
        if (done_px >= total_px) {
            frame_done = 1;
        }
        return 1;
#else
        if (!out_px332(pend_col)) {
            return 0;
        }
        pend_px--;
        done_px++;
        if (frame_mode != FM_V1 && done_px >= total_px) {
            frame_done = 1;
        }
        return 1;
#endif
    }

    if (!rx_peek(&b)) {
        return 0;
    }

#if DISP_BAND_ROWS > 0
    /* v1（RGB565）在分带模式下：两字节拼一个像素，直接写进 band_buf（本来就是 RGB565 大端） */
    if (frame_mode == FM_V1) {
        if (!v1_half) {
            v1_hi = b;
            v1_half = 1;
        } else {
            if (band_fill >= band_px) {
                band_flush();
            }
            band_p[band_fill * 2u]      = v1_hi;   /* 高字节先到 */
            band_p[band_fill * 2u + 1u] = b;
            band_fill++;
            v1_half = 0;
        }
        rx_drop();
        if (left_bytes > 0) {
            left_bytes--;
        }
        if (left_bytes == 0) {
            if (band_fill > 0) {
                band_flush();
            }
            frame_done = 1;
        }
        return 1;
    }
#endif

    if (frame_mode == FM_V1) {
        if (!out_put(b)) {
            return 0;
        }
        rx_drop();
        if (left_bytes > 0) {
            left_bytes--;
        }
        if (left_bytes == 0) {
            frame_done = 1;
        }
        return 1;
    }

    if (frame_mode == FM_RAW332) {
        if (!out_px332(b)) {
            return 0;
        }
        rx_drop();
        done_px++;
        if (done_px >= total_px) {
            frame_done = 1;
        }
        return 1;
    }

    /* FM_RLE332 */
    if (rle_state == 0) {
        run_left = b;
        rx_drop();
        rle_state = 1;
        return 1;
    }

    pend_col = b;
    pend_px = run_left;
    run_left = 0;
    rle_state = 0;
    rx_drop();
    return 1;
}

/* 逐字节喂帧头：'L','F',版本字节, mode/标记, 然后 w/h 或图块参数。
 * 版本：'1' v1 RGB565；'2' v2 动图；'3' v3 静态图；'4' v4 图块。
 * 'L' 'F' 'B' 是控制包（改波特率），不进入图像状态机。
 * 返回值：0=还没收全，1=图像帧头收全，2=控制包收全 */
static uint8_t hdr_feed(uint8_t b)
{
    /* 控制包剩下的两个字节：idx 和结束标记 */
    if (ctl_left > 0) {
        if (ctl_left == 2) {
            ctl_idx = b;
            ctl_left = 1;
            return 0;
        }
        ctl_left = 0;
        return (b == DISP_CTL_MARK) ? 2 : 0;
    }

    if (hdr_len == 0) {
        if (b == 'L') {
            hdr[hdr_len++] = b;
        }
        return 0;
    }

    if (hdr_len == 1) {
        if (b == 'F') {
            hdr[hdr_len++] = b;
        } else if (b == 'L') {
            hdr[0] = 'L';
        } else {
            hdr_len = 0;
        }
        return 0;
    }

    if (hdr_len == 2) {
        if (b == 'B') {                       /* 控制包 'L' 'F' 'B' idx 0x5A */
            ctl_left = 2;
            hdr_len = 0;
            return 0;
        }
        if (b == '1' || b == '2' || b == '3' || b == '4') {
            hdr[hdr_len++] = b;
        } else if (b == 'L') {
            hdr[0] = 'L';
            hdr_len = 1;
        } else {
            hdr_len = 0;
        }
        return 0;
    }

    if (hdr_len == 3) {
        if ((hdr[2] == '1' && b == 'M') || (hdr[2] == '2' && b <= 1) || (hdr[2] == '3' && b <= 1) || (hdr[2] == '4' && b <= 1)) {
            hdr[hdr_len++] = b;
        } else if (b == 'L') {
            hdr[0] = 'L';
            hdr_len = 1;
        } else {
            hdr_len = 0;
        }
        return 0;
    }

    hdr[hdr_len++] = b;
    return (hdr_len >= DISP_HDR_LEN) ? 1 : 0;
}

/* 图块模式（v4）：把 16x16 块的 RGB332 换成面板要的 RGB565。 */
static uint16_t tile_rgb332_to_565(uint8_t v)
{
    uint16_t r = (uint16_t)((v >> 5) & 0x07u);
    uint16_t g = (uint16_t)((v >> 2) & 0x07u);
    uint16_t b = (uint16_t)(v & 0x03u);
    uint16_t r5 = (uint16_t)((r << 2) | (r >> 1));
    uint16_t g6 = (uint16_t)((g << 3) | g);
    uint16_t b5 = (uint16_t)((b << 3) | (b << 1) | (b >> 1));
    return (uint16_t)((r5 << 11) | (g6 << 5) | b5);
}

/* 往 64 B 小缓冲里塞一个像素，满了就流式写进面板（不占整块缓冲）。 */
static void tile_push(uint16_t c)
{
    tile_chunk[tile_chunk_n++] = (uint8_t)(c >> 8);
    tile_chunk[tile_chunk_n++] = (uint8_t)c;
    if (tile_chunk_n >= sizeof(tile_chunk)) {
        LCD_StreamPixels(tile_chunk, tile_chunk_n);
        tile_chunk_n = 0;
    }
}

/* 渲染一个已收全的图块。
 * payload 按 tile_color / tile_enc 解释：
 *   color=1, enc=0：RGB565 大端原始像素
 *   color=1, enc=1：RGB565 大端 RLE（count, 2 字节颜色）
 *   color=0, enc=0：RGB332 原始像素
 *   color=0, enc=1：RGB332 RLE（count, 1 字节颜色）
 * 不足 256 像素的部分补黑，避免窗口里残留上一帧的像素。 */
static void tile_render(void)
{
    const uint16_t tile_px = (uint16_t)(TILE_W * TILE_H);
    uint16_t px = 0;
    uint16_t i;

    LCD_BeginWindow((uint8_t)(tile_tx * TILE_W), (uint8_t)(tile_ty * TILE_H),
                    (uint8_t)(tile_tx * TILE_W + TILE_W - 1),
                    (uint8_t)(tile_ty * TILE_H + TILE_H - 1));
    tile_chunk_n = 0;

    if (tile_color) {
        if (tile_enc == 0) {
            for (i = 0; i + 1 < tile_left && px < tile_px; i += 2) {
                tile_push((uint16_t)(((uint16_t)tile_buf[i] << 8) | tile_buf[i + 1]));
                px++;
            }
        } else {
            for (i = 0; i + 2 < tile_left && px < tile_px; i += 3) {
                uint16_t cnt = tile_buf[i];
                uint16_t c = (uint16_t)(((uint16_t)tile_buf[i + 1] << 8) | tile_buf[i + 2]);
                while (cnt-- && px < tile_px) {
                    tile_push(c);
                    px++;
                }
            }
        }
    } else {
        if (tile_enc == 0) {
            for (i = 0; i < tile_left && px < tile_px; i++) {
                tile_push(tile_rgb332_to_565(tile_buf[i]));
                px++;
            }
        } else {
            for (i = 0; i + 1 < tile_left && px < tile_px; i += 2) {
                uint16_t cnt = tile_buf[i];
                uint16_t c = tile_rgb332_to_565(tile_buf[i + 1]);
                while (cnt-- && px < tile_px) {
                    tile_push(c);
                    px++;
                }
            }
        }
    }

    while (px++ < tile_px) {
        tile_push(0);
    }

    if (tile_chunk_n > 0) {
        LCD_StreamPixels(tile_chunk, tile_chunk_n);
    }
    LCD_EndWindow();
}

/* 图块状态机：每块先收 5 字节头（tx, ty, enc, len_lo, len_hi），
 * 再收 len 字节 payload，收满立即渲染。
 * tx/ty/len 越界时直接放弃整帧（tile_active=0），不把非法长度当数据吞下去。 */
static void tile_service(void)
{
    uint8_t b;

    while (rx_peek(&b)) {
        if (tile_stage == 0) {
            tile_hdr[tile_hdr_n++] = b;
            rx_drop();
            if (tile_hdr_n >= 5) {
                tile_tx = tile_hdr[0];
                tile_ty = tile_hdr[1];
                tile_enc = tile_hdr[2];
                tile_left = (uint16_t)(tile_hdr[3] | ((uint16_t)tile_hdr[4] << 8));
                tile_pos = 0;
                tile_stage = 1;
                if (tile_tx >= TILE_COLS || tile_ty >= TILE_ROWS ||
                    tile_left == 0 || tile_left > TILE_BYTES) {
                    tile_active = 0;
                    tile_stage = 0;
                    tile_hdr_n = 0;
                    return;
                }
            }
        } else {
            tile_buf[tile_pos++] = b;
            rx_drop();
            if (tile_pos >= tile_left) {
                tile_render();
                tile_stage = 0;
                tile_hdr_n = 0;
                if (tile_count > 0) {
                    tile_count--;
                }
                if (tile_count == 0) {
                    tile_active = 0;
                    return;
                }
            }
        }
    }
}

uint8_t Display_IsActive(void)
{
    return disp_active;
}

/* 展示模式的默认画面内容（黑底由调用方清）。进入时和空闲返回时共用。 */
static void display_hint(void)
{
    LCD_ShowString(28, 58, "DISPLAY MODE", WHITE, &afont8x6);
    LCD_ShowString(19, 74, "waiting data...", GRAY1, &afont8x6);
    LCD_ShowString(25, 90, "press to exit", CYAN, &afont8x6);
}

/* 进入展示模式：清掉所有半截状态、恢复默认波特率、重挂 RX、画默认提示。
 * 模式标签 / mask / cmd_tag 的清理由 main.c 的退出路径负责，这里只管显示链路。 */
void Display_Enter(void)
{
    disp_active = 1;
    streaming = 0;
    tile_active = 0;
    tile_stage = 0;
    tile_hdr_n = 0;
    hdr_len = 0;
    left_bytes = 0;
    done_px = 0;
    frame_done = 0;
    rle_state = 0;
    run_left = 0;
    pend_px = 0;
    out_w = 0;
    out_r = 0;
    last_frame_ms = 0;
    last_rx_ms = HAL_GetTick();      /* 进入即默认状态：从这一刻开始算空闲时间 */
    hold_forever = 0;
    v1_half = 0;
    at_default = 1;
#if DISP_BAND_ROWS > 0
    band_reset();
    band_px = 0;
#endif

    out_service();
    CS_SET1();

    /* 重新进入展示模式 = 回到编译默认档（两边速率对不上时的复位办法） */
    disp_baud = DISP_BAUD_FAST;
    ctl_left = 0;
    ctl_idx = 0;
    uart_set_baud(disp_baud);

    LCD_Clear(BLACK);
#if DISP_RX_DIAG
    {
        char dbuf[32];
        LCD_ShowString(20, 38, "RX DIAG (echo)", WHITE, &afont8x6);
        snprintf(dbuf, sizeof(dbuf), "CR1=%04X BRR=%u",
                 (unsigned)USART2->CR1, (unsigned)USART2->BRR);
        LCD_ShowString(8, 100, dbuf, CYAN, &afont8x6);
        snprintf(dbuf, sizeof(dbuf), "PA3=%d (idle should be 1)",
                 (GPIOA->IDR & GPIO_PIN_3) ? 1 : 0);
        LCD_ShowString(8, 112, dbuf, GREEN, &afont8x6);
    }
#else
    rx_dma_init();
    rx_flush_sync();
#endif
    display_hint();
}

/* 退出展示模式：停 DMA、等 SPI 收尾（有上限）、清 UART 残留、恢复 115200。
 * 顺序不能反：先停 DMA 再改波特率；SPI 等待必须有上限（无上限会死机）。 */
void Display_Exit(void)
{
    uint32_t guard;

    disp_active = 0;
    streaming = 0;
    hdr_len = 0;

    tile_active = 0;
    tile_stage = 0;
    tile_hdr_n = 0;
    tile_count = 0;
    left_bytes = 0;
    done_px = 0;
    frame_done = 0;
    rle_state = 0;
    run_left = 0;
    pend_px = 0;
    v1_half = 0;
    hold_forever = 0;
    at_default = 1;
    last_rx_ms = 0;
    last_frame_ms = 0;
    out_w = 0;
    out_r = 0;

#if !DISP_RX_DIAG
    rx_dma_stop();
#endif

    guard = 0;
    while (!spi_ready() && ++guard < 2000000u) {
    }
    CS_SET1();

    (void)USART2->SR;
    (void)USART2->DR;
    (void)USART2->DR;

    uart_set_baud(DISP_BAUD_NORMAL);
}

/* 展示模式主轮询：喂数据、解码、刷屏都在这里推进，绝不长时间阻塞。
 * 每圈先踢 band 队列、收 USB CDC、更新遥测，再处理图块或普通帧。 */
void Display_Poll(void)
{
    uint8_t b;

    if (!disp_active) {
        return;
    }

#if DISP_RX_DIAG
    {
        static uint32_t n = 0;
        static uint32_t tdraw = 0;
        static uint8_t  last = 0;
        uint32_t guard;

        while (USART2->SR & USART_SR_RXNE) {
            b = (uint8_t)USART2->DR;
            n++;
            last = b;

            guard = 0;
            while (!(USART2->SR & USART_SR_TXE) && ++guard < 200000u) {
            }
            USART2->DR = b;
        }

        if (HAL_GetTick() - tdraw > 200u) {
            char dbuf[32];

            tdraw = HAL_GetTick();

            snprintf(dbuf, sizeof(dbuf), "n=%lu last=%02X",
                     (unsigned long)n, last);
            LCD_ClearArea(8, 124, 120, 8, BLACK);
            LCD_ShowString(8, 124, dbuf, YELLOW, &afont8x6);

            snprintf(dbuf, sizeof(dbuf), "SR=%04X PA3=%d",
                     (unsigned)USART2->SR,
                     (GPIOA->IDR & GPIO_PIN_3) ? 1 : 0);
            LCD_ClearArea(8, 136, 120, 8, BLACK);
            LCD_ShowString(8, 136, dbuf, CYAN, &afont8x6);
        }
    }
    return;
#else
    band_kick();
    rx_update();
    rx_update();
    rx_line_errors();
#ifdef USE_USB_CDC
    CDC_RxPoll();
#endif
    tlm_poll();

    if (tile_active) {
        tile_service();
        rx_line_errors();
        if (rx_count() > 0) {
            last_rx_ms = HAL_GetTick();
            at_default = 0;
        } else if (last_rx_ms != 0 && (HAL_GetTick() - last_rx_ms) > 300u) {
            tile_active = 0;
            tile_stage = 0;
            tile_hdr_n = 0;
        }
        return;
    }

    /* 记录最后一次"真的收到链路字节"的时刻（空闲返回用） */
    if (rx_count() > 0) {
        last_rx_ms = HAL_GetTick();
        at_default = 0;              /* 来数据了：屏幕不再是默认画面 */
    }

    /* 半帧超时：万一只收到半截帧（拔线、工具崩、发送被打断），板子会一直等后续像素，
     * 之后所有正常帧都被当成这帧的像素吞掉（表现为"屏不动"）。
     * 300ms 收不到新字节就丢弃当前帧，回到找帧头状态。 */
    if (streaming) {
        if (rx_count() > 0) {
            last_frame_ms = HAL_GetTick();
        } else if (last_frame_ms != 0 && (HAL_GetTick() - last_frame_ms) > 300u) {
            streaming = 0;
            hdr_len = 0;
            left_bytes = 0;
            done_px = 0;
            frame_done = 0;
            rle_state = 0;
            run_left = 0;
            pend_px = 0;
#if DISP_BAND_ROWS > 0
            band_reset();
#endif
            last_frame_ms = 0;
        }
    } else {
        last_frame_ms = 0;
    }
    /* 空闲返回：连续 DISP_IDLE_MS（默认 5 秒）没有新字节（工具没开 / 线没插 /
     * 发送停止），清掉收帧状态并回到默认画面，仍留在展示模式等数据。
     * hold_forever（v1/v3/带保持位的 v4）为 1 时跳过，单帧图一直显示。
     * 进入时 last_rx_ms 已置为当前时刻；若一直没数据，屏幕本来就是默认画面
     * （at_default=1），不重复清屏。返回后 last_rx_ms=0、at_default=1，
     * 等下一个字节重新计时。 */
    if (!hold_forever && !at_default && last_rx_ms != 0 && (HAL_GetTick() - last_rx_ms) > DISP_IDLE_MS) {
        uint32_t guard = 0;

        streaming = 0;
        hdr_len = 0;
        left_bytes = 0;
        done_px = 0;
        frame_done = 0;
        rle_state = 0;
        run_left = 0;
        pend_px = 0;
        out_w = 0;
        out_r = 0;
        last_frame_ms = 0;
        last_rx_ms = 0;
        at_default = 1;
#if DISP_BAND_ROWS > 0
        band_reset();
#endif
        while (!spi_ready() && ++guard < 2000000u) {
        }
        CS_SET1();
        LCD_Clear(BLACK);
        display_hint();
        return;
    }

    if (!streaming) {
        while (rx_peek(&b)) {
            uint8_t done = hdr_feed(b);

            rx_drop();

            /* 控制包：改波特率（不重烧固件） */
            if (done == 2) {
                if (ctl_idx < 5) {
                    disp_baud = disp_baud_table[ctl_idx];
                    uart_set_baud(disp_baud);
                }
                rx_flush_sync();     /* 切换期间的残留字节丢掉，避免当成图像数据 */
                return;
            }

            if (done) {
                if (hdr[2] == '4') {
                    tile_color = (uint8_t)(hdr[3] & 0x01u);
                    hold_forever = (hdr[3] & 0x80u) ? 1 : 0;
                    tile_count = hdr[4];
                    hdr_len = 0;
                    tile_stage = 0;
                    tile_hdr_n = 0;
                    tile_active = (tile_count > 0) ? 1 : 0;
                    last_rx_ms = HAL_GetTick();
                    at_default = 0;
                    return;
                }

                img_w = (uint16_t)(hdr[4] | ((uint16_t)hdr[5] << 8));
                img_h = (uint16_t)(hdr[6] | ((uint16_t)hdr[7] << 8));
                hdr_len = 0;

                if (img_w == 0 || img_h == 0 || img_w > 128 || img_h > 160) {
                    break;
                }

                if (hdr[2] == '1') {
                    frame_mode = FM_V1;
                    hold_forever = 1;   /* v1(RGB565) 只用于单张图：一直显示，不参与空闲恢复 */
                    left_bytes = (uint32_t)img_w * img_h * 2u;
                v1_half = 0;
                } else {
                    frame_mode = (hdr[3] == 0) ? FM_RAW332 : FM_RLE332;
                    /* v3 = 单帧静态图：板子一直显示这一帧，不参与空闲恢复 */
                    hold_forever = (hdr[2] == '3') ? 1 : 0;
                    total_px = (uint32_t)img_w * img_h;
                    done_px = 0;
                    rle_state = 0;
                    run_left = 0;
                    pend_px = 0;
                }
                frame_done = 0;
                out_w = 0;
                out_r = 0;
#if DISP_BAND_ROWS > 0
                /* 每带行数必须是整行，带才不会从行中间开始 */
                {
                    uint16_t rows = (uint16_t)(DISP_BAND_PX / img_w);

                    if (rows == 0) {
                        rows = 1;
                    }
                    if (rows > img_h) {
                        rows = img_h;
                    }
                    band_px = (uint16_t)(rows * img_w);
                }
                band_reset();
#endif

                { uint32_t guard = 0;
                  while (!spi_ready() && ++guard < 2000000u) { }
                }
                set_window(0, 0, (uint8_t)(img_w - 1), (uint8_t)(img_h - 1));
                DC_SET1();
                CS_SET0();
                streaming = 1;
                return;
            }
        }
        return;
    }

#if DISP_BAND_ROWS > 0
#ifdef USE_USB_CDC
    { uint32_t _t_loop = DWT->CYCCNT;
#endif
    /* 解码：分带模式下输出不会"满"，满一条带由 out_px332 就地刷掉 */
    if (frame_mode == FM_V1) {
        while (!frame_done && out_free() >= 4) {
            if (pend_px == 0 && rx_count() == 0) {
                break;
            }
            if (!dec_step()) {
                break;
            }
        }
    } else {
        while (!frame_done) {
            if (pend_px == 0 && rx_count() == 0) {
                break;
            }
            if (!dec_step()) {
                break;
            }
        }
        /* 帧尾不满一条带，补刷出去 */
        if (frame_done && band_fill > 0) {
            band_flush();
        }
    }
#ifdef USE_USB_CDC
    dbg_cyc_loop += DWT->CYCCNT - _t_loop; }
#endif
#else
    /* 解码：能解多少解多少，输出缓冲满了就停，绝不等 SPI */
    while (!frame_done && out_free() >= 4) {
        if (pend_px == 0 && rx_count() == 0) {
            break;
        }
        if (!dec_step()) {
            break;
        }
    }
#endif

    out_service();

    if (frame_done && out_r == out_w && spi_ready()) {
        CS_SET1();
        streaming = 0;
    }
#endif
}

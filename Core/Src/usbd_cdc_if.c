/* USB CDC interface for the display link.
 *
 * Protocol is untouched: whatever the host writes to the virtual COM port is
 * pushed into display_mode.c's RX ring, and the parser there does the rest.
 * The TX side is only used for the link telemetry (A5 05 ...) that used to go
 * out on USART2 TX.
 */
#include "usbd_cdc_if.h"
#include "usb_device.h"
#include "display_mode.h"

static uint8_t UserRxBuffer[APP_RX_DATA_SIZE];
static uint8_t UserTxBuffer[APP_TX_DATA_SIZE];
static volatile uint8_t rxPaused = 0;   /* 环满时不再重挂端点 -> 主机被 NAK 住 */
static USBD_CDC_LineCodingTypeDef LineCoding =
{
    115200, /* baud rate    */
    0x00,   /* stop bits: 1 */
    0x00,   /* parity: none */
    0x08    /* data bits: 8 */
};

static int8_t CDC_Init_FS(void);
static int8_t CDC_DeInit_FS(void);
static int8_t CDC_Control_FS(uint8_t cmd, uint8_t *pbuf, uint16_t length);
static int8_t CDC_Receive_FS(uint8_t *pbuf, uint32_t *Len);
static int8_t CDC_TransmitCplt_FS(uint8_t *pbuf, uint32_t *Len, uint8_t epnum);

USBD_CDC_ItfTypeDef USBD_Interface_fops_FS =
{
    CDC_Init_FS,
    CDC_DeInit_FS,
    CDC_Control_FS,
    CDC_Receive_FS,
    CDC_TransmitCplt_FS
};

static int8_t CDC_Init_FS(void)
{
    /* Start listening for the first packet. */
    USBD_CDC_SetTxBuffer(&hUsbDeviceFS, UserTxBuffer, 0U);
    USBD_CDC_SetRxBuffer(&hUsbDeviceFS, UserRxBuffer);
    return (USBD_OK);
}

static int8_t CDC_DeInit_FS(void)
{
    return (USBD_OK);
}

static int8_t CDC_Control_FS(uint8_t cmd, uint8_t *pbuf, uint16_t length)
{
    (void)length;

    switch (cmd)
    {
    case CDC_SET_LINE_CODING:
        LineCoding.bitrate = (uint32_t)(pbuf[0] | (pbuf[1] << 8) | \
                                        (pbuf[2] << 16) | (pbuf[3] << 24));
        LineCoding.format = pbuf[4];
        LineCoding.paritytype = pbuf[5];
        LineCoding.datatype = pbuf[6];
        break;

    case CDC_GET_LINE_CODING:
        pbuf[0] = (uint8_t)(LineCoding.bitrate);
        pbuf[1] = (uint8_t)(LineCoding.bitrate >> 8);
        pbuf[2] = (uint8_t)(LineCoding.bitrate >> 16);
        pbuf[3] = (uint8_t)(LineCoding.bitrate >> 24);
        pbuf[4] = LineCoding.format;
        pbuf[5] = LineCoding.paritytype;
        pbuf[6] = LineCoding.datatype;
        break;

    default:
        break;
    }
    return (USBD_OK);
}

/* CDC OUT 收到一包：直接塞进 display 的 RX 环。
 * 只有环里剩余空间 >= 64 B（一个满包）才重新挂端点，否则让主机吃 NAK ——
 * 这是 USB 版不丢字节的流控来源，不要改成无条件 re-arm。 */
static int8_t CDC_Receive_FS(uint8_t *pbuf, uint32_t *Len)
{
    (void)Display_UsbRx(pbuf, *Len);

    /* Only re-arm when there is room for another full packet.  Otherwise leave the
       endpoint un-armed: the host gets NAKed and waits, so no byte is ever dropped
       (that is the whole point of CDC bulk flow control). */
    if (Display_UsbRxFree() >= 64u)
    {
        USBD_CDC_SetRxBuffer(&hUsbDeviceFS, UserRxBuffer);
        USBD_CDC_ReceivePacket(&hUsbDeviceFS);
    }
    else
    {
        rxPaused = 1;
    }
    return (USBD_OK);
}

/* 环腾出空间后重新挂 OUT 端点。main.c 每圈都调用：
 * 只在 Display_Poll 里调用时，rxPaused=1 期间退出 display 模式就再也挂不上。 */
void CDC_RxPoll(void)
{
    if (rxPaused != 0u && Display_UsbRxFree() >= 64u)
    {
        rxPaused = 0;
        USBD_CDC_SetRxBuffer(&hUsbDeviceFS, UserRxBuffer);
        USBD_CDC_ReceivePacket(&hUsbDeviceFS);
    }
}

static int8_t CDC_TransmitCplt_FS(uint8_t *pbuf, uint32_t *Len, uint8_t epnum)
{
    (void)pbuf;
    (void)Len;
    (void)epnum;
    return (USBD_OK);
}

/* 发一包遥测；上一包还在发就丢弃（遥测允许丢，不能阻塞主循环）。 */
uint8_t CDC_Transmit_FS(uint8_t *Buf, uint16_t Len)
{
    USBD_CDC_HandleTypeDef *hcdc = (USBD_CDC_HandleTypeDef *)hUsbDeviceFS.pClassData;

    if (hcdc == NULL)
    {
        return USBD_FAIL;
    }
    if (hcdc->TxState != 0U)
    {
        return USBD_BUSY;   /* previous packet still in flight: drop, it's telemetry */
    }

    USBD_CDC_SetTxBuffer(&hUsbDeviceFS, Buf, Len);
    return USBD_CDC_TransmitPacket(&hUsbDeviceFS);
}

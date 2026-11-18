/* USB CDC interface: the F103 enumerates as a virtual COM port and the bytes
 * it receives are handed straight to display_mode.c (same "L F ..." protocol
 * that used to arrive on USART2).  Only used in the USE_USB_CDC build. */
#ifndef __USBD_CDC_IF_H
#define __USBD_CDC_IF_H

#ifdef __cplusplus
extern "C" {
#endif

#include "usbd_cdc.h"

/* Big enough for one USB burst, small enough for 20 KB of RAM. */
#define APP_RX_DATA_SIZE  256U
#define APP_TX_DATA_SIZE  64U

extern USBD_CDC_ItfTypeDef USBD_Interface_fops_FS;

uint8_t CDC_Transmit_FS(uint8_t *Buf, uint16_t Len);
void CDC_RxPoll(void);

#ifdef __cplusplus
}
#endif

#endif /* __USBD_CDC_IF_H */

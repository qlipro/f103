/* USB FS device: one CDC-ACM interface (virtual COM port) used as the display
 * link instead of USART2.  Only compiled in the USE_USB_CDC build. */
#include "usb_device.h"
#include "main.h"
#include "usbd_core.h"
#include "usbd_desc.h"
#include "usbd_cdc.h"
#include "usbd_cdc_if.h"

USBD_HandleTypeDef hUsbDeviceFS;

void MX_USB_DEVICE_Init(void)
{
    if (USBD_Init(&hUsbDeviceFS, &VCP_Desc, USBD_SPEED_FULL) != USBD_OK)
    {
        Error_Handler();
    }
    if (USBD_RegisterClass(&hUsbDeviceFS, &USBD_CDC) != USBD_OK)
    {
        Error_Handler();
    }
    if (USBD_CDC_RegisterInterface(&hUsbDeviceFS, &USBD_Interface_fops_FS) != USBD_OK)
    {
        Error_Handler();
    }
    if (USBD_Start(&hUsbDeviceFS) != USBD_OK)
    {
        Error_Handler();
    }

    /* Real soft disconnect, AFTER the stack is up: an SWD reset (SYSRESETREQ) is
       far too short for the host to notice the DP pull-up drop, so Windows keeps
       the old address/state and opening the COM port fails with "device not
       functioning" until the cable is replugged.  Powering the transceiver down
       for 100 ms makes the host see a genuine detach, then attach. */
    USB->CNTR |= USB_CNTR_PDWN;
    HAL_Delay(200);
    USB->CNTR &= ~USB_CNTR_PDWN;
    HAL_Delay(200);
}

################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (14.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Core/Src/LCD.c \
../Core/Src/aht20.c \
../Core/Src/cmd_process.c \
../Core/Src/cursor.c \
../Core/Src/cursor_global.c \
../Core/Src/display_mode.c \
../Core/Src/dma.c \
../Core/Src/drv8833.c \
../Core/Src/encoder.c \
../Core/Src/font.c \
../Core/Src/gpio.c \
../Core/Src/i2c.c \
../Core/Src/lcd_bench.c \
../Core/Src/main.c \
../Core/Src/mystring.c \
../Core/Src/printf.c \
../Core/Src/rtc.c \
../Core/Src/servo.c \
../Core/Src/spi.c \
../Core/Src/stm32f1xx_hal_msp.c \
../Core/Src/stm32f1xx_it.c \
../Core/Src/syscalls.c \
../Core/Src/sysmem.c \
../Core/Src/system_stm32f1xx.c \
../Core/Src/tim.c \
../Core/Src/usart.c \
../Core/Src/usb_device.c \
../Core/Src/usbd_conf.c \
../Core/Src/usbd_desc.c \
../Core/Src/usbd_cdc_if.c 
OBJS += \
./Core/Src/LCD.o \
./Core/Src/aht20.o \
./Core/Src/cmd_process.o \
./Core/Src/cursor.o \
./Core/Src/cursor_global.o \
./Core/Src/display_mode.o \
./Core/Src/dma.o \
./Core/Src/drv8833.o \
./Core/Src/encoder.o \
./Core/Src/font.o \
./Core/Src/gpio.o \
./Core/Src/i2c.o \
./Core/Src/lcd_bench.o \
./Core/Src/main.o \
./Core/Src/mystring.o \
./Core/Src/printf.o \
./Core/Src/rtc.o \
./Core/Src/servo.o \
./Core/Src/spi.o \
./Core/Src/stm32f1xx_hal_msp.o \
./Core/Src/stm32f1xx_it.o \
./Core/Src/syscalls.o \
./Core/Src/sysmem.o \
./Core/Src/system_stm32f1xx.o \
./Core/Src/tim.o \
./Core/Src/usart.o \
./Core/Src/usb_device.o \
./Core/Src/usbd_conf.o \
./Core/Src/usbd_desc.o \
./Core/Src/usbd_cdc_if.o 

C_DEPS += \
./Core/Src/LCD.d \
./Core/Src/aht20.d \
./Core/Src/cmd_process.d \
./Core/Src/cursor.d \
./Core/Src/cursor_global.d \
./Core/Src/display_mode.d \
./Core/Src/dma.d \
./Core/Src/drv8833.d \
./Core/Src/encoder.d \
./Core/Src/font.d \
./Core/Src/gpio.d \
./Core/Src/i2c.d \
./Core/Src/lcd_bench.d \
./Core/Src/main.d \
./Core/Src/mystring.d \
./Core/Src/printf.d \
./Core/Src/rtc.d \
./Core/Src/spi.d \
./Core/Src/stm32f1xx_hal_msp.d \
./Core/Src/stm32f1xx_it.d \
./Core/Src/syscalls.d \
./Core/Src/sysmem.d \
./Core/Src/system_stm32f1xx.d \
./Core/Src/tim.d \
./Core/Src/usart.d 


# Each subdirectory must supply rules for building sources it contributes
Core/Src/%.o Core/Src/%.su Core/Src/%.cyclo: ../Core/Src/%.c Core/Src/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m3 -std=gnu11 -g3 -DDEBUG -DUSE_HAL_DRIVER -DSTM32F103xB -DUSE_USB_CDC -c -I../Core/Inc -I../Middlewares/ST/STM32_USB_Device_Library/Core/Inc -I../Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Inc -I../Drivers/STM32F1xx_HAL_Driver/Inc -I../Drivers/STM32F1xx_HAL_Driver/Inc/Legacy -I../Drivers/CMSIS/Device/ST/STM32F1xx/Include -I../Drivers/CMSIS/Include -Os -flto -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfloat-abi=soft -mthumb -o "$@"

clean: clean-Core-2f-Src

clean-Core-2f-Src:
	-$(RM) ./Core/Src/LCD.cyclo ./Core/Src/LCD.d ./Core/Src/LCD.o ./Core/Src/LCD.su ./Core/Src/aht20.cyclo ./Core/Src/aht20.d ./Core/Src/aht20.o ./Core/Src/aht20.su ./Core/Src/cmd_process.cyclo ./Core/Src/cmd_process.d ./Core/Src/cmd_process.o ./Core/Src/cmd_process.su ./Core/Src/cursor.cyclo ./Core/Src/cursor.d ./Core/Src/cursor.o ./Core/Src/cursor.su ./Core/Src/cursor_global.cyclo ./Core/Src/cursor_global.d ./Core/Src/cursor_global.o ./Core/Src/cursor_global.su ./Core/Src/dma.cyclo ./Core/Src/dma.d ./Core/Src/dma.o ./Core/Src/dma.su ./Core/Src/drv8833.cyclo ./Core/Src/drv8833.d ./Core/Src/drv8833.o ./Core/Src/drv8833.su ./Core/Src/encoder.cyclo ./Core/Src/encoder.d ./Core/Src/encoder.o ./Core/Src/encoder.su ./Core/Src/font.cyclo ./Core/Src/font.d ./Core/Src/font.o ./Core/Src/font.su ./Core/Src/gpio.cyclo ./Core/Src/gpio.d ./Core/Src/gpio.o ./Core/Src/gpio.su ./Core/Src/i2c.cyclo ./Core/Src/i2c.d ./Core/Src/i2c.o ./Core/Src/i2c.su ./Core/Src/main.cyclo ./Core/Src/main.d ./Core/Src/main.o ./Core/Src/main.su ./Core/Src/mystring.cyclo ./Core/Src/mystring.d ./Core/Src/mystring.o ./Core/Src/mystring.su ./Core/Src/printf.cyclo ./Core/Src/printf.d ./Core/Src/printf.o ./Core/Src/printf.su ./Core/Src/rtc.cyclo ./Core/Src/rtc.d ./Core/Src/rtc.o ./Core/Src/rtc.su ./Core/Src/spi.cyclo ./Core/Src/spi.d ./Core/Src/spi.o ./Core/Src/spi.su ./Core/Src/stm32f1xx_hal_msp.cyclo ./Core/Src/stm32f1xx_hal_msp.d ./Core/Src/stm32f1xx_hal_msp.o ./Core/Src/stm32f1xx_hal_msp.su ./Core/Src/stm32f1xx_it.cyclo ./Core/Src/stm32f1xx_it.d ./Core/Src/stm32f1xx_it.o ./Core/Src/stm32f1xx_it.su ./Core/Src/syscalls.cyclo ./Core/Src/syscalls.d ./Core/Src/syscalls.o ./Core/Src/syscalls.su ./Core/Src/sysmem.cyclo ./Core/Src/sysmem.d ./Core/Src/sysmem.o ./Core/Src/sysmem.su ./Core/Src/system_stm32f1xx.cyclo ./Core/Src/system_stm32f1xx.d ./Core/Src/system_stm32f1xx.o ./Core/Src/system_stm32f1xx.su ./Core/Src/tim.cyclo ./Core/Src/tim.d ./Core/Src/tim.o ./Core/Src/tim.su ./Core/Src/usart.cyclo ./Core/Src/usart.d ./Core/Src/usart.o ./Core/Src/usart.su

.PHONY: clean-Core-2f-Src


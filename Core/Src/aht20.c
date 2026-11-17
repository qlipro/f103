#include "aht20.h"

#define AHT20_ADDRESS 0x70
#define AHT20_TIMEOUT_MS 100U   /* 单次 I2C 传输超时：避免总线被拉死时 HAL_MAX_DELAY 永久卡住 */

static I2C_HandleTypeDef *aht20_hi2c = NULL;

/**
 * @brief  初始化AHT20
 */
HAL_StatusTypeDef AHT20_Init(I2C_HandleTypeDef *i2c)
{
  aht20_hi2c = i2c;

  if (HAL_I2C_IsDeviceReady(i2c, AHT20_ADDRESS, 2, AHT20_TIMEOUT_MS) != HAL_OK)
    {
      return HAL_ERROR;  // 设备没响应，直接返回错误
    }
  uint8_t status = 0;
  HAL_Delay(40);
  if (HAL_I2C_Master_Receive(aht20_hi2c, AHT20_ADDRESS, &status, 1, AHT20_TIMEOUT_MS) != HAL_OK)
  {
    return HAL_ERROR;
  }
  if ((status & 0x08) == 0x00)
  {
    uint8_t sendBuffer[3] = {0xBE, 0x08, 0x00};
    if (HAL_I2C_Master_Transmit(aht20_hi2c, AHT20_ADDRESS, sendBuffer, 3, AHT20_TIMEOUT_MS) != HAL_OK)
    {
      return HAL_ERROR;
    }
  }
  return HAL_OK;
}

/**
 * @brief  获取温度和湿度
 * @param  Temperature: 存储获取到的温度
 * @param  Humidity: 存储获取到的湿度
 * @retval HAL_OK 读取成功；HAL_ERROR 未初始化/通信失败；HAL_BUSY 芯片忙、数据未就绪
 */
HAL_StatusTypeDef AHT20_Read(float *Temperature, float *Humidity)
{
  uint8_t sendBuffer[3] = {0xAC, 0x33, 0x00};
  uint8_t readBuffer[6] = {0};

  if (aht20_hi2c == NULL || Temperature == NULL || Humidity == NULL)
  {
    return HAL_ERROR;
  }

  *Temperature = 0;
  *Humidity = 0;

  if (HAL_I2C_Master_Transmit(aht20_hi2c, AHT20_ADDRESS, sendBuffer, 3, AHT20_TIMEOUT_MS) != HAL_OK)
  {
    return HAL_ERROR;
  }
  HAL_Delay(80);  // 手册要求转换时间 80ms（原 75ms 可能读到忙标志）
  if (HAL_I2C_Master_Receive(aht20_hi2c, AHT20_ADDRESS, readBuffer, 6, AHT20_TIMEOUT_MS) != HAL_OK)
  {
    return HAL_ERROR;
  }

  if ((readBuffer[0] & 0x80) != 0x00)
  {
    return HAL_BUSY;  // 忙标志未清除，本次数据无效
  }

  uint32_t data = 0;
  data = ((uint32_t)readBuffer[3] >> 4) + ((uint32_t)readBuffer[2] << 4) + ((uint32_t)readBuffer[1] << 12);
  *Humidity = data * 100.0f / (1 << 20);

  data = (((uint32_t)readBuffer[3] & 0x0F) << 16) + ((uint32_t)readBuffer[4] << 8) + (uint32_t)readBuffer[5];
  *Temperature = data * 200.0f / (1 << 20) - 50;

  return HAL_OK;
}

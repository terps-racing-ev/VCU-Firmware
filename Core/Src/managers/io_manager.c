#include "cmsis_os.h"
#include "managers/io_manager.h"
#include "main.h"

/* How long each LED stays on before the next one in the cycle lights. */
#define IO_LED_ON_TIME_MS 150U

typedef struct
{
  GPIO_TypeDef *port;
  uint16_t pin;
} IO_Led;

static const IO_Led io_leds[] = {
  { LD1_GPIO_Port, LD1_Pin },
  { LD2_GPIO_Port, LD2_Pin },
  { LD3_GPIO_Port, LD3_Pin },
};

#define IO_LED_COUNT (sizeof(io_leds) / sizeof(io_leds[0]))

int IO_Manager_Init(void)
{
  return HAL_OK;
}

void IO_Manager_Task(void *argument)
{
  (void)argument;

  for (;;)
  {
    for (size_t i = 0U; i < IO_LED_COUNT; i++)
    {
      HAL_GPIO_WritePin(io_leds[i].port, io_leds[i].pin, GPIO_PIN_SET);
      osDelay(IO_LED_ON_TIME_MS);
      HAL_GPIO_WritePin(io_leds[i].port, io_leds[i].pin, GPIO_PIN_RESET);
    }
  }
}

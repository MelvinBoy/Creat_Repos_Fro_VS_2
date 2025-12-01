/*******************************************************************************
*	File: main.c
*******************************************************************************/

#include "string.h"
#include "stdbool.h"
#include "stm32l0xx_hal.h"

/* Kernel includes. */
#include "FreeRTOS.h"
#include "queue.h"
#include "event_groups.h"

#include "Adc.h"
#include "GPIO.h"
#include "Eeprom.h"
#include "hw_defines.h"
#include "Devices.h"

__root const char appl_version[65] = "BMC LEC-iMX8MP 1v6 "__DATE__" (c) ADLINK Technology Inc.\0";


//-----------------------------------------------------------------------------
// Function prototypes
//-----------------------------------------------------------------------------
void SystemClock_Config(void);
extern CmdStatus UART_Init(uint32_t nSpeed);
extern bool IsBootUpd(void);
extern void RestoreBootInfo(void);
extern void SEMA_Init(void);

extern void SMBusProcessTask(void *pvParameters);
extern void PeriodicProcessTask(void *pvParameters);
extern void PowerSequenceTask(void *pvParameters);
extern void StatusLEDTask(void *pvParameters);
extern void getStartupValuesTask(void *pvParameters);
extern void ButtonsTask(void *pvParameters);
extern void PowerButtonTask(void *pvParameters);
extern void waitForBIOS_alive_Task(void *pvParameters);
extern void BlinkingLEDTask(void *pvParameters);
extern void DebouncerTask(void *pvParameters);



/******************************************************************************
*
* Function name : main
* Description   : Start Board Management Controller (BMC)
*
******************************************************************************/
int main( void )
{
  /* Change starting address of vector table if bootloader is present */
  uint32_t *pui32App;
  pui32App = (uint32_t *)FLASH_BASE;
  if(pui32App[1] < 0x08008000)
  {
    SCB->VTOR = (FLASH_BASE + 0x8000);
  }

  /* Configure the system clock to 32 MHz */
  SystemClock_Config();

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* Check for stored data (return from BMC update) */
  if(IsBootUpd()==false)
  {
    /* Initialize all BMC pins */
    GPIO_Init(0);
  }
  else
  {
    /* Initialize without outputs */
    GPIO_Init(1);
    RestoreBootInfo();
  }
  
  /* Initialize EEPROM data */
  EEPROM_Init();

  /* Initialize SEMA variables */
  SEMA_Init();
         
  /* Initialize UART data transfer */
  UART_Init(115200);

  /* Initialize ADC data aquisition */
  ADC_Init();
  
  /* Initialize task processes (check configTOTAL_HEAP_SIZE for new tasks) */
  xTaskCreate( StatusLEDTask, "StatusLED", configMINIMAL_STACK_SIZE,
               (void*) 0x100, tskIDLE_PRIORITY+7, NULL );

  xTaskCreate( PowerSequenceTask, "PowerSequence", configMINIMAL_STACK_SIZE+20,
               (void*) 0x100, tskIDLE_PRIORITY+5, NULL );

  xTaskCreate( SMBusProcessTask, "SMBusProcess", configMINIMAL_STACK_SIZE+40,
               (void*) 0x100, tskIDLE_PRIORITY+4, NULL );

  xTaskCreate( PeriodicProcessTask, "PeriodicProcess", configMINIMAL_STACK_SIZE+20,
               (void*) 0x100, tskIDLE_PRIORITY+3, NULL );

#if X86_PLATFORM
  xTaskCreate( waitForBIOS_alive_Task, "waitForBIOS_alive", configMINIMAL_STACK_SIZE+10,
               (void*) 0x100, tskIDLE_PRIORITY+3, NULL );
#endif

  xTaskCreate( getStartupValuesTask, "getStartupValues", configMINIMAL_STACK_SIZE,
               (void*) 0x100, tskIDLE_PRIORITY+2, NULL );

  xTaskCreate( PowerButtonTask, "PowerButton", configMINIMAL_STACK_SIZE,
               (void*) 0x100, tskIDLE_PRIORITY+2, NULL );

#if X86_PLATFORM
  xTaskCreate( BlinkingLEDTask, "BlinkingLED", configMINIMAL_STACK_SIZE,
               (void*) 0x100, tskIDLE_PRIORITY+2, NULL );
#endif

  xTaskCreate( DebouncerTask, "Debouncer", configMINIMAL_STACK_SIZE,
               (void*) 0x100, tskIDLE_PRIORITY+2, NULL );

  xTaskCreate( ButtonsTask, "Buttons", configMINIMAL_STACK_SIZE,
               (void*) 0x100, tskIDLE_PRIORITY+1, NULL );

  /* Start scheduler */
  vTaskStartScheduler();

  /* If all is well, the scheduler will now be running, and the following
  line will never be reached.  If the following line does execute, then
  there was insufficient FreeRTOS heap memory available for the idle and/or
  timer tasks	to be created.  See the memory management section on the
  FreeRTOS web site for more details. */
  while(1);
}


/*-----------------------------------------------------------*/
void vApplicationMallocFailedHook( void )
{
  /* vApplicationMallocFailedHook() will only be called if
  configUSE_MALLOC_FAILED_HOOK is set to 1 in FreeRTOSConfig.h.  It is a hook
  function that will get called if a call to pvPortMalloc() fails.
  pvPortMalloc() is called internally by the kernel whenever a task, queue,
  timer or semaphore is created.  It is also called by various parts of the
  demo application.  If heap_1.c or heap_2.c are used, then the size of the
  heap available to pvPortMalloc() is defined by configTOTAL_HEAP_SIZE in
  FreeRTOSConfig.h, and the xPortGetFreeHeapSize() API function can be used
  to query the size of free heap space that remains (although it does not
  provide information on how the remaining heap might be fragmented). */
  taskDISABLE_INTERRUPTS();
  for( ;; );
}


/*-----------------------------------------------------------*/
void vApplicationIdleHook( void )
{
  /* vApplicationIdleHook() will only be called if configUSE_IDLE_HOOK is set
  to 1 in FreeRTOSConfig.h.  It will be called on each iteration of the idle
  task.  It is essential that code added to this hook function never attempts
  to block in any way (for example, call xQueueReceive() with a block time
  specified, or call vTaskDelay()).  If the application makes use of the
  vTaskDelete() API function (as this demo application does) then it is also
  important that vApplicationIdleHook() is permitted to return to its calling
  function, because it is the responsibility of the idle task to clean up
  memory allocated by the kernel to any task that has since been deleted. */
}


/*-----------------------------------------------------------*/
void vApplicationStackOverflowHook( TaskHandle_t pxTask, char *pcTaskName )
{
  ( void ) pcTaskName;
  ( void ) pxTask;

  /* Run time stack overflow checking is performed if
  configCHECK_FOR_STACK_OVERFLOW is defined to 1 or 2.  This hook
  function is called if a stack overflow is detected. */
  taskDISABLE_INTERRUPTS();
  for( ;; );
}


/*-----------------------------------------------------------*/
void vApplicationTickHook( void )
{
  /* This function will be called by each tick interrupt if
  configUSE_TICK_HOOK is set to 1 in FreeRTOSConfig.h.  User code can be
  added here, but the tick hook is called from an interrupt context, so
  code must not attempt to block, and only the interrupt safe FreeRTOS API
  functions can be used (those that end in FromISR()). */
}


/**
  * @brief  This function is executed in case of error occurrence.
  * @param  file: The file name as string.
  * @param  line: The line in file as a number.
  * @retval None
  */
void _Error_Handler(char *file, int line)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  while(1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}


#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t* file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     tex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */


/**
  ************************************************************
  *  Configure the system clock as follow :                  *
  *            System Clock source            = PLL (HSI)    *
  *            SYSCLK(Hz)                     = 32000000     *
  *            HCLK(Hz)                       = 32000000     *
  *            AHB Prescaler                  = 1            *
  *            APB1 Prescaler                 = 1            *
  *            APB2 Prescaler                 = 1            *
  *            Flash Latency(WS)              = 1            *
  *            Main regulator output voltage  = Scale1 mode  *
  ************************************************************
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct;
  RCC_ClkInitTypeDef RCC_ClkInitStruct;
  RCC_PeriphCLKInitTypeDef PeriphClkInit;

  /* Enable Power Control clock */
  __HAL_RCC_PWR_CLK_ENABLE();

  /* The voltage scaling allows optimizing the power consumption when the device is
     clocked below the maximum system frequency, to update the voltage scaling value
     regarding system frequency refer to product datasheet.  */
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /* Disable Power Control clock */
  __HAL_RCC_PWR_CLK_DISABLE();

  /* Initializes the CPU, AHB and APB busses clocks */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = 16;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLLMUL_4;
  RCC_OscInitStruct.PLL.PLLDIV = RCC_PLLDIV_2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    _Error_Handler(__FILE__, __LINE__);
  }

  /* Initializes the CPU, AHB and APB busses clocks */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                                |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_1) != HAL_OK)
  {
    _Error_Handler(__FILE__, __LINE__);
  }

  PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_I2C1;
  PeriphClkInit.I2c1ClockSelection = RCC_I2C1CLKSOURCE_PCLK1;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
  {
    _Error_Handler(__FILE__, __LINE__);
  }

  /* Configure the Systick interrupt time */
  HAL_SYSTICK_Config(HAL_RCC_GetHCLKFreq()/1000);

  /* Configure the Systick */
  HAL_SYSTICK_CLKSourceConfig(SYSTICK_CLKSOURCE_HCLK);

  /* SysTick_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(SysTick_IRQn, 0, 0);
}

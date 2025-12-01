/*******************************************************************************
*	File: PowerStates.c
*******************************************************************************/

/* STM32 includes */
#include "stm32l0xx_hal.h"

/* FreeRTOS includes */
#include "FreeRTOS.h"
#include "event_groups.h"
#include "queue.h"

/* Driver files */
#include "SemaDef.h"
#include "Gpio.h"
#include "Eeprom.h"
#include "Utility.h"

/* Board files */
#include "Devices.h"
#include "hw_defines.h"


//-----------------------------------------------------------------------------
// Global Variables
//-----------------------------------------------------------------------------
QueueHandle_t g_QueuePowerChange;
extern QueueHandle_t g_StatusLEDQueue;
extern QueueHandle_t g_PowerButtonQueue;


//-----------------------------------------------------------------------------
// Function prototypes
//-----------------------------------------------------------------------------
void ProcessPowerState(void);
extern void StartPeriodic(void);
extern void StopPeriodic(void);
extern void initBoard_Temp(void);


/*------------------------------------------------------------------------------
|	SetLVDS: Set LVDS power
|------------------------------------------------------------------------------*/
void SetLVDS(uint8_t pwron)
{
//  if(pwron)
//  {
//    GPIO_write(BMC_LVDS_VDDEN, GPIO_HIGH);
//    GPIO_write(BMC_BKLT_EN, GPIO_HIGH);
//  }
//  else
//  {
//    GPIO_write(BMC_LVDS_VDDEN, GPIO_LOW);
//    GPIO_write(BMC_BKLT_EN, GPIO_LOW);
//  }
}


/*------------------------------------------------------------------------------
|	g_tbCarrierSDCard: Boot table for carrier SD Card
|------------------------------------------------------------------------------*/
uint8_t g_tbCarrierSDCard[][0x02] =
{
  {BOOT_MODE3,    0x00},
  {BOOT_MODE2,    0x00},
  {BOOT_MODE1,    0x01},
  {BOOT_MODE0,    0x01},
};

/*------------------------------------------------------------------------------
|	g_tbCarrierSPI: Boot table for carrier SPI
|------------------------------------------------------------------------------*/
uint8_t g_tbCarrierSPI[][0x02] =
{
  {BOOT_MODE3,    0x01},
  {BOOT_MODE2,    0x00},
  {BOOT_MODE1,    0x00},
  {BOOT_MODE0,    0x00},
};

/*------------------------------------------------------------------------------
|	g_tbModuleMMC: Boot table for Module eMMC Flash
|------------------------------------------------------------------------------*/
uint8_t g_tbModuleMMC[][0x02] =
{
  {BOOT_MODE3,    0x00},
  {BOOT_MODE2,    0x00},
  {BOOT_MODE1,    0x01},
  {BOOT_MODE0,    0x00},
};

/*------------------------------------------------------------------------------
|	g_tbBootDisable: Disable boot straps
|------------------------------------------------------------------------------*/
uint8_t g_tbBootDisable[][0x02] =
{
  {BOOT_MODE3,    0x00},
  {BOOT_MODE2,    0x00},
  {BOOT_MODE1,    0x00},
  {BOOT_MODE0,    0x00},
};

/*------------------------------------------------------------------------------
|	g_tbOthers: Boot table for Others
|------------------------------------------------------------------------------*/
uint8_t g_tbOthers[][0x02] =
{
  {BOOT_MODE3,    0x01},
  {BOOT_MODE2,    0x00},
  {BOOT_MODE1,    0x00},
  {BOOT_MODE0,    0x01},
};

/*------------------------------------------------------------------------------
|	g_tbRECOV: Boot table for USB serial download mode
|------------------------------------------------------------------------------*/
uint8_t g_tbRECOV[][0x02] =
{
  {BOOT_MODE3,    0x00},
  {BOOT_MODE2,    0x00},
  {BOOT_MODE1,    0x00},
  {BOOT_MODE0,    0x01},
};



/*------------------------------------------------------------------------------
|	ExecuteBootTable: Helper function for SetBootStraps
|------------------------------------------------------------------------------*/
void ExecuteBootTable(uint8_t* pData, uint8_t bLen)
{
  for(uint8_t bCount = 0x00; bCount < bLen / 0x02; bCount++)
  {
    GPIO_write(pData[bCount * 0x02],  pData[(bCount * 0x02) + 0x01]);
  }
}

/*------------------------------------------------------------------------------
|	SetBootStraps: Set boot device
|------------------------------------------------------------------------------*/
void SetBootStraps(void)
{
  uint8_t bBootSrc = 0x00;

  if(!GPIO_read(BMC_1P8_FORCE_RECOV_L))
  {
    ExecuteBootTable((uint8_t*)g_tbRECOV, sizeof(g_tbRECOV));
  }
  else
  {
    for(uint8_t bCount = 0x00; bCount < 0x03; bCount++)
    {
      if(GPIO_read(BOOT_SEL0 + bCount))
      {
        bBootSrc += 1 << bCount;
      }
    }

    switch(bBootSrc)
    {
      case 0x01:
      {
        ExecuteBootTable((uint8_t*)g_tbCarrierSDCard, sizeof(g_tbCarrierSDCard)); //CarrierSDCard
      }
      break;
      
      case 0x03:
      {
        ExecuteBootTable((uint8_t*)g_tbCarrierSPI, sizeof(g_tbCarrierSPI)); //Carrier SPI
      }
      break;   

      case 0x06:
      {
        ExecuteBootTable((uint8_t*)g_tbModuleMMC, sizeof(g_tbModuleMMC)); //module eMMC
      }
      break;
      
      default:
      {
        ExecuteBootTable((uint8_t*)g_tbOthers, sizeof(g_tbOthers));
      }
      break;
    }
  }  
}


/*******************************************************************************
*	Function: PowerSequenceTask
*     Desc: Main entry for Power Sequence task
*
*******************************************************************************/
void PowerSequenceTask(void *pvParameters)
{
  PowerState old_Powerstate = (PowerState)0xff;
  g_QueuePowerChange = xQueueCreate(0x01, sizeof(unsigned long));
  
  g_stSemaInfo.PowerState = POWERUP;
  g_stSemaInfo.PowerMode = AT_MODE_NO_SBY;  
  g_stSemaInfo.ReadyForPowerchange = 1;

  // Allow tasks with lower priority to start before continue
  vTaskDelay(pdMS_TO_TICKS(10));

  /* Power State Sequencer */
  while(1)
  {
    // Change the Power States
    while(g_stSemaInfo.PowerState != old_Powerstate)
    {
      old_Powerstate = g_stSemaInfo.PowerState;
      ProcessPowerState();
    }

    // Wait for power change event
    uint32_t nRecv = 0;
    xQueueReceive(g_QueuePowerChange, &nRecv, portMAX_DELAY );
    g_stSemaInfo.ReadyForPowerchange = 0;
  }
}



/*******************************************************************************
*
*	Function: ProcessPowerState
*     Desc: Execute power state changes
*
*******************************************************************************/
void ProcessPowerState(void)
{
  uint32_t signals;

  switch(g_stSemaInfo.PowerState)
  {
    /* ==================== Systemstate ==================== */
    case POWERUP:
    { //echo mem > /sys/power/state 
      // turn-on STATUS-LED
      if(!g_stSemaInfo.LED_in_use) 
        GPIO_write(BMC_STATUS, LED_ON);   // turn-on STATUS-LED

      // Check Input voltage: BMC_VIN
      while(!waitForVoltage(BMC_VIN, 5000))
      {
        g_stSemaInfo.ExceptionCode = NO_VIN;
        xQueueSendToFront(g_StatusLEDQueue, (uint32_t*)&g_stSemaInfo.ExceptionCode, pdFALSE);
      }

      // Check Signal: VIN_PWR_BAD_L_BMC
      while(!waitForSignal(VIN_PWR_BAD_L_BMC, 1, 5000))
      {
        g_stSemaInfo.ExceptionCode = NO_VIN;
        xQueueSendToFront(g_StatusLEDQueue, (uint32_t*)&g_stSemaInfo.ExceptionCode, pdFALSE);
      }
      
      SetBootStraps();

      // Check Signal: PMIC_ON_REQ_B
//      while(!waitForSignal(PMIC_ON_REQ_B, 1, 1000))
//      {
//        GPIO_write(iMX_PWRBTNn, 0);
//        vTaskDelay(pdMS_TO_TICKS(600));
//        g_stSemaInfo.ExceptionCode = NO_PWRON_REQ;
//        xQueueSendToFront(g_StatusLEDQueue, (uint32_t*)&g_stSemaInfo.ExceptionCode, pdFALSE);
//      }
       
//      GPIO_write(iMX_PWRBTNn, 1);      
      /* Check for return from BMC update */
      if(IsBootUpd() == false)
      {
        // Trigger Power Button (actually no need to trigger)
        GPIO_write(iMX_PWRBTNn, 0);
      }
      // Check Signal: PMIC on request

      GPIO_write(iMX_PWRBTNn, 1);  
      GPIO_write(SYS_nRST, 1);
      // Power on by PMIC
      GPIO_write(PMIC_ON_B, 1); //B12
      // Wait 30ms
      vTaskDelay(pdMS_TO_TICKS(30));

/*
      // check all internal Voltages (except PMIC_5V which is enabled later)
      uint8_t voltage_test[NUM_OF_ADCHANNELS];      
      voltage_test[1]=BMC_VIN; voltage_test[2]=0xff;
      uint8_t i=1;
      while(voltage_test[i]<0xff && waitForVoltage((ADChannels)voltage_test[i], 1000)) i++;

      if(g_stSemaInfo.PowerState != POWERUP)
        break;
      else if(voltage_test[i]<0xff)    // voltage failure?   
      {
        g_stSemaInfo.ExceptionCode = (ErrorCode)(voltage_test[i]+1);
        xQueueSendToFront(g_StatusLEDQueue, (uint32_t*)&g_stSemaInfo.ExceptionCode, pdFALSE);
        g_stSemaInfo.PowerRestart = (PowerRestartEvent)(voltage_test[i]+1);
        g_stSemaInfo.PowerState = REPOWERUP;
        break;
      }
*/  
      // Check Signal: Wait for POR_B_BMC
//      if(!waitForSignal(POR_B_BMC, 1, 500))
      if(!waitForSignal(POR_B_BMC, 1, 5000))        
      { 
        g_stSemaInfo.ExceptionCode = NO_POR_B_BMC;
        xQueueSendToFront(g_StatusLEDQueue, (uint32_t*)&g_stSemaInfo.ExceptionCode, pdFALSE);
        g_stSemaInfo.PowerRestart = PR_POR_B_BMC;
        g_stSemaInfo.PowerState = REPOWERUP;
        break;
      }

      // Wait 3ms before carrier is powered on
      vTaskDelay(pdMS_TO_TICKS(3));
      
      GPIO_write(BMC_1P8_CARRIER_PWR_ON, 1);
      GPIO_write(BMC_1P8_CARRIER_STBY_L, 1);
      vTaskDelay(pdMS_TO_TICKS(200));
      
      // Check Input voltage: BMC_SYSRST-L
      while(!waitForSignal(BMC_SYSRST_L, 1, 5000))
      {
        GPIO_write_Toggle(BMC_STATUS);
        g_stSemaInfo.ExceptionCode = NO_PWRON_REQ;
        xQueueSendToFront(g_StatusLEDQueue, (uint32_t*)&g_stSemaInfo.ExceptionCode, pdFALSE);
      }  
      GPIO_write(POR_B_OUT, 1);      
      GPIO_write(BMC_1P8_RESET_OUT_L, 1);

      if(g_stSemaInfo.PowerState != POWERUP)
        break;

      // Now we are in S0 state
      g_stSemaInfo.PowerState = S0STATE;
    }
    break;

    /* ==================== Systemstate ==================== */
    case S0STATE:
    { uart_PrtString("case S0STATE\r\n");
      if(!g_stSemaInfo.LED_in_use) GPIO_write(BMC_STATUS, LED_OFF);

//      uart_PrtString("g_stSemaInfo.SystemRestart=");
//      print_Hex(g_stSemaInfo.SystemRestart,1);
      
      // Pre-set Systemrestart value in case of a sudden shutdown
      if(g_stSemaInfo.SystemRestart == CRIT_TEMP
        || g_stSemaInfo.SystemRestart == POWER_DOWN
        || g_stSemaInfo.SystemRestart == UNKNOWN)
      { //uart_PrtString("=>Save: POWER_LOSS at S0STATE\n");
        // Create POWER_LOSS event in EEPROM
        uint8_t Event = POWER_LOSS;
        EEPROMWriteSEMAVar(GET_STRUCT_OFFSET(g_pstSemaEEVar, SysRestart_EE), (uint8_t*)&Event, 0x01);
      }

      #if BOOTCOUNT
        uart_PrtString("S0STATE: BootCount+1 = ");      
        uint32_t Boots = g_pstSemaEEVar->BootCount + 0x01;
        EEPROMWriteSEMAVar(GET_STRUCT_OFFSET(g_pstSemaEEVar, BootCount), (uint8_t*)&Boots, 0x04);
        print_Dec(g_pstSemaEEVar->BootCount,1);
      #endif

      // Enable S0 output pins
//      GPIOOutputEnable(BMC_LVDS_VDDEN);
//      GPIOOutputEnable(BMC_BKLT_EN);
      // set LVDS Backlight & Power
//      GPIO_write(BMC_LVDS_VDDEN, (g_pstSemaEEVar->BmcConfig & VDDEN) ? GPIO_HIGH : GPIO_LOW);   // set LVDS Power
//      GPIO_write(BMC_BKLT_EN, (g_pstSemaEEVar->BmcConfig & BKLTEN) ? GPIO_HIGH : GPIO_LOW);   // set Backlight Power

      // Check for return from bootloader
      if(IsBootUpd() == false)
      {
        // Load Power-up watchdog
        g_stSemaInfo.WDTRuntime = g_pstSemaEEVar->WDTPowerUp;   // double reloaded? -> check after BMC update
      }
      else
      {
        // Clear bootloader flag
        ClearBootInfo();
      }

      // Init Board temperature sensor
      initBoard_Temp();

      // Start counters
      StartPeriodic();
    }
    break;

    /* ==================== Systemstate ==================== */
    case RESET_CYCLE:
    {
      if(!g_stSemaInfo.LED_in_use) GPIO_write(BMC_STATUS, LED_ON);    // turn-on STATUS-LED

      ExecuteBootTable((uint8_t*)g_tbBootDisable, sizeof(g_tbBootDisable));

      // Activate Reset
      GPIO_write(SYS_nRST, 0);
      GPIO_write(BMC_1P8_RESET_OUT_L, 0);
      GPIO_write(POR_B_OUT, 0); 
      
      // Power-off carrier
      GPIO_write(BMC_1P8_CARRIER_STBY_L, 0);
      GPIO_write(BMC_1P8_CARRIER_PWR_ON, 0);    
      GPIO_write(PMIC_ON_B, 0);
      vTaskDelay(pdMS_TO_TICKS(200));//AVA-1000 project need change this delay time to 8000.

      // Re-power the system
//      GPIO_write(SYS_nRST, 1);
      g_stSemaInfo.PowerState = POWERUP;
    }
    break;

    /* ==================== Systemstate ==================== */
    case SHUTDOWN:
    {
      if(!g_stSemaInfo.LED_in_use) GPIO_write(BMC_STATUS, LED_ON);    // turn-on STATUS-LED

      ExecuteBootTable((uint8_t*)g_tbBootDisable, sizeof(g_tbBootDisable));

//      SetLVDS(0);

      GPIO_write(SYS_nRST, 0);
      GPIO_write(BMC_1P8_RESET_OUT_L, 0);

      while(!waitForSignal(POR_B_BMC, 0, 5000))
      {
        g_stSemaInfo.ExceptionCode = NO_POR_B_BMC;
        xQueueSendToFront(g_StatusLEDQueue, (uint32_t*)&g_stSemaInfo.ExceptionCode, pdFALSE);
      }
      GPIO_write(POR_B_OUT, 0); 
      // Power-off carrier
      GPIO_write(BMC_1P8_CARRIER_STBY_L, 0);
      GPIO_write(BMC_1P8_CARRIER_PWR_ON, 0);
      GPIO_write(PMIC_ON_B, 0);
      
      g_stSemaInfo.PowerState = S5STATE;
    }
    break;

    /* ==================== Systemstate ==================== */
    case REPOWERUP:
    {
      if(!g_stSemaInfo.LED_in_use) GPIO_write(BMC_STATUS, LED_ON);    // turn-on STATUS-LED

      ExecuteBootTable((uint8_t*)g_tbBootDisable, sizeof(g_tbBootDisable));

      // Activate Reset
      GPIO_write(SYS_nRST, 0);
      GPIO_write(BMC_1P8_RESET_OUT_L, 0);
      GPIO_write(POR_B_OUT, 0); 
      // Power-off carrier
      GPIO_write(BMC_1P8_CARRIER_STBY_L, 0);
      GPIO_write(BMC_1P8_CARRIER_PWR_ON, 0);
      GPIO_write(PMIC_ON_B, 0);
      vTaskDelay(pdMS_TO_TICKS(3000));
            
      // Re-power the system
      g_stSemaInfo.PowerState = POWERUP;
    }
    break;

    /* ==================== Systemstate ==================== */
    case POWER_CYCLE:
    {
      if(!g_stSemaInfo.LED_in_use) GPIO_write(BMC_STATUS, LED_ON);    // turn-on STATUS-LED

      ExecuteBootTable((uint8_t*)g_tbBootDisable, sizeof(g_tbBootDisable));
      GPIO_write(POR_B_OUT, 0); 
      // Activate Reset
      GPIO_write(SYS_nRST, 0);
      GPIO_write(BMC_1P8_RESET_OUT_L, 0);

      // PMIC off
      GPIO_write(PMIC_ON_B, 0);

//      GPIO_write(BMC_BKLT_EN, 0);
//      GPIO_write(BMC_LVDS_VDDEN, 0);

      // Power-off carrier
      GPIO_write(BMC_1P8_CARRIER_STBY_L, 0);
      GPIO_write(BMC_1P8_CARRIER_PWR_ON, 0);

      if(!g_stSemaInfo.LED_in_use) GPIO_write(BMC_STATUS, LED_OFF);    // turn-on STATUS-LED
      vTaskDelay(pdMS_TO_TICKS(4000));

      // Re-power the system
      g_stSemaInfo.PowerState = POWERUP;
    }
    break;

    /* ==================== Systemstate ==================== */
    case S3STATE:
    {
      if(GPIO_read(PMIC_SLEEP_BMC))
      {
        if(!g_stSemaInfo.LED_in_use) GPIO_write(BMC_STATUS, LED_OFF);    // turn-off STATUS-LED

        // Stop counters
        StopPeriodic();

        // Disable S0 output pins
//        GPIOOutputTriState(BMC_LVDS_VDDEN);
//        GPIOOutputTriState(BMC_BKLT_EN);
//
//        uint32_t val[4];
//        val[0] = GPIO_read(PMIC_ON_REQ_B);
//        val[1] = GPIO_read(PMIC_SLEEP_BMC);
//        val[2] = GPIO_read(BMC_SYSRST_L);
      }
      else
      {
        // Re-power the system
        g_stSemaInfo.PowerState = POWERUP;
      }
    }
    break;

    /* ==================== Systemstate ==================== */
    case S5STATE:
    {
      if(!g_stSemaInfo.LED_in_use) GPIO_write(BMC_STATUS, LED_OFF);    // turn-off STATUS-LED

      // Stop counters
      StopPeriodic();

      // Disable S0 output pins
//      GPIOOutputTriState(BMC_LVDS_VDDEN);
//      GPIOOutputTriState(BMC_BKLT_EN);

      // Save Restart Event
      if(g_stSemaInfo.SystemRestart != CRIT_TEMP)
      {
        g_stSemaInfo.SystemRestart = POWER_DOWN;
        EEPROMWriteSEMAVar(GET_STRUCT_OFFSET(g_pstSemaEEVar, SysRestart_EE), (uint8_t*)&g_stSemaInfo.SystemRestart, 0x01);
      }

      // Wake by BMC enabled?
      if(g_stSemaInfo.PButton_timer)
      {
        // Start timer for Wake-up
        signals = g_stSemaInfo.PButton_timer;
        xQueueSendToFront(g_PowerButtonQueue, &signals, pdFALSE);
      }
    }
    break;
  }
  g_stSemaInfo.ReadyForPowerchange = 0x01;
}



/*******************************************************************************
* Description 	: Callback function for GPIO interrupt
*******************************************************************************/
void fxnPMIC_ON_REQ_B(void)
{
  if(g_stSemaInfo.PowerState == S0STATE)
  {
    g_stSemaInfo.PowerState = SHUTDOWN;

    BaseType_t xResult = xQueueSendToFrontFromISR(g_QueuePowerChange, (uint32_t*)&g_stSemaInfo.PowerState, pdFALSE);
    if(xResult != pdFAIL)
    {
      portYIELD_FROM_ISR( pdFALSE );
    }
  }
}

/*******************************************************************************
* Description 	: Callback function for GPIO interrupt
*******************************************************************************/
void fxnVIN_PWR_BAD_L_BMC(void)
{
  if(g_stSemaInfo.PowerState == S0STATE)
  {
    g_stSemaInfo.PowerState = POWER_CYCLE;
    g_stSemaInfo.ExceptionCode = NO_VIN;
    g_stSemaInfo.SystemRestart = DROP_VMAIN;
    xQueueSendToFrontFromISR(g_StatusLEDQueue, (uint32_t*)&g_stSemaInfo.ExceptionCode, pdFALSE);
    BaseType_t xResult = xQueueSendToFrontFromISR(g_QueuePowerChange, (uint32_t*)&g_stSemaInfo.PowerState, pdFALSE);
    if(xResult != pdFAIL)
    {
      portYIELD_FROM_ISR( pdFALSE );
    }
  }
}

/*******************************************************************************
* Description 	: Callback function for GPIO interrupt
*******************************************************************************/
void fxnPOR_B_BMC(void)
{
  if(g_stSemaInfo.PowerState == S0STATE)
  {
    g_stSemaInfo.PowerState = POWER_CYCLE;
    g_stSemaInfo.ExceptionCode = NO_POR_B_BMC;
    g_stSemaInfo.SystemRestart = PWR_FAIL;
    xQueueSendToFrontFromISR(g_StatusLEDQueue, (uint32_t*)&g_stSemaInfo.ExceptionCode, pdFALSE);
    BaseType_t xResult = xQueueSendToFrontFromISR(g_QueuePowerChange, (uint32_t*)&g_stSemaInfo.PowerState, pdFALSE);
    if(xResult != pdFAIL)
    {
      portYIELD_FROM_ISR( pdFALSE );
    }
  }
}

/*******************************************************************************
* Description 	: Callback function for GPIO interrupt
*******************************************************************************/
void fxnPMIC_SLEEP_BMC(void)
{ 
  //return; //iMX8Mplus do notthing
  if(g_stSemaInfo.PowerState == S0STATE)
  { 
//    uart_PrtString("(A6)PMIC_SLEEP_BMC change: S0 to S3\r\n");    
//    if(GPIO_read(PMIC_SLEEP_BMC))
//      uart_PrtString("(A6)PMIC_SLEEP_BMC_S0=1\r\n");
//    else
//      uart_PrtString("(A6)PMIC_SLEEP_BMC_S0=0\r\n");    

  /*====================================================
    CARRIER_STBY# Signal status in each power state:
    S0: HIGH
    S3: LOW
    S5: LOW
    ====================================================*/
    GPIO_write(BMC_1P8_CARRIER_STBY_L, 0);

    g_stSemaInfo.PowerState = S3STATE;
    BaseType_t xResult = xQueueSendToFrontFromISR(g_QueuePowerChange, (uint32_t*)&g_stSemaInfo.PowerState, pdFALSE);
    if(xResult != pdFAIL)
    {
      portYIELD_FROM_ISR( pdFALSE );
    }
  }
  else if(g_stSemaInfo.PowerState == S3STATE)
  {
    g_stSemaInfo.PowerState = POWERUP;
    BaseType_t xResult = xQueueSendToFrontFromISR(g_QueuePowerChange, (uint32_t*)&g_stSemaInfo.PowerState, pdFALSE);
    if(xResult != pdFAIL)
    {
      portYIELD_FROM_ISR( pdFALSE );
    }
  }
}

/*******************************************************************************
* Description 	: Callback function for GPIO interrupt
*******************************************************************************/
void fxnWDOG_B(void)
{
  if(g_stSemaInfo.PowerState == S0STATE)
  { uart_PrtString("SW_RESET\r\n");
    g_stSemaInfo.SystemRestart = SW_RESET;
    g_stSemaInfo.PowerState = RESET_CYCLE;
    BaseType_t xResult = xQueueSendToFrontFromISR(g_QueuePowerChange, (uint32_t*)&g_stSemaInfo.PowerState, pdFALSE);
    if(xResult != pdFAIL)
    {
      portYIELD_FROM_ISR( pdFALSE );
    }
  }
}

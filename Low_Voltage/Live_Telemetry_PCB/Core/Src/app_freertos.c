/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : app_freertos.c
  * Description        : FreeRTOS applicative file
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "app_freertos.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "can_types.h"
#include "can_bus.h"
#include "rs485_bus.h"
#include "radio_bus.h"
#include <string.h>
#include "telemetry_blackboard.h"
#include "config_parser.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
typedef struct {
    uint8_t  bus;
    uint16_t len;
    uint8_t  data[RS485_BUF_SIZE]; /* 252 bytes fits both RS-485 (252) and Radio (100) */
} SerialRxMsg_t;
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN Variables */
osMessageQueueId_t serialRxQueueHandle;
const osMessageQueueAttr_t serialRxQueue_attributes = {
  .name = "serialRxQueue"
};

/* USER CODE END Variables */
/* Definitions for defaultTask */
osThreadId_t defaultTaskHandle;
const osThreadAttr_t defaultTask_attributes = {
  .name = "defaultTask",
  .priority = (osPriority_t) osPriorityNormal,
  .stack_size = 128 * 4
};
/* Definitions for canRxTask */
osThreadId_t canRxTaskHandle;
const osThreadAttr_t canRxTask_attributes = {
  .name = "canRxTask",
  .priority = (osPriority_t) osPriorityHigh,
  .stack_size = 512 * 4
};
/* Definitions for canTxTask */
osThreadId_t canTxTaskHandle;
const osThreadAttr_t canTxTask_attributes = {
  .name = "canTxTask",
  .priority = (osPriority_t) osPriorityAboveNormal,
  .stack_size = 512 * 4
};
/* Definitions for rs485TxTask */
osThreadId_t rs485TxTaskHandle;
const osThreadAttr_t rs485TxTask_attributes = {
  .name = "rs485TxTask",
  .priority = (osPriority_t) osPriorityNormal,
  .stack_size = 512 * 4
};
/* Definitions for radioTxTask */
osThreadId_t radioTxTaskHandle;
const osThreadAttr_t radioTxTask_attributes = {
  .name = "radioTxTask",
  .priority = (osPriority_t) osPriorityNormal,
  .stack_size = 512 * 4
};
/* Definitions for serialRxTask */
osThreadId_t serialRxTaskHandle;
const osThreadAttr_t serialRxTask_attributes = {
  .name = "serialRxTask",
  .priority = (osPriority_t) osPriorityNormal,
  .stack_size = 512 * 4
};
/* Definitions for ina237Task */
osThreadId_t ina237TaskHandle;
const osThreadAttr_t ina237Task_attributes = {
  .name = "ina237Task",
  .priority = (osPriority_t) osPriorityBelowNormal,
  .stack_size = 256 * 4
};
/* Definitions for canRxQueue */
osMessageQueueId_t canRxQueueHandle;
const osMessageQueueAttr_t canRxQueue_attributes = {
  .name = "canRxQueue"
};

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN FunctionPrototypes */

/* USER CODE END FunctionPrototypes */

/* USER CODE BEGIN 4 */
void vApplicationStackOverflowHook(xTaskHandle xTask, char *pcTaskName)
{
   /* Run time stack overflow checking is performed if
   configCHECK_FOR_STACK_OVERFLOW is defined to 1 or 2. This hook function is
   called if a stack overflow is detected. */
}
/* USER CODE END 4 */

/**
  * @brief  FreeRTOS initialization
  * @param  None
  * @retval None
  */
void MX_FREERTOS_Init(void) {
  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */
  if (Blackboard_Init() != BB_OK) {
    Error_Handler();
  }
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */
  /* creation of canRxQueue */
  canRxQueueHandle = osMessageQueueNew (64, sizeof(CanFrame_t), &canRxQueue_attributes);

  /* USER CODE BEGIN RTOS_QUEUES */
  serialRxQueueHandle = osMessageQueueNew(16, sizeof(SerialRxMsg_t), &serialRxQueue_attributes);
  /* add queues, ... */
  /* USER CODE END RTOS_QUEUES */
  /* creation of defaultTask */
  defaultTaskHandle = osThreadNew(StartDefaultTask, NULL, &defaultTask_attributes);

  /* creation of canRxTask */
  canRxTaskHandle = osThreadNew(StartCanRxTask, NULL, &canRxTask_attributes);

  /* creation of canTxTask */
  canTxTaskHandle = osThreadNew(StartCanTxTask, NULL, &canTxTask_attributes);

  /* creation of rs485TxTask */
  rs485TxTaskHandle = osThreadNew(StartRs485TxTask, NULL, &rs485TxTask_attributes);

  /* creation of radioTxTask */
  radioTxTaskHandle = osThreadNew(StartRadioTxTask, NULL, &radioTxTask_attributes);

  /* creation of serialRxTask */
  serialRxTaskHandle = osThreadNew(StartSerialRxTask, NULL, &serialRxTask_attributes);

  /* creation of ina237Task */
  ina237TaskHandle = osThreadNew(StartIna237Task, NULL, &ina237Task_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  /* add threads, ... */
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

}
/* USER CODE BEGIN Header_StartDefaultTask */
/**
* @brief Function implementing the defaultTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartDefaultTask */
void StartDefaultTask(void *argument)
{
  /* USER CODE BEGIN defaultTask */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END defaultTask */
}

/* USER CODE BEGIN Header_StartCanRxTask */
/**
* @brief Function implementing the canRxTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartCanRxTask */
void StartCanRxTask(void *argument)
{
  /* USER CODE BEGIN canRxTask */
  int err = CAN_Bus_Init();
  if (err != CAN_BUS_OK)
  {
    Error_Handler();
  }
  osThreadFlagsSet(canTxTaskHandle, CAN_INIT_DONE_FLAG);

  CanFrame_t frame;

  /* Infinite loop */
  for(;;)
  {
    /* 1. Block here (0% CPU) until the ISR drops a frame in the queue */
    if (osMessageQueueGet(canRxQueueHandle, &frame, NULL, osWaitForever) != osOK) {
        continue;
    }

    /* 2. Translate raw CAN ID -> blackboard slot index + urgent flags */
    const CanSignalDef_t *def = NULL;
    int cfg_status = Config_LookupCanId(frame.bus, frame.id, &def);

    if (cfg_status == CFG_OK && def != NULL) {
        Blackboard_UpdateSlot(def->msg_id, frame.data, frame.dlc, def->flag_change);
    }
    /* Optional for later: log or increment a counter if cfg_status < CFG_ERR_NOT_FOUND */
  }
  /* USER CODE END canRxTask */
}

/* USER CODE BEGIN Header_StartCanTxTask */
/**
* @brief Function implementing the canTxTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartCanTxTask */
void StartCanTxTask(void *argument)
{
  /* USER CODE BEGIN canTxTask */

  /* Block until StartCanRxTask finishes CAN_Bus_Init() */
  osThreadFlagsWait(CAN_INIT_DONE_FLAG, osFlagsWaitAll, osWaitForever);
  
  const CanTxDef_t *tx_table = NULL;
  uint16_t tx_count = 0U;

  /* Get the list of all messages to be transmitted on CAN */
  if (Config_GetCanTxTable(&tx_table, &tx_count) != CFG_OK || tx_table == NULL) {
      /* TODO: Handle missing/invalid config */
      osThreadExit();
  }

  if (tx_count > MAX_CAN_TX_ENTRIES) {
      tx_count = MAX_CAN_TX_ENTRIES;
  }

  uint32_t next_due_ms[MAX_CAN_TX_ENTRIES];
  uint32_t now = osKernelGetTickCount();
  for (uint16_t i = 0U; i < tx_count; i++) {
      next_due_ms[i] = now + tx_table[i].period_ms;
  }

  /* Infinite loop */
  for(;;)
  {
    /*Get Current Time */
    now = osKernelGetTickCount();
    uint32_t sleep_ms = osWaitForever;

    /* Iterate through each possible outbound CAN message */
    for (uint16_t i = 0U; i < tx_count; i++) {
        const CanTxDef_t *def = &tx_table[i];
        /* Check if this message is critical (i.e. must send immediately on change) 
           and has had a value change */
        uint8_t is_dirty = def->send_on_change ?
          Blackboard_CheckAndClearDirty(def->msg_id, BB_BUS_CAN) : 0U;
        
        /* Check if the timeout on this CAN message has expired */
        uint8_t is_due = (def->period_ms > 0U) && ((int32_t)(now - next_due_ms[i]) >= 0);

        if (is_dirty || is_due) {
            CanFrame_t frame = {0};
            uint8_t read_len = 0U;

            /* Read value from the blackboard */
            BbSlotMeta_t meta;
            int read_error = Blackboard_GetSlot(def->msg_id,
              &meta,
              frame.data,
              sizeof(frame.data));
            if (read_error == BB_OK) {
                frame.bus = def->bus;
                frame.id  = def->can_id;
                frame.dlc = (def->dlc <= 8U) ? def->dlc : read_len;

                int tx_err = CAN_Bus_Send(&frame);
                if (tx_err != CAN_BUS_OK) {
                    /* TODO: Add error handling / retry if TX_FULL */
                    continue;
                }
            }
            else {
              /* TODO: Add error handling */
              continue;
            }

            /* Update when the message must next be sent */
            if (def->period_ms > 0U) {
                next_due_ms[i] = now + def->period_ms;
            }
        }

        /* Track earliest upcoming periodic deadline */
        if (def->period_ms > 0U) {
            int32_t remaining = (int32_t)(next_due_ms[i] - now);
            uint32_t wait = (remaining > 0) ? (uint32_t)remaining : 0U;
            if (wait < sleep_ms) {
                sleep_ms = wait;
            }
        }
    }

    /* Wake immediately on BB_BUS_CAN flag, or on the next periodic timeout */
    (void)osThreadFlagsWait(BB_BUS_CAN, osFlagsWaitAny, sleep_ms);
  }
  /* USER CODE END canTxTask */
}

/* USER CODE BEGIN Header_StartRs485TxTask */
/**
* @brief Function implementing the rs485TxTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartRs485TxTask */
void StartRs485TxTask(void *argument)
{
  /* USER CODE BEGIN rs485TxTask */
  
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END rs485TxTask */
}

/* USER CODE BEGIN Header_StartRadioTxTask */
/**
* @brief Function implementing the radioTxTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartRadioTxTask */
void StartRadioTxTask(void *argument)
{
  /* USER CODE BEGIN radioTxTask */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END radioTxTask */
}

/* USER CODE BEGIN Header_StartSerialRxTask */
/**
* @brief Function implementing the serialRxTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartSerialRxTask */
void StartSerialRxTask(void *argument)
{
  /* USER CODE BEGIN serialRxTask */
  RS485_Init();
  Radio_Init();
  SerialRxMsg_t rx_msg;
  /* Infinite loop */
  for(;;)
  {
    if (osMessageQueueGet(serialRxQueueHandle, &rx_msg, NULL, osWaitForever) == osOK) {
      SerialFrame_t frame;

      if (rx_msg.bus == SERIAL_BUS_RS485) {
        int crc_error = RS485_VerifyCRC(rx_msg.data, rx_msg.len);
        if (crc_error != RS485_OK) {
          /* TODO: Add Error Handling Here */
          continue; /* Never remove this */
        }
        uint16_t frame_len = (uint16_t)(rx_msg.len - RS485_CRC_LEN);
        int parse_error = RS485_ParseFrame(rx_msg.data, frame_len, &frame);
        if (parse_error != RS485_OK) {
          /* TODO: Add Error Handling Here */
          continue; /* Never remove this */
        }

      } else if (rx_msg.bus == SERIAL_BUS_RADIO) {
        /* No SOF or CRC needed — Digi XBee handles framing & checksum */
        int parse_error = Radio_ParseFrame(rx_msg.data, rx_msg.len, &frame);
        if (parse_error != RADIO_OK) {
          /* TODO: Add Error Handling Here */
          continue; /* Never remove this */
        }
      } else {
        continue; /* Never remove this */
      }

      /* Shared ACK & payload unpacking for both RS-485 and Radio */
      if (frame.ack == SERIAL_ACK_RETURN) {
        /* ACK == 2: Confirmation for a message WE previously sent */
        /* TODO: Notify TX retry tracker for rx_msg.bus */
      } else {
        if (frame.ack == SERIAL_ACK_REQ) {
          /* ACK == 1: Incoming message requesting confirmation */
          /* TODO: Queue/send ACK==2 on rx_msg.bus echoing frame.timestamp_ms & frame.payload_header */
        }

        int unpack_error = Serial_UnpackPayload(rx_msg.bus, &frame);
        if (unpack_error != SERIAL_OK) {
          /* TODO: Add Error Handling Here*/
          continue;
        }
      }
    }
  }
  /* USER CODE END serialRxTask */
}

/* USER CODE BEGIN Header_StartIna237Task */
/**
* @brief Function implementing the ina237Task thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartIna237Task */
void StartIna237Task(void *argument)
{
  /* USER CODE BEGIN ina237Task */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END ina237Task */
}

/* Private application code --------------------------------------------------*/
/* USER CODE BEGIN Application */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size) {
    const uint8_t *done_buf = NULL;
    SerialRxMsg_t msg;

    if (huart->Instance == USART1) {
        if (RS485_OnRxEvent(&done_buf) == RS485_OK && done_buf != NULL && Size <= RS485_BUF_SIZE) {
            msg.bus = SERIAL_BUS_RS485;
            msg.len = Size;
            memcpy(msg.data, done_buf, Size);

            if (osMessageQueuePut(serialRxQueueHandle, &msg, 0, 0) != osOK) {
                RS485_RecordRxDrop();
            }
        }
    } else if (huart->Instance == USART2) {
        if (Radio_OnRxEvent(&done_buf) == RADIO_OK && done_buf != NULL && Size <= RADIO_BUF_SIZE) {
            msg.bus = SERIAL_BUS_RADIO;
            msg.len = Size;
            memcpy(msg.data, done_buf, Size);

            if (osMessageQueuePut(serialRxQueueHandle, &msg, 0, 0) != osOK) {
                Radio_RecordRxDrop();
            }
        }
    }
}
/* USER CODE END Application */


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

static osMessageQueueId_t radioAckQueueHandle;
static osMessageQueueId_t radioTxAckQueueHandle;
static RadioAckSlot_t     radio_ack_pool[MAX_PENDING_RADIO_ACKS];
static uint32_t           radio_ack_fail_count = 0U;

static osMessageQueueId_t rs485AckQueueHandle;
static osMessageQueueId_t rs485TxAckQueueHandle;
static Rs485AckSlot_t     rs485_ack_pool[MAX_PENDING_RS485_ACKS];
static uint32_t           rs485_ack_fail_count = 0U;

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
  if (serialRxQueueHandle == NULL) {
      Error_Handler();
  }
  
  radioAckQueueHandle = osMessageQueueNew(RADIO_ACK_QUEUE_DEPTH,
                                          sizeof(RadioAckEvent_t),
                                          NULL);
  if (radioAckQueueHandle == NULL) {
      Error_Handler();
  }
  radioTxAckQueueHandle = osMessageQueueNew(RADIO_TX_ACK_DEPTH,
                                          sizeof(RadioAckEvent_t),
                                          NULL);
  if (radioTxAckQueueHandle == NULL) {
      Error_Handler();
  }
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
  osThreadFlagsWait(SERIAL_INIT_DONE_FLAG, osFlagsWaitAny, osWaitForever);

  const SerialHeaderDef_t *tx_table = NULL;
  uint16_t tx_count = 0U;

  if (Config_GetSerialTxTable(SERIAL_BUS_RS485, &tx_table, &tx_count) != CFG_OK ||
      tx_table == NULL) {
    osThreadExit();
  }

  if (tx_count > MAX_RS485_TX_ENTRIES) {
    tx_count = MAX_RS485_TX_ENTRIES;
  }

  uint32_t next_due_ms[MAX_RS485_TX_ENTRIES];
  uint32_t last_ts_ms[MAX_RS485_TX_ENTRIES];
  uint32_t now = osKernelGetTickCount();

  /* Initialize ACK pool and stagger periodic deadlines */
  memset(rs485_ack_pool, 0, sizeof(rs485_ack_pool));
  for (uint16_t i = 0U; i < tx_count; i++) {
    if (tx_table[i].period_ms > 0U) {
      uint32_t offset = ((uint32_t)i * tx_table[i].period_ms) / tx_count;
      next_due_ms[i] = now + tx_table[i].period_ms + offset;
    } else {
      next_due_ms[i] = 0U;
    }
    last_ts_ms[i] = 0U;
  }

  uint8_t payload_buf[RS485_MAX_PAYLOAD_LEN];
  uint8_t raw_buf[RS485_MAX_FRAME_LEN];
  osEventFlagsId_t bb_events = Blackboard_GetEventFlags();

  for (;;)
  {
    now = osKernelGetTickCount();
    uint32_t min_wait_ms = osWaitForever;

    /* 1. Send queued outgoing SERIAL_ACK_RETURN frames while TX ring buffer has room */
    Rs485AckEvent_t tx_ack;
    while (Rs485_TxQueueFree() > 0U &&
           osMessageQueueGet(rs485TxAckQueueHandle, &tx_ack, NULL, 0U) == osOK) {
      SerialFrame_t ack_frame = {
        .ack            = SERIAL_ACK_RETURN,
        .dirty_mask     = 0U,
        .timestamp_ms   = tx_ack.timestamp_ms,
        .payload_header = tx_ack.payload_header,
        .payload        = NULL,
        .payload_len    = 0U
      };

      uint16_t raw_len = 0U;
      int build_error = RS485_BuildFrame(&ack_frame, raw_buf, sizeof(raw_buf), &raw_len);
      if (build_error == SERIAL_OK) {
        if (RS485_Send(raw_buf, raw_len) != RS485_OK) {
          (void)osMessageQueuePut(rs485TxAckQueueHandle, &tx_ack, 0U, 0U);
          if (min_wait_ms > 1U) {
            min_wait_ms = 1U;
          }
          break;
        }
      }
    }

    /* 2. Always drain incoming ACKs — frees rs485_ack_pool[] slots even if TX is full */
    Rs485AckEvent_t ack_evt;
    while (osMessageQueueGet(rs485AckQueueHandle, &ack_evt, NULL, 0U) == osOK) {
      for (uint8_t k = 0U; k < MAX_PENDING_RS485_ACKS; k++) {
        if (rs485_ack_pool[k].in_use &&
            rs485_ack_pool[k].payload_header == ack_evt.payload_header &&
            rs485_ack_pool[k].timestamp_ms   == ack_evt.timestamp_ms) {
          rs485_ack_pool[k].in_use = 0U;
          break;
        }
      }
    }

    /* 3 & 4. Only process retries and new TX headers if TX ring buffer has room */
    if (Rs485_TxQueueFree() == 0U) {
      if (min_wait_ms > 1U) {
        min_wait_ms = 1U;
      }
    } else {
      /* 3. Check active ACK pool for timeouts & retries */
      for (uint8_t k = 0U; k < MAX_PENDING_RS485_ACKS; k++) {
        Rs485AckSlot_t *slot = &rs485_ack_pool[k];
        if (!slot->in_use) {
          continue;
        }

        int32_t remaining = (int32_t)(slot->ack_deadline_ms - now);
        if (remaining <= 0) {
          if (slot->retries_left > 0U) {
            SerialFrame_t retry_frame = {
              .ack            = SERIAL_ACK_REQ,
              .dirty_mask     = slot->dirty_mask,
              .timestamp_ms   = slot->timestamp_ms,
              .payload_header = slot->payload_header,
              .payload        = slot->payload,
              .payload_len    = slot->payload_len
            };

            uint16_t raw_len = 0U;
            if (RS485_BuildFrame(&retry_frame, raw_buf, sizeof(raw_buf), &raw_len) == SERIAL_OK &&
                RS485_Send(raw_buf, raw_len) == RS485_OK) {
              slot->retries_left--;
              slot->ack_deadline_ms = now + slot->ack_timeout_ms;
              remaining = (int32_t)slot->ack_timeout_ms;
            } else {
              remaining = 1;
            }
          } else {
            slot->in_use = 0U;
            rs485_ack_fail_count++;
            continue;
          }
        }

        if ((uint32_t)remaining < min_wait_ms) {
          min_wait_ms = (uint32_t)remaining;
        }
      }

      /* 4. Iterate through each configured RS-485 TX header */
      for (uint16_t i = 0U; i < tx_count; i++) {
        if (Rs485_TxQueueFree() == 0U) {
          if (min_wait_ms > 1U) {
            min_wait_ms = 1U;
          }
          break;
        }

        const SerialHeaderDef_t *def = &tx_table[i];

        uint8_t is_due = (def->period_ms > 0U) &&
                         ((int32_t)(now - next_due_ms[i]) >= 0);

        uint8_t is_dirty = 0U;
        if (!is_due && def->contains_send_on_change) {
          uint16_t ids[32];
          uint8_t s_count = (def->signal_count < 32U) ? def->signal_count : 32U;
          for (uint8_t s = 0U; s < s_count; s++) {
            ids[s] = def->signals[s].msg_id;
          }
          is_dirty = Blackboard_AnyDirty(ids, s_count, BB_BUS_RS485);
        }

        if (is_due || is_dirty) {
          int8_t free_idx = -1;
          if (def->ack_required) {
            for (uint8_t k = 0U; k < MAX_PENDING_RS485_ACKS; k++) {
              if (!rs485_ack_pool[k].in_use) {
                free_idx = (int8_t)k;
                break;
              }
            }
          }

          uint32_t dirty_mask  = 0U;
          uint16_t payload_len = 0U;
          int pack_err = Serial_PackPayload(SERIAL_BUS_RS485,
                                            def->signals,
                                            def->signal_count,
                                            payload_buf,
                                            sizeof(payload_buf),
                                            &dirty_mask,
                                            &payload_len);

          uint8_t sent_ok = 0U;
          if (pack_err == SERIAL_OK) {
            uint32_t ts = now;
            if (ts == last_ts_ms[i]) {
              ts++;
            }
            last_ts_ms[i] = ts;

            uint8_t request_ack = (def->ack_required && free_idx >= 0) ? 1U : 0U;
            SerialFrame_t frame = {
              .ack            = request_ack ? SERIAL_ACK_REQ : SERIAL_ACK_NONE,
              .dirty_mask     = dirty_mask,
              .timestamp_ms   = ts,
              .payload_header = def->payload_header,
              .payload        = (payload_len > 0U) ? payload_buf : NULL,
              .payload_len    = payload_len
            };

            uint16_t raw_len = 0U;
            if (RS485_BuildFrame(&frame, raw_buf, sizeof(raw_buf), &raw_len) == SERIAL_OK) {
              if (RS485_Send(raw_buf, raw_len) == RS485_OK) {
                sent_ok = 1U;
                if (request_ack) {
                  Rs485AckSlot_t *slot = &rs485_ack_pool[free_idx];
                  slot->in_use          = 1U;
                  slot->payload_header  = def->payload_header;
                  slot->retries_left    = def->max_retries;
                  slot->max_retries     = def->max_retries;
                  slot->timestamp_ms    = ts;
                  slot->ack_timeout_ms  = def->ack_timeout_ms;
                  slot->ack_deadline_ms = now + def->ack_timeout_ms;
                  slot->dirty_mask      = dirty_mask;
                  slot->payload_len     = payload_len;
                  memcpy(slot->payload, payload_buf, payload_len);

                  if (def->ack_timeout_ms < min_wait_ms) {
                    min_wait_ms = def->ack_timeout_ms;
                  }
                }
              } else {
                if (min_wait_ms > 1U) {
                  min_wait_ms = 1U;
                }
              }
            }
          }

          if (is_due && sent_ok) {
            next_due_ms[i] = now + def->period_ms;
          }
        }

        if (def->period_ms > 0U) {
          int32_t remaining = (int32_t)(next_due_ms[i] - now);
          uint32_t wait_ms  = (remaining > 0) ? (uint32_t)remaining : 0U;
          if (wait_ms < min_wait_ms) {
            min_wait_ms = wait_ms;
          }
        }
      }
    }

    if (bb_events != NULL) {
      osEventFlagsWait(bb_events,
                       BB_EVT_RS485_URGENT | BB_EVT_RS485_ACK | BB_EVT_RS485_TX_ACK,
                       osFlagsWaitAny,
                       min_wait_ms);
    } else {
      osDelay((min_wait_ms == osWaitForever) ? 100U : min_wait_ms);
    }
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
  /* Wait until StartSerialRxTask finishes initializing RS-485 & Radio hardware */
  osThreadFlagsWait(SERIAL_INIT_DONE_FLAG, osFlagsWaitAny, osWaitForever);
  
  const SerialHeaderDef_t *tx_table = NULL;
  uint16_t tx_count = 0U;

  /* Get the list of serial messages to be transmit */
  if (Config_GetSerialTxTable(SERIAL_BUS_RADIO, &tx_table, &tx_count) != CFG_OK ||
      tx_table == NULL) {
    /* TODO: Handle missing/invalid config */
    osThreadExit();
  }
  
  if (tx_count > MAX_RADIO_TX_ENTRIES) {
    tx_count = MAX_RADIO_TX_ENTRIES;
  }

  uint32_t next_due_ms[MAX_RADIO_TX_ENTRIES];
  uint32_t last_ts_ms[MAX_RADIO_TX_ENTRIES];
  uint32_t now = osKernelGetTickCount();

  /* Initialise next_due table */
  memset(radio_ack_pool, 0, sizeof(radio_ack_pool));
  for (uint16_t i = 0U; i < tx_count; i++) {
    if (tx_table[i].period_ms > 0U) {
      uint32_t offset = ((uint32_t)i * tx_table[i].period_ms) / tx_count;
      next_due_ms[i] = now + tx_table[i].period_ms + offset;
    } else {
      next_due_ms[i] = 0U;
    }
    last_ts_ms[i]  = 0U;
  }

  uint8_t payload_buf[RADIO_MAX_PAYLOAD_LEN];
  uint8_t raw_buf[RADIO_MAX_FRAME_LEN];
  osEventFlagsId_t bb_events = Blackboard_GetEventFlags();
  /* Infinite loop */
  for(;;)
  {
    now = osKernelGetTickCount();
    uint32_t min_wait_ms = osWaitForever;

    /* 1. Send any queued outgoing SERIAL_ACK_RETURN frames first */
    RadioAckEvent_t tx_ack;
    while (Radio_TxQueueFree() > 0U && osMessageQueueGet(radioTxAckQueueHandle, &tx_ack, NULL, 0U) == osOK) {
        SerialFrame_t ack_frame = {
            .ack            = SERIAL_ACK_RETURN,
            .dirty_mask     = 0U,
            .timestamp_ms   = tx_ack.timestamp_ms,   /* Echo original timestamp */
            .payload_header = tx_ack.payload_header, /* Echo original header */
            .payload        = NULL,
            .payload_len    = 0U
        };

        uint16_t raw_len = 0U;
        int build_error = Radio_BuildFrame(&ack_frame, raw_buf, sizeof(raw_buf), &raw_len);
        if (build_error == SERIAL_OK) {
            int send_error = Radio_Send(raw_buf, raw_len);
            if (send_error != RADIO_OK) {
                /* UART busy — re-queue or retry on next wake */
                (void)osMessageQueuePut(radioTxAckQueueHandle, &tx_ack, 0U, 0U);
                if (min_wait_ms > 1U) {
                    min_wait_ms = 1U;
                }
                break;
            }
        }
    }

    /* 2. Drain all pending ACKs from StartSerialRxTask() */
    RadioAckEvent_t ack_evt;
    while (osMessageQueueGet(radioAckQueueHandle, &ack_evt, NULL, 0U) == osOK) {
        for (uint8_t k = 0U; k < MAX_PENDING_RADIO_ACKS; k++) {
            if (radio_ack_pool[k].in_use &&
                radio_ack_pool[k].payload_header == ack_evt.payload_header &&
                radio_ack_pool[k].timestamp_ms   == ack_evt.timestamp_ms) {
                radio_ack_pool[k].in_use = 0U;
                break;
            }
        }
    }

    if (Radio_TxQueueFree() == 0U) {
      if (min_wait_ms > 1U) {
        min_wait_ms = 1U;
      }
    } else {
      /* 3. Check active ACK pool for timeouts & retries */
      for (uint8_t k = 0U; k < MAX_PENDING_RADIO_ACKS; k++) {
        RadioAckSlot_t *slot = &radio_ack_pool[k];
        if (!slot->in_use) {
            continue;
        }

        int32_t remaining = (int32_t)(slot->ack_deadline_ms - now);
        if (remaining <= 0) {
            if (slot->retries_left > 0U) {
                SerialFrame_t retry_frame = {
                    .ack            = SERIAL_ACK_REQ,
                    .dirty_mask     = slot->dirty_mask,
                    .timestamp_ms   = slot->timestamp_ms, /* Keep original ID */
                    .payload_header = slot->payload_header,
                    .payload        = slot->payload,
                    .payload_len    = slot->payload_len
                };

                uint16_t raw_len = 0U;
                if (Radio_BuildFrame(&retry_frame, raw_buf, sizeof(raw_buf), &raw_len) == SERIAL_OK &&
                    Radio_Send(raw_buf, raw_len) == RADIO_OK) {
                    slot->retries_left--;
                    slot->ack_deadline_ms = now + slot->ack_timeout_ms;
                    remaining = (int32_t)slot->ack_timeout_ms;
                } else {
                    /* UART busy right now — retry quickly on next tick */
                    remaining = 1;
                }
            } else {
                slot->in_use = 0U;
                radio_ack_fail_count++;
                continue;
            }
        }

        if ((uint32_t)remaining < min_wait_ms) {
            min_wait_ms = (uint32_t)remaining;
        }
      }
        
      /* 4. Iterate through each frame that could be sent */
      for (uint16_t i = 0U; i < tx_count; i++) {
        const SerialHeaderDef_t *def = &tx_table[i];

        /* check if timeout has expired*/
        uint8_t is_due = (def->period_ms > 0U) &&
                        ((int32_t)(now - next_due_ms[i]) >= 0);

        uint8_t is_dirty = 0U;
        if (!is_due && def->contains_send_on_change) {
          uint16_t ids[32];
          uint8_t s_count = (def->signal_count < 32U) ? def->signal_count : 32U;
          for (uint8_t s = 0U; s < s_count; s++) {
              ids[s] = def->signals[s].msg_id;
          }
          is_dirty = Blackboard_AnyDirty(ids, s_count, BB_BUS_RADIO);
        }

        if (is_due || is_dirty) {
          /* If ACK is required, find a free pool slot */
          int8_t free_idx = -1;
          if (def->ack_required) {
              for (uint8_t k = 0U; k < MAX_PENDING_RADIO_ACKS; k++) {
                  if (!radio_ack_pool[k].in_use) {
                      free_idx = (int8_t)k;
                      break;
                  }
              }
          }

          uint32_t dirty_mask  = 0U;
          uint16_t payload_len = 0U;

          /* Pack Payload */
          int pack_err = Serial_PackPayload(SERIAL_BUS_RADIO,
                                        def->signals,
                                        def->signal_count,
                                        payload_buf,
                                        sizeof(payload_buf),
                                        &dirty_mask,
                                        &payload_len);

          uint8_t sent_ok = 0U;
          if (pack_err == SERIAL_OK) { 
            /* Guarantee unique timestamp_ms per payload_header */
            uint32_t ts = now;
            if (ts == last_ts_ms[i]) {
                ts++;
            }
            last_ts_ms[i] = ts;

            uint8_t request_ack = (def->ack_required && free_idx >= 0) ? 1U : 0U;
            SerialFrame_t frame = {
              .ack            = request_ack ? SERIAL_ACK_REQ : SERIAL_ACK_NONE,
              .dirty_mask     = dirty_mask,
              .timestamp_ms   = ts,
              .payload_header = def->payload_header,
              .payload        = (payload_len > 0U) ? payload_buf : NULL,
              .payload_len    = payload_len
            };

            uint16_t raw_len = 0U;
            int build_error = Radio_BuildFrame(&frame, raw_buf, sizeof(raw_buf), &raw_len);
            if (build_error == SERIAL_OK) {
              int transmit_error = Radio_Send(raw_buf, raw_len);
              if (transmit_error == RADIO_OK) {
                sent_ok = 1U;
                /* Add ACK To Pool */
                if (request_ack) {
                  RadioAckSlot_t *slot = &radio_ack_pool[free_idx];
                  slot->in_use          = 1U;
                  slot->payload_header  = def->payload_header;
                  slot->retries_left    = def->max_retries;
                  slot->max_retries     = def->max_retries;
                  slot->timestamp_ms    = ts;
                  slot->ack_timeout_ms  = def->ack_timeout_ms;
                  slot->ack_deadline_ms = now + def->ack_timeout_ms;
                  slot->dirty_mask      = dirty_mask;
                  slot->payload_len     = payload_len;
                  memcpy(slot->payload, payload_buf, payload_len);

                  if (def->ack_timeout_ms < min_wait_ms) {
                      min_wait_ms = def->ack_timeout_ms;
                  }
                }
              } else {
                /* TX ring buffer full — retry quickly on next tick */
                if (min_wait_ms > 1U) {
                  min_wait_ms = 1U;
                }
              }
            }
          }

          if (is_due && sent_ok) {
            next_due_ms[i] = now + def->period_ms;
          }
        }

        /* Track earliest upcoming periodic deadline */
        if (def->period_ms > 0U) {
          int32_t remaining = (int32_t)(next_due_ms[i] - now);
          uint32_t wait_ms  = (remaining > 0) ? (uint32_t)remaining : 0U;
          if (wait_ms < min_wait_ms) {
            min_wait_ms = wait_ms;
          }
        }
      }
    }

    /* Sleep until earliest deadline OR urgent dirty-slot wakeup */
    if (bb_events != NULL) {
      osEventFlagsWait(bb_events,
                 BB_EVT_RADIO_URGENT | BB_EVT_RADIO_ACK | BB_EVT_RADIO_TX_ACK,
                 osFlagsWaitAny,
                 min_wait_ms);
    } else {
      osDelay((min_wait_ms == osWaitForever) ? 100U : min_wait_ms);
    }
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
  if (RS485_Init() != RS485_OK || Radio_Init() != RADIO_OK) {
      Error_Handler();
  }

  /* Signal both serial TX tasks that UART/GPDMA hardware is ready */
  osThreadFlagsSet(radioTxTaskHandle, SERIAL_INIT_DONE_FLAG);
  osThreadFlagsSet(rs485TxTaskHandle, SERIAL_INIT_DONE_FLAG);
  SerialRxMsg_t rx_msg;
  osEventFlagsId_t bb_events = Blackboard_GetEventFlags();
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
        if (rx_msg.bus == SERIAL_BUS_RADIO) {
          RadioAckEvent_t ack_evt = {
            .payload_header = frame.payload_header,
            .timestamp_ms   = frame.timestamp_ms
          };
          /* Timeout 0 = non-blocking; never stall RX waiting on TX */
          if (osMessageQueuePut(radioAckQueueHandle, &ack_evt, 0U, 0U) == osOK) {
            if (bb_events != NULL) {
              osEventFlagsSet(bb_events, BB_EVT_RADIO_ACK);
            }
          }
        } else if (rx_msg.bus == SERIAL_BUS_RS485) {
          Rs485AckEvent_t ack_evt = {
            .payload_header = frame.payload_header,
            .timestamp_ms   = frame.timestamp_ms
          };
          if (osMessageQueuePut(rs485AckQueueHandle, &ack_evt, 0U, 0U) == osOK) {
            if (bb_events != NULL) {
              osEventFlagsSet(bb_events, BB_EVT_RS485_ACK);
            }
          }
        }
        continue;

      } else {
        if (frame.ack == SERIAL_ACK_REQ) {
          /* ACK == 1: Incoming message requesting confirmation */
          if (rx_msg.bus == SERIAL_BUS_RADIO) {
            RadioAckEvent_t tx_ack = {
              .payload_header = frame.payload_header,
              .timestamp_ms   = frame.timestamp_ms
            };
            if (osMessageQueuePut(radioTxAckQueueHandle, &tx_ack, 0U, 0U) == osOK) {
              if (bb_events != NULL) {
                osEventFlagsSet(bb_events, BB_EVT_RADIO_TX_ACK);
              }
            }
          } else if (rx_msg.bus == SERIAL_BUS_RS485) {
            Rs485AckEvent_t tx_ack = {
              .payload_header = frame.payload_header,
              .timestamp_ms   = frame.timestamp_ms
            };
            if (osMessageQueuePut(rs485TxAckQueueHandle, &tx_ack, 0U, 0U) == osOK) {
              if (bb_events != NULL) {
                osEventFlagsSet(bb_events, BB_EVT_RS485_TX_ACK);
              }
            }
          }
        }
      }

      int unpack_error = Serial_UnpackPayload(rx_msg.bus, &frame);
      if (unpack_error != SERIAL_OK) {
        /* TODO: Add Error Handling Here*/
        continue;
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

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1) {
        RS485_OnTxCpltISR();
    } else if (huart->Instance == USART2) {
        Radio_OnTxCpltISR();
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    /* Only advance TX ring buffer if the UART TX state is actually ready/idle,
       so pure RX errors (ORE/FE/NE) never drop an in-flight TX frame. */
    if (huart->gState != HAL_UART_STATE_READY) {
        return;
    }

    if (huart->Instance == USART1) {
        RS485_OnTxCpltISR();
    } else if (huart->Instance == USART2) {
        Radio_OnTxCpltISR();
    }
}
/* USER CODE END Application */


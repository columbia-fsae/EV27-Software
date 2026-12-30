#include "gpio_management.h"

#include "common_types.h"
#include "main.h"

#define IR_PLUS_AUX_INVERTING  1
#define IR_MINUS_AUX_INVERTING 1
#define SLOW_CAN_INVERTING     1
#define SDC_OK_INVERTING       1
#define MCU_MHS_INVERTING      1
#define MCU_MLS_INVERTING      1
#define IR_PLUS_EN_INVERTING   0
#define IR_MINUS_EN_INVERTING  0
#define PRECHARGE_EN_INVERTING 0

void GPIO_Init(GPIO_Info_t* gpio_data) {
    gpio_data->ir_plus_aux =
        IR_PLUS_AUX_INVERTING ^
        (HAL_GPIO_ReadPin(GPIO_IR_PLUS_AUX_PORT, GPIO_IR_PLUS_AUX_PIN) == GPIO_PIN_SET);
    gpio_data->ir_minus_aux =
        IR_MINUS_AUX_INVERTING ^
        (HAL_GPIO_ReadPin(GPIO_IR_MINUS_AUX_PORT, GPIO_IR_MINUS_AUX_PIN) == GPIO_PIN_SET);
    gpio_data->slow_CAN = SLOW_CAN_INVERTING ^
                          (HAL_GPIO_ReadPin(GPIO_SLOW_CAN_PORT, GPIO_SLOW_CAN_PIN) == GPIO_PIN_SET);
    gpio_data->sdc_ok =
        SDC_OK_INVERTING ^ (HAL_GPIO_ReadPin(GPIO_SDC_OK_PORT, GPIO_SDC_OK_PIN) == GPIO_PIN_SET);
    gpio_data->mcu_mhs =
        MCU_MHS_INVERTING ^ (HAL_GPIO_ReadPin(GPIO_MCU_MHS_PORT, GPIO_MCU_MHS_PIN) == GPIO_PIN_SET);
    gpio_data->mcu_mls =
        MCU_MLS_INVERTING ^ (HAL_GPIO_ReadPin(GPIO_MCU_MLS_PORT, GPIO_MCU_MLS_PIN) == GPIO_PIN_SET);
}
void GPIO_Read(GPIO_Info_t* gpio_data, Mutex_Struct_t* mutex_struct) {
    GPIO_Info_t local_gpio_info;

    local_gpio_info.ir_plus_aux =
        IR_PLUS_AUX_INVERTING ^ (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_2) == GPIO_PIN_SET);
    local_gpio_info.ir_minus_aux =
        IR_MINUS_AUX_INVERTING ^ (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_3) == GPIO_PIN_SET);
    local_gpio_info.slow_CAN =
        SLOW_CAN_INVERTING ^ (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_6) == GPIO_PIN_SET);
    local_gpio_info.sdc_ok =
        SDC_OK_INVERTING ^ (HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_5) == GPIO_PIN_SET);
    local_gpio_info.mcu_mhs =
        MCU_MHS_INVERTING ^ (HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_15) == GPIO_PIN_SET);
    local_gpio_info.mcu_mls =
        MCU_MLS_INVERTING ^ (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_7) == GPIO_PIN_SET);

    copyWithMutex(mutex_struct->gpio_data_key, gpio_data, &local_gpio_info);
}

void GPIO_Write(bsm_obj* bsm, Mutex_Struct_t* mutex_struct) {
    bsm_obj local_bsm;
    copyWithMutex(mutex_struct->gpio_data_key, &local_bsm, bsm);

    HAL_GPIO_WritePin(
        GPIOB, GPIO_PIN_2,
        (local_bsm.ir_plus_enable ^ IR_PLUS_EN_INVERTING) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(
        GPIOB, GPIO_PIN_15,
        (local_bsm.ir_minus_enable ^ IR_MINUS_EN_INVERTING) ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(
        GPIOB, GPIO_PIN_12,
        (local_bsm.pc_enable ^ PRECHARGE_EN_INVERTING) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

#include "bsm.h"
#include "hal_fakes.h"
#include "unity.h"

// On the single-core target a task can be paused while another task runs.
// HAL fakes reproduce exact points where that could happen without thread timing.
static bsm_obj bsm;
static GPIO_Info_t gpio;
static ADC_Inputs_t adc;

void setUp(void) {
    gpio = (GPIO_Info_t){0};
    adc = (ADC_Inputs_t){0};
    bsm_init(&bsm);
}

static void request_start(void) {
    gpio.sdc_ok = true;
    gpio.bms_ok_OUT = true;
    bsm_run(&bsm, &gpio, &adc);
    TEST_ASSERT_EQUAL_UINT8(ir_minus_close, bsm.state);
}

static uint32_t run_shutdown_during_transition(void) {
    uint32_t interrupted_tick = HAL_GetTick_fake.return_val;
    HAL_GetTick_fake.custom_fake = NULL;

    // The first task is inside TRAN, between writing the state and its timestamp.
    gpio.sdc_ok = false;
    HAL_GetTick_fake.return_val = 21;
    bsm_run(&bsm, &gpio, &adc);
    return interrupted_tick;
}

void test_shutdown_transition_keeps_its_timestamp_after_preemption(void) {
    request_start();
    gpio.ir_minus_aux = true;
    HAL_GetTick_fake.return_val = 20;
    HAL_GetTick_fake.custom_fake = run_shutdown_during_transition;

    bsm_run(&bsm, &gpio, &adc);

    TEST_ASSERT_EQUAL_UINT8_MESSAGE(start_dis, bsm.state, "Shutdown state survives preemption");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(21, bsm.timer, "Timestamp belongs to the shutdown transition");
}

static GPIO_PinState ir_plus_level;
static bool relay_write_preempted;

static void run_shutdown_before_ir_plus_write(GPIO_TypeDef* port, uint16_t pin,
                                              GPIO_PinState level) {
    if (port != IR_Plus_EN_GPIO_Port || pin != IR_Plus_EN_Pin) {
        return;
    }
    if (level == GPIO_PIN_SET && !relay_write_preempted) {
        relay_write_preempted = true;
        gpio.sdc_ok = false;
        bsm_run(&bsm, &gpio, &adc);
        GPIO_Write(&bsm);
        // The next BSM update applies the open-relay commands for start_dis.
        HAL_GetTick_fake.return_val++;
        bsm_run(&bsm, &gpio, &adc);
        GPIO_Write(&bsm);
    }
    ir_plus_level = level;
}

void test_shutdown_outputs_survive_a_preempted_relay_write(void) {
    request_start();
    gpio.ir_minus_aux = true;
    bsm_run(&bsm, &gpio, &adc);
    adc.bat_vsense = 100.0f;
    adc.ts_vsense = 100.0f;
    HAL_GetTick_fake.return_val = PRECHARGE_MIN_TIME_MS + 1;
    bsm_run(&bsm, &gpio, &adc);
    TEST_ASSERT_EQUAL_UINT8(ir_plus_close, bsm.state);
    bsm_run(&bsm, &gpio, &adc);

    ir_plus_level = GPIO_PIN_RESET;
    relay_write_preempted = false;
    HAL_GPIO_WritePin_fake.custom_fake = run_shutdown_before_ir_plus_write;
    GPIO_Write(&bsm);

    TEST_ASSERT_TRUE_MESSAGE(relay_write_preempted, "IR+ enable write was interrupted");
    TEST_ASSERT_EQUAL_UINT8(start_dis, bsm.state);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(GPIO_PIN_RESET, ir_plus_level,
                                    "Stale IR+ write must not undo shutdown");
}

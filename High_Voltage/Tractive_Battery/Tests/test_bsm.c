#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "bsm.h"
#include "hal_fakes.h"
#include "unity.h"

static bsm_obj bsm;
static GPIO_Info_t gpio;
static ADC_Inputs_t adc;
static GPIO_PinState sdc_pin;
static GPIO_PinState ir_minus_aux_pin;
static GPIO_PinState ir_plus_aux_pin;

static GPIO_PinState read_gpio_pin(const GPIO_TypeDef* port, uint16_t pin) {
    if (port == SDC_GPIO_Port && pin == SDC_Pin) {
        return sdc_pin;
    }
    if (port == IR_Minus_GPIO_Port && pin == IR_Minus_Pin) {
        return ir_minus_aux_pin;
    }
    if (port == IR_Plus_GPIO_Port && pin == IR_Plus_Pin) {
        return ir_plus_aux_pin;
    }
    return GPIO_PIN_SET;
}

static const char* state_name(uint8_t state) {
    static const char* const names[] = {
        [start_dis] = "start_dis",
        [ir_minus_close] = "ir_minus_close",
        [precharge] = "precharge",
        [ir_plus_close] = "ir_plus_close",
        [delay_post_pc] = "delay_post_pc",
        [driving] = "driving",
        [FAULT] = "FAULT",
    };
    if (state < sizeof(names) / sizeof(names[0]) && names[state] != NULL) {
        return names[state];
    }
    return "unknown";
}

static void assert_state(enum bsmStates expected, const char* step) {
    printf("[BSM %" PRIu32 " ms] %s: expected %s (0x%02X), actual %s (0x%02X)\n",
           HAL_GetTick_fake.return_val, step, state_name(expected), (unsigned int)expected,
           state_name(bsm.state), (unsigned int)bsm.state);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(expected, bsm.state, step);
}

static void run_bsm_after(uint32_t elapsed_ms, enum bsmStates expected, const char* step) {
    HAL_GetTick_fake.return_val += elapsed_ms;
    GPIO_Read(&gpio);
    bsm_run(&bsm, &gpio, &adc);
    RESET_FAKE(HAL_GPIO_WritePin);
    GPIO_Write(&bsm);
    assert_state(expected, step);
}

static void assert_pin_write(const GPIO_TypeDef* port, uint16_t pin, bool enabled,
                             const char* signal) {
    // The relay enables are active high.
    GPIO_PinState expected = enabled ? GPIO_PIN_SET : GPIO_PIN_RESET;
    for (unsigned int i = 0; i < HAL_GPIO_WritePin_fake.call_count; i++) {
        if (HAL_GPIO_WritePin_fake.arg0_history[i] == port &&
            HAL_GPIO_WritePin_fake.arg1_history[i] == pin) {
            TEST_ASSERT_EQUAL_UINT8_MESSAGE(expected, HAL_GPIO_WritePin_fake.arg2_history[i],
                                            signal);
            return;
        }
    }
    TEST_FAIL_MESSAGE(signal);
}

// main.c writes the commands from the state that just ran, even on a transition.
static void assert_relay_outputs(bool ir_minus, bool pc, bool ir_plus) {
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(3, HAL_GPIO_WritePin_fake.call_count,
                                     "Relay GPIO write count");
    assert_pin_write(IR_Minus_EN_GPIO_Port, IR_Minus_EN_Pin, ir_minus, "IR- enable pin");
    assert_pin_write(Precharge_EN_GPIO_Port, Precharge_EN_Pin, pc, "Precharge enable pin");
    assert_pin_write(IR_Plus_EN_GPIO_Port, IR_Plus_EN_Pin, ir_plus, "IR+ enable pin");
}

static void request_start(void) {
    sdc_pin = GPIO_PIN_RESET;
    // The BMS application supplies this flag separately from GPIO_Read().
    gpio.bms_ok_OUT = true;
    run_bsm_after(0, ir_minus_close, "Both shutdown inputs are OK");
    assert_relay_outputs(false, false, false);
}

static void start_precharge(void) {
    request_start();
    run_bsm_after(1, ir_minus_close, "Waiting for IR- auxiliary feedback");
    assert_relay_outputs(true, false, false);

    ir_minus_aux_pin = GPIO_PIN_RESET;
    run_bsm_after(1, precharge, "IR- auxiliary confirms closure");
    assert_relay_outputs(true, false, false);
}

static void finish_precharge(void) {
    adc.bat_vsense = 100.0f;
    adc.ts_vsense = 100.0f;
    run_bsm_after(PRECHARGE_MIN_TIME_MS + 1, ir_plus_close, "Precharge time and voltages are OK");
}

static void confirm_ir_plus(void) {
    ir_plus_aux_pin = GPIO_PIN_RESET;
    run_bsm_after(1, delay_post_pc, "IR+ auxiliary confirms closure");
}

static void assert_fault_opens_relays(void) {
    run_bsm_after(1, FAULT, "FAULT remains latched on the next update");
    assert_relay_outputs(false, false, false);
}

void setUp(void) {
    memset(&bsm, 0xAA, sizeof(bsm));
    gpio = (GPIO_Info_t){0};
    adc = (ADC_Inputs_t){0};
    // SDC and both auxiliary inputs are active low.
    sdc_pin = GPIO_PIN_SET;
    ir_minus_aux_pin = GPIO_PIN_SET;
    ir_plus_aux_pin = GPIO_PIN_SET;
    HAL_GPIO_ReadPin_fake.custom_fake = read_gpio_pin;
    bsm_init(&bsm);
}

void test_init_starts_in_start_dis_with_relays_open(void) {
    assert_state(start_dis, "After bsm_init");
    TEST_ASSERT_FALSE(bsm.ir_minus_enable);
    TEST_ASSERT_FALSE(bsm.pc_enable);
    TEST_ASSERT_FALSE(bsm.ir_plus_enable);
    run_bsm_after(0, start_dis, "First GPIO update with shutdown inputs false");
    assert_relay_outputs(false, false, false);
}

void test_start_requires_both_shutdown_inputs(void) {
    run_bsm_after(0, start_dis, "Both shutdown inputs are false");

    sdc_pin = GPIO_PIN_RESET;
    run_bsm_after(1, start_dis, "Only SDC is OK");

    sdc_pin = GPIO_PIN_SET;
    gpio.bms_ok_OUT = true;
    run_bsm_after(1, start_dis, "Only BMS is OK");
    assert_relay_outputs(false, false, false);
}

void test_startup_transitions_from_start_dis_to_driving(void) {
    start_precharge();
    adc.bat_vsense = 100.0f;
    adc.ts_vsense = 100.0f;
    run_bsm_after(PRECHARGE_MIN_TIME_MS, precharge, "At the minimum precharge time");
    assert_relay_outputs(true, true, false);
    run_bsm_after(1, ir_plus_close, "The minimum precharge time has passed");
    assert_relay_outputs(true, true, false);

    run_bsm_after(1, ir_plus_close, "Waiting for IR+ auxiliary feedback");
    assert_relay_outputs(true, true, true);
    confirm_ir_plus();
    assert_relay_outputs(true, true, true);

    run_bsm_after(1, delay_post_pc, "First GPIO update after IR+ confirms closure");
    assert_relay_outputs(true, false, true);
    run_bsm_after(PRECHARGE_POST_DELAY_MS - 1, delay_post_pc,
                  "At the post-precharge delay boundary");
    run_bsm_after(1, driving, "The post-precharge delay has passed");
    run_bsm_after(1, driving, "Both auxiliary contacts remain closed");
    assert_relay_outputs(true, false, true);
}

void test_precharge_waits_for_valid_voltages(void) {
    start_precharge();
    adc.bat_vsense = 100.0f;
    adc.ts_vsense = 80.0f;
    run_bsm_after(PRECHARGE_MIN_TIME_MS + 1, precharge, "Tractive voltage is below the window");

    adc.ts_vsense = 110.0f;
    run_bsm_after(1, precharge, "Tractive voltage is above the window");

    adc.bat_vsense = PRECHARGE_BAT_MIN_V;
    adc.ts_vsense = PRECHARGE_BAT_MIN_V;
    run_bsm_after(1, precharge, "Battery voltage has not exceeded its minimum");
}

void test_ir_minus_timeout_latches_fault(void) {
    request_start();
    run_bsm_after(IR_FAULT_TIME_MS, ir_minus_close, "At the IR- timeout boundary");
    run_bsm_after(1, FAULT, "IR- failed to confirm closure");
    assert_relay_outputs(true, false, false);

    ir_minus_aux_pin = GPIO_PIN_RESET;  // Late feedback cannot clear FAULT.
    assert_fault_opens_relays();
}

void test_precharge_timeout_enters_fault(void) {
    start_precharge();
    adc.bat_vsense = 100.0f;
    run_bsm_after(PRECHARGE_FAULT_TIME_MS, precharge, "At the precharge timeout boundary");
    run_bsm_after(1, FAULT, "Precharge voltage window was never reached");
    assert_relay_outputs(true, true, false);
    assert_fault_opens_relays();
}

void test_ir_plus_timeout_enters_fault(void) {
    start_precharge();
    finish_precharge();
    run_bsm_after(IR_FAULT_TIME_MS, ir_plus_close, "At the IR+ timeout boundary");
    run_bsm_after(1, FAULT, "IR+ failed to confirm closure");
    assert_relay_outputs(true, true, true);
    assert_fault_opens_relays();
}

void test_lost_auxiliary_feedback_during_post_precharge_delay_enters_fault(void) {
    start_precharge();
    finish_precharge();
    confirm_ir_plus();

    ir_minus_aux_pin = GPIO_PIN_SET;
    run_bsm_after(1, FAULT, "IR- feedback drops during the post-precharge delay");
    assert_relay_outputs(true, false, true);
    assert_fault_opens_relays();
}

void test_lost_auxiliary_feedback_while_driving_enters_fault(void) {
    start_precharge();
    finish_precharge();
    confirm_ir_plus();
    run_bsm_after(PRECHARGE_POST_DELAY_MS + 1, driving, "The post-precharge delay has passed");

    ir_plus_aux_pin = GPIO_PIN_SET;
    run_bsm_after(1, FAULT, "IR+ feedback drops while driving");
    assert_relay_outputs(true, false, true);
    assert_fault_opens_relays();
}

void test_lost_sdc_during_precharge_returns_to_start_dis(void) {
    start_precharge();
    run_bsm_after(1, precharge, "Precharge is active");
    assert_relay_outputs(true, true, false);

    sdc_pin = GPIO_PIN_SET;
    run_bsm_after(1, start_dis, "SDC opens during precharge");
    assert_relay_outputs(true, true, false);
    run_bsm_after(1, start_dis, "SDC remains open");
    assert_relay_outputs(false, false, false);
}

void test_lost_bms_ok_while_driving_returns_to_start_dis(void) {
    start_precharge();
    finish_precharge();
    confirm_ir_plus();
    run_bsm_after(PRECHARGE_POST_DELAY_MS + 1, driving, "The post-precharge delay has passed");

    gpio.bms_ok_OUT = false;
    run_bsm_after(1, start_dis, "BMS OK drops while driving");
    assert_relay_outputs(true, false, true);
    run_bsm_after(1, start_dis, "BMS OK remains false");
    assert_relay_outputs(false, false, false);
}

void test_rtos_shutdown_wins_over_precharge_completion_and_timeout(void) {
    start_precharge();
    adc.bat_vsense = 100.0f;
    adc.ts_vsense = 100.0f;
    sdc_pin = GPIO_PIN_SET;

    run_bsm_after(PRECHARGE_FAULT_TIME_MS + 1, start_dis,
                  "SDC opens, voltage reaches the window, and precharge expires in one update");
    assert_relay_outputs(true, true, false);
    run_bsm_after(1, start_dis, "Shutdown keeps IR+ off and releases IR- and precharge");
    assert_relay_outputs(false, false, false);
}

void test_rtos_shutdown_wins_when_the_post_precharge_delay_expires(void) {
    start_precharge();
    finish_precharge();
    confirm_ir_plus();
    gpio.bms_ok_OUT = false;

    run_bsm_after(PRECHARGE_POST_DELAY_MS + 1, start_dis,
                  "BMS OK drops on the update that would otherwise enter driving");
    assert_relay_outputs(true, false, true);
    run_bsm_after(1, start_dis, "Shutdown releases both isolation relays");
    assert_relay_outputs(false, false, false);
}

static uint32_t open_sdc_after_sampling_gpio(void) {
    HAL_GetTick_fake.custom_fake = NULL;
    sdc_pin = GPIO_PIN_SET;
    return HAL_GetTick_fake.return_val;
}

void test_rtos_sdc_change_during_update_is_seen_on_the_next_gpio_sample(void) {
    start_precharge();
    finish_precharge();
    confirm_ir_plus();
    // The fake tick call changes the physical pin after GPIO_Read sampled it.
    HAL_GetTick_fake.custom_fake = open_sdc_after_sampling_gpio;

    run_bsm_after(1, delay_post_pc, "SDC opens while the BSM is checking the delay");
    assert_relay_outputs(true, false, true);
    run_bsm_after(1, start_dis, "The next GPIO sample sees the open SDC");
    run_bsm_after(1, start_dis, "Shutdown releases both isolation relays");
    assert_relay_outputs(false, false, false);
}

/**
 * @file test_adc_management.c
 * @brief Tests for Communications/src/adc_management.c.
 *
 * The DMA hardware is simulated by capturing the buffer the firmware hands to
 * HAL_ADC_Start_DMA, writing raw counts into it, then calling
 * HAL_ADC_ConvCpltCallback the way the DMA interrupt would.
 *
 * ADC2 is started with HAL_DMA_Start, which takes the buffer address as a
 * uint32_t. On a 64-bit PC that cast cuts the pointer in half, so the test
 * cannot write ADC2's buffer and temp_ambient always comes from a raw value
 * of 0.
 */
#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "adc_management.h"
#include "comms_config.h"
#include "hal_fakes.h"
#include "isr_sim.h"
#include "unity.h"

static ADC_TypeDef adc1_regs;
static ADC_TypeDef adc2_regs;
static DMA_HandleTypeDef adc2_dma;
static ADC_HandleTypeDef hadc1 = {.Instance = &adc1_regs};
static ADC_HandleTypeDef hadc2 = {.Instance = &adc2_regs, .DMA_Handle = &adc2_dma};

// The ADC1 buffer the firmware gave to DMA in adc_init()
static volatile uint16_t* adc1_dma_buffer;

// Runs adc_init() and remembers the ADC1 DMA buffer, so dma_transfer_complete()
// can write into it. Call it first in any test that uses the callback.
static void start_adcs(void) {
    adc2_regs.ISR = ADC_ISR_ADRDY;  // ADC2 reports ready at once, so the enable wait ends
    adc_init(&hadc1, &hadc2);
    adc1_dma_buffer = (volatile uint16_t*)HAL_ADC_Start_DMA_fake.arg1_val;
}

// What the DMA + interrupt do on the target: fill the buffer, then call back.
static void dma_transfer_complete(const uint16_t raw[ADC1_CHANNEL_COUNT]) {
    for (int i = 0; i < ADC1_CHANNEL_COUNT; i++) {
        adc1_dma_buffer[i] = raw[i];
    }
    HAL_ADC_ConvCpltCallback(&hadc1);
}

void setUp(void) {
    memset(&adc_data, 0, sizeof(adc_data));
    memset(&adc1_regs, 0, sizeof(adc1_regs));
    memset(&adc2_regs, 0, sizeof(adc2_regs));
    adc1_dma_buffer = NULL;
    hal_fakes_reset();
}

void tearDown(void) {}

// ---------------------------------------------------------------- adc_init

void test_init_calibrates_both_adcs_and_starts_dma(void) {
    start_adcs();

    TEST_ASSERT_EQUAL_UINT32(2, HAL_ADCEx_Calibration_Start_fake.call_count);
    TEST_ASSERT_EQUAL_PTR(&hadc1, HAL_ADCEx_Calibration_Start_fake.arg0_history[0]);
    TEST_ASSERT_EQUAL_PTR(&hadc2, HAL_ADCEx_Calibration_Start_fake.arg0_history[1]);

    TEST_ASSERT_EQUAL_UINT32(1, HAL_ADC_Start_DMA_fake.call_count);
    TEST_ASSERT_EQUAL_UINT32(ADC1_CHANNEL_COUNT, HAL_ADC_Start_DMA_fake.arg2_val);
    TEST_ASSERT_EQUAL_UINT32(ADC2_CHANNEL_COUNT, HAL_DMA_Start_fake.arg3_val);

    TEST_ASSERT_BITS_HIGH(ADC_CR_ADEN | ADC_CR_ADSTART, adc2_regs.CR);
    TEST_ASSERT_BITS_HIGH(ADC_CFGR_DMAEN | ADC_CFGR_DMACFG, adc2_regs.CFGR);
    TEST_ASSERT_EQUAL_UINT32(0, Error_Handler_fake.call_count);
}

void test_init_reports_error_when_calibration_fails(void) {
    HAL_ADCEx_Calibration_Start_fake.return_val = HAL_ERROR;

    start_adcs();

    TEST_ASSERT_EQUAL_UINT32(2, Error_Handler_fake.call_count);
}

// On the target Error_Handler never returns. This fake jumps back into the
// test instead, so firmware after the failing step doesn't run, as on the car.
static jmp_buf error_exit;
static void error_handler_does_not_return(void) { longjmp(error_exit, 1); }

void test_init_stops_after_calibration_failure(void) {
    HAL_ADCEx_Calibration_Start_fake.return_val = HAL_ERROR;
    Error_Handler_fake.custom_fake = error_handler_does_not_return;
    adc2_regs.ISR = ADC_ISR_ADRDY;

    if (setjmp(error_exit) == 0) {
        adc_init(&hadc1, &hadc2);
        TEST_FAIL_MESSAGE("adc_init returned after a calibration failure");
    }

    TEST_ASSERT_EQUAL_UINT32(1, Error_Handler_fake.call_count);
    TEST_ASSERT_EQUAL_UINT32(0, HAL_ADC_Start_DMA_fake.call_count);
    TEST_ASSERT_EQUAL_UINT32(0, HAL_DMA_Start_fake.call_count);
    TEST_ASSERT_BITS_LOW(ADC_CR_ADEN | ADC_CR_ADSTART, adc2_regs.CR);
}

// Calibration is only allowed while the ADC is disabled, so it must come
// before any conversion is started.
static HAL_StatusTypeDef calibration_checks_nothing_started(ADC_HandleTypeDef* hadc,
                                                            uint32_t mode) {
    (void)hadc;
    (void)mode;
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, HAL_ADC_Start_DMA_fake.call_count,
                                     "ADC1 conversions started before calibration finished");
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(0, HAL_DMA_Start_fake.call_count,
                                     "ADC2 DMA started before calibration finished");
    TEST_ASSERT_BITS_LOW_MESSAGE(ADC_CR_ADEN | ADC_CR_ADSTART, adc2_regs.CR,
                                 "ADC2 enabled before calibration finished");
    return HAL_OK;
}

void test_init_calibrates_before_starting_any_conversion(void) {
    HAL_ADCEx_Calibration_Start_fake.custom_fake = calibration_checks_nothing_started;

    start_adcs();

    TEST_ASSERT_EQUAL_UINT32(2, HAL_ADCEx_Calibration_Start_fake.call_count);
}

// ---------------------------------------------------------------- ADC2 manual start
//
// adc_init starts ADC2 by hand instead of through HAL_ADC_Start_DMA (see the
// TODO there: HAL hangs on the G474 when ADC1 is already running). These tests
// check that workaround's register sequence, not the module's behaviour.
// Delete this section when ADC2's pin moves to ADC1 and the workaround goes.

// Error_Handler never returns on the target. Here it does, so this sets ADRDY
// to let adc_init's wait loop exit after the error is reported.
static void set_adc2_ready(void) { adc2_regs.ISR = ADC_ISR_ADRDY; }

void test_init_reports_error_when_adc2_never_ready(void) {
    uint32_t ticks[] = {0, 0, ADC2_ENABLE_TIMEOUT_MS + 1};
    SET_RETURN_SEQ(HAL_GetTick, ticks, 3);
    adc2_regs.ISR = 0;
    Error_Handler_fake.custom_fake = set_adc2_ready;

    adc_init(&hadc1, &hadc2);

    TEST_ASSERT_EQUAL_UINT32(1, Error_Handler_fake.call_count);
}

// If ADC2 starts converting before its DMA channel is armed, the first
// results overrun with nowhere to go.
static HAL_StatusTypeDef dma_start_checks_adc2_not_started(DMA_HandleTypeDef* hdma, uint32_t src,
                                                           uint32_t dst, uint32_t len) {
    (void)hdma;
    (void)src;
    (void)dst;
    (void)len;
    TEST_ASSERT_BITS_LOW_MESSAGE(ADC_CR_ADEN | ADC_CR_ADSTART, adc2_regs.CR,
                                 "ADC2 enabled/started before its DMA was armed");
    return HAL_OK;
}

void test_init_arms_adc2_dma_before_enabling_adc2(void) {
    HAL_DMA_Start_fake.custom_fake = dma_start_checks_adc2_not_started;

    start_adcs();

    TEST_ASSERT_EQUAL_UINT32(1, HAL_DMA_Start_fake.call_count);
    TEST_ASSERT_BITS_HIGH(ADC_CR_ADSTART, adc2_regs.CR);
}

void test_init_adc2_dma_reads_adc2_data_register(void) {
    start_adcs();

    TEST_ASSERT_EQUAL_PTR(&adc2_dma, HAL_DMA_Start_fake.arg0_val);
    // The firmware casts the address to uint32_t (32-bit on the target), so
    // compare only the low 32 bits here on a 64-bit PC.
    TEST_ASSERT_EQUAL_HEX32((uint32_t)(uintptr_t)&adc2_regs.DR, HAL_DMA_Start_fake.arg1_val);
}

void test_init_marks_adc2_busy_for_hal(void) {
    start_adcs();

    TEST_ASSERT_EQUAL_UINT32(HAL_ADC_STATE_REG_BUSY, hadc2.State);
}

// HAL_GetTick for the ADC2 enable wait: returns ticks[] in order, and reports
// ADC2 ready on the last one.
static uint32_t wait_ticks[2];
static uint32_t wait_tick_calls;
static uint32_t tick_then_adc2_ready(void) {
    uint32_t now = wait_ticks[wait_tick_calls];
    if (++wait_tick_calls == 2) {
        adc2_regs.ISR = ADC_ISR_ADRDY;
    }
    return now;
}

void test_init_waiting_exactly_the_timeout_is_not_an_error(void) {
    wait_ticks[0] = 100;  // tickstart
    wait_ticks[1] = 100 + ADC2_ENABLE_TIMEOUT_MS;
    wait_tick_calls = 0;
    HAL_GetTick_fake.custom_fake = tick_then_adc2_ready;
    adc2_regs.ISR = 0;

    adc_init(&hadc1, &hadc2);

    TEST_ASSERT_EQUAL_UINT32(2, wait_tick_calls);
    TEST_ASSERT_EQUAL_UINT32(0, Error_Handler_fake.call_count);
}

void test_init_waiting_one_tick_past_the_timeout_is_an_error(void) {
    wait_ticks[0] = 100;
    wait_ticks[1] = 100 + ADC2_ENABLE_TIMEOUT_MS + 1;
    wait_tick_calls = 0;
    HAL_GetTick_fake.custom_fake = tick_then_adc2_ready;
    adc2_regs.ISR = 0;

    adc_init(&hadc1, &hadc2);

    TEST_ASSERT_EQUAL_UINT32(1, Error_Handler_fake.call_count);
}

// ---------------------------------------------------------------- temp_convert

void test_temp_convert_mid_scale_is_25C(void) {
    // Equal pull-up and NTC resistance -> half of Vref -> R/R25 = 1.0
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 25.0f, temp_convert(2048));
}

void test_temp_convert_interpolates_between_table_points(void) {
    // Halfway between 15C (1.505) and 20C (1.223) is R/R25 = 1.364.
    // R/R25 = raw / (4095 - raw): 2363 / 1732 = 1.3643, 49.9% of the way -> 17.49C.
    // Returning either table point (15 or 20) instead of interpolating fails.
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 17.49f, temp_convert(2363));
}

// The three clamp tests below pin down CURRENT behaviour. An open or shorted
// thermistor is reported as a normal reading at the table's end (-10C / 120C).
// On CAN -10C encodes to raw 0, so an unplugged sensor looks like a real cold
// reading and an overheating part would go unnoticed.
// TODO: report open/short as a sensor fault (per-signal status) instead, then
// change these to expect that status.

void test_temp_convert_full_scale_currently_clamps_to_minus_10C(void) {
    // 4095 counts: no voltage left across the pull-up (open thermistor)
    TEST_ASSERT_EQUAL_FLOAT(-10.0f, temp_convert(4095));
}

void test_temp_convert_resistance_above_table_currently_clamps_to_minus_10C(void) {
    // 3400 / (4095 - 3400) = 4.892, above the -10C entry (4.651)
    TEST_ASSERT_EQUAL_FLOAT(-10.0f, temp_convert(3400));
}

void test_temp_convert_zero_counts_currently_clamps_to_120C(void) {
    // 0 counts: R/R25 = 0, below the 120C entry (0.05136) (shorted thermistor)
    TEST_ASSERT_EQUAL_FLOAT(120.0f, temp_convert(0));
}

// Same table the firmware uses, built from the same config macro. (The
// firmware's TSENSE_LOOKUP isn't declared in any header.)
static const float TABLE[ADC_TSENSE_LOOKUP_SIZE][2] = ADC_TSENSE_LOOKUP_DATA;

// Raw count at which the divider gives exactly R/R25 = ratio.
// vadc / (Vref - vadc) * RPU / R25 = ratio, solved for vadc, in counts.
static uint16_t raw_for_ratio(float ratio) {
    float k = ratio * ADC_TSENSE_R25 / ADC_TSENSE_RPU;
    float vadc = ADC_TSENSE_VREF * k / (1.0f + k);
    return (uint16_t)(vadc / ADC_LSB_VOLTAGE + 0.5f);
}

void test_temp_convert_matches_every_table_point(void) {
    // Rounding to whole counts moves the input by up to half a count. The
    // table is flattest at 120C (~25 counts per 5C), so that is < 0.1C.
    for (int i = 0; i < ADC_TSENSE_LOOKUP_SIZE; i++) {
        char msg[48];
        snprintf(msg, sizeof(msg), "table row %d (%.0fC)", i, TABLE[i][0]);
        TEST_ASSERT_FLOAT_WITHIN_MESSAGE(0.15f, TABLE[i][0],
                                         temp_convert(raw_for_ratio(TABLE[i][1])), msg);
    }
}

void test_temp_convert_never_rises_as_counts_rise(void) {
    // More counts = more NTC resistance = colder. A wrong table segment or a
    // sign error in the interpolation shows up as a step the wrong way.
    float prev = temp_convert(0);
    for (uint32_t raw = 1; raw <= 4095; raw++) {
        float t = temp_convert((uint16_t)raw);
        if (t > prev) {
            char msg[64];
            snprintf(msg, sizeof(msg), "raw %u gave %.3fC, raw %u gave %.3fC", (unsigned)raw - 1,
                     prev, (unsigned)raw, t);
            TEST_FAIL_MESSAGE(msg);
        }
        prev = t;
    }
}

void test_temp_convert_output_always_in_table_range(void) {
    const float lo = TABLE[0][0];
    const float hi = TABLE[ADC_TSENSE_LOOKUP_SIZE - 1][0];
    for (uint32_t raw = 0; raw <= 4095; raw++) {
        float t = temp_convert((uint16_t)raw);
        TEST_ASSERT_FLOAT_IS_NOT_NAN(t);
        if (t < lo || t > hi) {
            char msg[48];
            snprintf(msg, sizeof(msg), "raw %u gave %.3fC", (unsigned)raw, t);
            TEST_FAIL_MESSAGE(msg);
        }
    }
}

// ---------------------------------------------------------------- callback

void test_callback_converts_every_channel(void) {
    start_adcs();
    const uint16_t raw[ADC1_CHANNEL_COUNT] = {1000, 2000, 2048, 2457, 4095};

    dma_transfer_complete(raw);

    // Voltages: raw * ADC_VSENSE_SCALAR
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1000 * ADC_VSENSE_SCALAR, adc_data.ts_vsense);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 2000 * ADC_VSENSE_SCALAR, adc_data.bat_vsense);

    // Temperatures: R/R25 = raw / (4095 - raw), then interpolate the NTC table.
    // 2048 -> R/R25 = 1.0005, 0.22% of the way from 25C (1.0) to 20C (1.223)
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 24.99f, adc_data.temp_precharge);
    // 2457 -> R/R25 = 1.5, 1.8% of the way from 15C (1.505) to 20C (1.223)
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 15.09f, adc_data.temp_power);
    // 4095 -> full scale, no voltage across the pull-up: clamps to -10C
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -10.0f, adc_data.temp_vsense);
}

void test_callback_zero_counts_is_zero_volts(void) {
    start_adcs();
    const uint16_t raw[ADC1_CHANNEL_COUNT] = {0, 0, 2048, 2048, 2048};

    dma_transfer_complete(raw);

    TEST_ASSERT_EQUAL_FLOAT(0.0f, adc_data.ts_vsense);
    TEST_ASSERT_EQUAL_FLOAT(0.0f, adc_data.bat_vsense);
}

void test_callback_full_scale_is_highest_measurable_voltage(void) {
    start_adcs();
    const uint16_t raw[ADC1_CHANNEL_COUNT] = {4095, 4095, 2048, 2048, 2048};

    dma_transfer_complete(raw);

    // A saturated sense input reads exactly this. Anything above it in the
    // real pack is reported as this value, not as an error.
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 4095 * ADC_VSENSE_SCALAR, adc_data.ts_vsense);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 4095 * ADC_VSENSE_SCALAR, adc_data.bat_vsense);
}

// Which ADC finished. ADC2's DMA is started with HAL_DMA_Start, which enables
// no completion interrupt, so on the target the callback only fires for ADC1
// and ADC1's completion is what keeps temp_ambient current. An ADC2 (or any
// other) completion must not overwrite the ADC1 fields from a buffer DMA may
// be part-way through writing.
//
// The ADC2 buffer can't be written from here (see the top of this file), so it
// always holds raw 0, which converts to 120C.

static const uint16_t SAMPLE_A[ADC1_CHANNEL_COUNT] = {1000, 1100, 1200, 1300, 1400};
static const uint16_t SAMPLE_B[ADC1_CHANNEL_COUNT] = {3000, 2900, 2800, 2700, 2600};

static void assert_adc1_fields_equal(const ADC_Inputs_t* expect, const ADC_Inputs_t* got) {
    TEST_ASSERT_EQUAL_FLOAT(expect->ts_vsense, got->ts_vsense);
    TEST_ASSERT_EQUAL_FLOAT(expect->bat_vsense, got->bat_vsense);
    TEST_ASSERT_EQUAL_FLOAT(expect->temp_precharge, got->temp_precharge);
    TEST_ASSERT_EQUAL_FLOAT(expect->temp_power, got->temp_power);
    TEST_ASSERT_EQUAL_FLOAT(expect->temp_vsense, got->temp_vsense);
}

void test_callback_from_adc1_also_refreshes_ambient(void) {
    start_adcs();

    dma_transfer_complete(SAMPLE_A);

    // ADC2 has no interrupt of its own on the target, so ADC1's completion is
    // what keeps temp_ambient current. Raw 0 -> 120C.
    TEST_ASSERT_EQUAL_FLOAT(120.0f, adc_data.temp_ambient);
}

void test_callback_from_adc2_does_not_touch_adc1_fields(void) {
    start_adcs();
    dma_transfer_complete(SAMPLE_A);
    const ADC_Inputs_t before = adc_data;
    adc_data.temp_ambient = -99.0f;  // so the update below is visible

    // ADC1's DMA has started writing the next sample, but ADC1 hasn't finished
    for (int i = 0; i < ADC1_CHANNEL_COUNT; i++) {
        adc1_dma_buffer[i] = SAMPLE_B[i];
    }
    HAL_ADC_ConvCpltCallback(&hadc2);

    assert_adc1_fields_equal(&before, &adc_data);
    TEST_ASSERT_EQUAL_FLOAT(120.0f, adc_data.temp_ambient);
}

void test_callback_from_unknown_adc_changes_nothing(void) {
    start_adcs();
    dma_transfer_complete(SAMPLE_A);
    const ADC_Inputs_t before = adc_data;
    for (int i = 0; i < ADC1_CHANNEL_COUNT; i++) {
        adc1_dma_buffer[i] = SAMPLE_B[i];
    }
    ADC_TypeDef other_regs = {0};
    ADC_HandleTypeDef other = {.Instance = &other_regs};

    HAL_ADC_ConvCpltCallback(&other);

    TEST_ASSERT_EQUAL_MEMORY(&before, &adc_data, sizeof(adc_data));
}

// ---------------------------------------------------------------- ISR vs main loop
//
// The DMA interrupt writes adc_data one field at a time while the main loop
// (adc_can, bsm_run) reads it one field at a time. If the interrupt lands in
// the middle of a read, the main loop gets some fields from one sample and
// some from the next. This test runs the interrupt nonstop on another thread,
// alternating between two very different samples, and checks that every
// read the main loop makes matches one sample or the other.
//
// When the main loop moves to RTOS tasks, update main_loop_read_adc() (and
// adc_isr() if the ISR changes) to match the new code, then rerun.

#define RACE_READS 1000000

static void adc_isr(void) {
    static int toggle;
    toggle ^= 1;
    dma_transfer_complete(toggle ? SAMPLE_A : SAMPLE_B);
}

// How the main loop gets ADC data today: straight from the global, field by
// field. volatile stops the compiler caching the values across loop passes,
// which the real main loop can't do either since it reads from another file.
static ADC_Inputs_t main_loop_read_adc(void) {
    const volatile ADC_Inputs_t* src = &adc_data;
    ADC_Inputs_t out;
    out.ts_vsense = src->ts_vsense;
    out.bat_vsense = src->bat_vsense;
    out.temp_ambient = src->temp_ambient;
    out.temp_vsense = src->temp_vsense;
    out.temp_power = src->temp_power;
    out.temp_precharge = src->temp_precharge;
    return out;
}

static bool same_sample(const ADC_Inputs_t* a, const ADC_Inputs_t* b) {
    return a->ts_vsense == b->ts_vsense && a->bat_vsense == b->bat_vsense &&
           a->temp_ambient == b->temp_ambient && a->temp_vsense == b->temp_vsense &&
           a->temp_power == b->temp_power && a->temp_precharge == b->temp_precharge;
}

void test_main_loop_never_reads_half_updated_adc_data(void) {
    start_adcs();
    // Work out what each whole sample looks like after conversion
    dma_transfer_complete(SAMPLE_B);
    const ADC_Inputs_t expect_b = adc_data;
    dma_transfer_complete(SAMPLE_A);
    const ADC_Inputs_t expect_a = adc_data;

    isr_sim_install_irq_fakes();
    isr_sim_start(adc_isr);

    uint32_t torn = 0, saw_a = 0, saw_b = 0;
    ADC_Inputs_t first_torn = {0};
    for (uint32_t i = 0; i < RACE_READS; i++) {
        ADC_Inputs_t got = main_loop_read_adc();
        if (same_sample(&got, &expect_a)) {
            saw_a++;
        } else if (same_sample(&got, &expect_b)) {
            saw_b++;
        } else if (torn++ == 0) {
            first_torn = got;
        }
    }

    uint32_t isr_runs = isr_sim_stop();

    // Make sure the two threads actually overlapped, otherwise a pass means nothing
    TEST_ASSERT_GREATER_THAN_UINT32_MESSAGE(1000, isr_runs, "ISR thread barely ran");
    TEST_ASSERT_TRUE_MESSAGE(saw_a > 0 && saw_b > 0, "main loop never saw both samples");

    if (torn > 0) {
        char msg[256];
        snprintf(msg, sizeof(msg),
                 "%lu of %d reads mixed two samples (ISR ran %lu times). First one: "
                 "ts=%.1f bat=%.1f precharge=%.1f power=%.1f vsense=%.1f",
                 (unsigned long)torn, RACE_READS, (unsigned long)isr_runs, first_torn.ts_vsense,
                 first_torn.bat_vsense, first_torn.temp_precharge, first_torn.temp_power,
                 first_torn.temp_vsense);
        TEST_FAIL_MESSAGE(msg);
    }
}

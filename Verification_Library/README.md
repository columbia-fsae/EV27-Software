# EV Verification Library

Bring-up checks for "is this chip actually connected?" on any CubeMX-generated STM32 project.

Each protocol has up to three levels:

| Level | Question | Example |
|---|---|---|
| peripheral | Is the peripheral on and healthy? | PE/SPE/UE bit set, no latched error, SDA/SCL not stuck |
| device | Does anything answer on the wire? | I2C ACK, CAN frame ACKed, SPI/UART echo |
| register | Does a known register hold the right value? | WHO_AM_I, JEDEC ID, BQ device ID |

Every function returns `ev_verify_status_t` (`EV_VERIFY_OK == 0`) and optionally fills an
`ev_verify_detail_t` with the HAL error and the expected/actual value. `ev_verify_status_str()`
gives a printable name.

## API

| Protocol | Functions |
|---|---|
| I2C | `ev_verify_i2c_peripheral`, `_device`, `_reg`, `_scan` |
| SPI | `ev_verify_spi_peripheral`, `_loopback` (MOSI-MISO jumper), `_read` (command then compare, e.g. JEDEC ID) |
| UART | `ev_verify_uart_peripheral`, `_loopback` (TX-RX jumper), `_query` |
| FDCAN (G4, U3) | `ev_verify_fdcan_peripheral`, `_bus` |
| bxCAN (F0, F3) | `ev_verify_can_peripheral`, `_bus` |
| ADC | `ev_verify_adc_in_range` |
| GPIO | `ev_verify_gpio_level`, `_pair` |

Sections compile only when the matching `HAL_xxx_MODULE_ENABLED` is defined in
`stm32xxxx_hal_conf.h`, so after a CubeMX regen the library follows the `.ioc` with no changes.

## Using it in a project

In the project's top-level `CMakeLists.txt` (path is relative to that file):

```cmake
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../Verification_Library ev_verify)

target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx
    ev_verify
)
```

The library takes its include paths, defines and HAL from the `stm32cubemx` target, and
includes the project's `main.h` to get the right `stm32xxxx_hal.h`. Override with
`-DEV_VERIFY_HAL_HEADER="\"other.h\""` if needed.

```c
#include "ev_verify.h"

ev_verify_detail_t d;
ev_verify_status_t s;

s = ev_verify_i2c_peripheral(&hi2c1, &d);          // bus healthy?
s = ev_verify_i2c_device(&hi2c1, 0x08, 10);        // BQ ACKs its address?

const uint8_t want = 0x6A;
s = ev_verify_i2c_reg(&hi2c1, 0x18, 0x0F, I2C_MEMADD_SIZE_8BIT,
                      NULL, 1, &want, NULL, 10, &d);   // WHO_AM_I
if (s != EV_VERIFY_OK) { /* ev_verify_status_str(s), d.expected, d.actual */ }

s = ev_verify_fdcan_bus(&hfdcan1, 0x7FF, 50, &d);  // anyone on the CAN bus?
```

## Tests

Host unit tests run the I2C/SPI/UART/GPIO decision logic against a scripted fake HAL:

```sh
cmake -S Verification_Library -B build-host -DEV_VERIFY_HOST_TESTS=ON
cmake --build build-host && ./build-host/ev_verify_host_tests
```

FDCAN, bxCAN and ADC are only compile-checked against the real HAL headers (U3, G4, F0); they
have not run on hardware or in the host tests.

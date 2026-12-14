# ag105: ESP-IDF driver for the Silvertel Ag105

Driver for the **Silvertel Ag105** Li-ion charge controller with solar MPPT, using the ESP-IDF
`i2c_master` API. It covers every I2C field in the datasheet (V1.1, Nov 2021): live
measurements, the decoded status byte, all EEPROM settings, firmware version, address change,
factory reset, and the LD (load-disable) pin.

- Version: **2.0.0**
- ESP-IDF: **6.1.1** (also works on 5.3 or later; the component depends on `esp_driver_i2c` and `esp_driver_gpio`)
- Target: ESP32 (any target with the `i2c_master` driver should work)

---

## Contents

1. [Wiring](#1-wiring)
2. [Quick start](#2-quick-start)
3. [Configuration](#3-configuration)
4. [API reference](#4-api-reference)
5. [Status byte](#5-status-byte)
6. [Settings reference](#6-settings-reference)
7. [Error handling](#7-error-handling)
8. [Implementation notes](#8-implementation-notes)
9. [Migrating from v1](#9-migrating-from-v1)

---

## 1. Wiring

| Ag105 pin | ESP32 (default) | Notes |
|---|---|---|
| SDA | GPIO21 | 10 kΩ pull-up to 3.3 V recommended |
| SCL | GPIO22 | 10 kΩ pull-up to 3.3 V recommended |
| LD  | GPIO5  | Optional. Pulled to Vin- = load **disabled** |
| Vin- | GND | The I2C interface is referenced to Vin- |

The bus works at 3 V and 5 V logic. The interface is unbuffered, so if the I2C lines run through a
long cable, add a buffer.

---

## 2. Quick start

```c
#include "ag105.h"

void app_main(void)
{
    ag105_config_t cfg = AG105_CONFIG_DEFAULT();   // I2C0, SDA 21, SCL 22, LD 5
    cfg.load_enabled_at_init = true;
    ESP_ERROR_CHECK(ag105_init(&cfg));

    // Settings live in EEPROM. A setter writes only when the value differs.
    ag105_set_charge_voltage(AG105_CHARGE_VOLTAGE_3S_12V3);
    ag105_set_charge_current(AG105_CHARGE_CURRENT_500MA);

    ag105_measurements_t m;
    while (1) {
        if (ag105_read_measurements(&m) == ESP_OK) {
            printf("Vbat %.2f V  Ichg %.3f A  Vin %.2f V\n",
                   m.battery_voltage_v, m.charge_current_a, m.input_voltage_v);
            ag105_log_status(&m.status);
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
```

`main/CMakeLists.txt` must list the component:

```cmake
idf_component_register(SRCS "app.c" INCLUDE_DIRS "." REQUIRES ag105)
```

---

## 3. Configuration

Start from `AG105_CONFIG_DEFAULT()` and change only the fields you need.

| Field | Default | Description |
|---|---|---|
| `bus` | `NULL` | Existing `i2c_master_bus_handle_t` to share. If `NULL`, the driver creates its own bus and deletes it in `ag105_deinit()`. |
| `i2c_port` | `I2C_NUM_0` | Used only when `bus == NULL`. |
| `sda_io` / `scl_io` | 21 / 22 | Used only when `bus == NULL`. |
| `internal_pullup` | `true` | Used only when `bus == NULL`. Too weak to replace external 10 kΩ pull-ups. |
| `address` | `0x30` | 7-bit address (0x01 to 0x7F). |
| `scl_speed_hz` | 100 000 | Must be ≤ 100 kHz. |
| `timeout_ms` | 100 | Timeout for each I2C transfer. |
| `max_retries` | 3 | Attempts for each read or write (minimum 1). |
| `retry_delay_ms` | 10 | Delay between attempts. |
| `ld_io` | `GPIO_NUM_5` | GPIO wired to LD, or `GPIO_NUM_NC` if not used. |
| `ld_disable_level` | 0 | `0`: LD wired directly; the pin runs open-drain and *enabled* releases it. `1`: LD driven through an inverting transistor; the pin runs push-pull. |
| `load_enabled_at_init` | `false` | Load output state right after `ag105_init()`. |

### Sharing the bus with other devices

```c
i2c_master_bus_handle_t bus;   // created elsewhere with i2c_new_master_bus()
ag105_config_t cfg = AG105_CONFIG_DEFAULT();
cfg.bus = bus;                 // the driver attaches to it but does not own it
ESP_ERROR_CHECK(ag105_init(&cfg));
```

---

## 4. API reference

Every function returns `esp_err_t` and writes its results through out-pointers.

### Lifecycle

| Function | Description |
|---|---|
| `ag105_init(const ag105_config_t *cfg)` | Creates or attaches the bus, adds the device, sets up LD, and probes the module. Pass `NULL` to use the defaults. On failure it releases everything it acquired. |
| `ag105_deinit(void)` | Removes the device, deletes the bus if the driver owns it, and resets the LD pin. |

### Measurements

| Function | Unit | Scale |
|---|---|---|
| `ag105_get_battery_voltage(float *v)` | V | raw × 0.064 |
| `ag105_get_charge_current(float *a)` | **A** | raw × 0.011 |
| `ag105_get_input_voltage(float *v)` | V | raw × 0.141 |
| `ag105_read_measurements(ag105_measurements_t *m)` | | Reads all three values plus the status byte. |

All measurements are 8-bit, so expect some quantisation error (for example 64 mV per step for
battery voltage). When Vin is below 9 V or the module is in an error state, it reports `0xFF`. The
single-value getters then return `ESP_ERR_INVALID_STATE`. `ag105_read_measurements()` still
returns `ESP_OK` and sets the affected fields to `NAN`.

### Status

| Function | Description |
|---|---|
| `ag105_get_status(ag105_status_t *s)` | Reads the current status byte from the module. |
| `ag105_decode_status(uint8_t raw, ag105_status_t *s)` | Decodes a raw status byte without any I2C traffic. |
| `ag105_genstat_to_str(ag105_genstat_t g)` | Returns a readable name such as `"charging"`. |
| `ag105_genstat_is_fault(ag105_genstat_t g)` | `true` for disconnect, OC/regulation, thermal shutdown, and timeout. |
| `ag105_log_status(const ag105_status_t *s)` | Logs one line: INFO normally, WARN on a fault or thermal limiting. |

### Settings (EEPROM)

| Setter | Getter | Value |
|---|---|---|
| `ag105_set_charge_voltage(ag105_charge_voltage_t)` | `ag105_get_charge_voltage(*)` | see [6.1](#61-charge-voltage-field-0x01) |
| `ag105_set_charge_current(ag105_charge_current_t)` | `ag105_get_charge_current_setting(*)` | see [6.2](#62-charge-current-field-0x00) |
| `ag105_set_mppt_voltage(float volts)` | `ag105_get_mppt_voltage(float *)` | 11.0 to 33.0 V |
| `ag105_set_mppt_external(void)` | (getter returns `ESP_ERR_NOT_SUPPORTED`) | Uses the MPPTS resistor (18 V when open) |
| `ag105_set_timeout_minutes(uint16_t)` | `ag105_get_timeout_minutes(*)` | 0 = off, up to 762 min |
| `ag105_set_recovery_minutes(uint16_t)` | `ag105_get_recovery_minutes(*)` | 0 = off, up to 762 min |
| `ag105_set_extended_jeita(bool)` | `ag105_get_extended_jeita(bool *)` | Allows charging up to 60 °C |
| `ag105_set_i2c_address(uint8_t)` | | 0x01 to 0x7F. The driver re-attaches at the new address. |
| `ag105_reset_memory(void)` | | Restores factory defaults (address returns to 0x30). |

The timers count in steps of about 3 minutes. The setters round **up**, so a non-zero request is
never turned into "disabled". For example, a 12-hour timeout is `ag105_set_timeout_minutes(720)`,
which stores raw `0xF0`.

### Miscellaneous

| Function | Description |
|---|---|
| `ag105_get_firmware_version(uint8_t *maj, uint8_t *min)` | Either pointer may be `NULL`. |
| `ag105_set_load_enabled(bool)` | Drives the LD pin. Returns `ESP_ERR_NOT_SUPPORTED` if `ld_io` is `GPIO_NUM_NC`. |
| `ag105_read_field(field, *data, *status)` | Raw read of any field. `status` may be `NULL`. |
| `ag105_write_field(field, value)` | Raw write to any field. It does not skip writes when the value is unchanged. |

The field IDs, masks and scale factors are in [`include/ag105_registers.h`](include/ag105_registers.h).

---

## 5. Status byte

The Ag105 sends a status byte in front of every data byte it returns.

| Bits | Field | `ag105_status_t` member |
|---|---|---|
| 0 to 2 | GENSTAT (see below) | `genstat` |
| 3 | MPPT enabled | `mppt_enabled` |
| 4 | Charge profile tracking input power | `power_tracking` |
| 5 | Constant-voltage phase | `constant_voltage` |
| 6 | Constant-current phase | `constant_current` |
| 7 | Limited by battery temperature | `thermal_limiting` |

| GENSTAT | Enum | Fault? |
|---|---|---|
| 0 | `AG105_GENSTAT_BATTERY_DISCONNECTED` | yes |
| 1 | `AG105_GENSTAT_LOW_POWER` | no |
| 2 | `AG105_GENSTAT_CHARGING` | no |
| 3 | `AG105_GENSTAT_FULLY_CHARGED` | no |
| 4 | `AG105_GENSTAT_BRING_UP_CHARGE` | no |
| 5 | `AG105_GENSTAT_OC_REGULATION_ERROR` | yes |
| 6 | `AG105_GENSTAT_THERMAL_SHUTDOWN` | yes |
| 7 | `AG105_GENSTAT_TIMEOUT_ERROR` | yes |

---

## 6. Settings reference

### 6.1 Charge voltage (field 0x01)

| Cells | 75 % | 80 % | 90 % | 100 % |
|---|---|---|---|---|
| 1S | `1S_3V9` (1) | `1S_4V0` (2) | `1S_4V1` (3) | `1S_4V2` (4) |
| 2S | `2S_7V8` (5) | `2S_8V0` (6) | `2S_8V2` (7) | `2S_8V4` (8) |
| 3S | `3S_11V7` (9) | `3S_12V0` (10) | `3S_12V3` (11) | `3S_12V6` (12) |

The percentages are usable capacity. Enum names take the prefix `AG105_CHARGE_VOLTAGE_`.
`AG105_CHARGE_VOLTAGE_EXTERNAL` (0) hands control to the RVS resistor (4.2 V when none is fitted).

### 6.2 Charge current (field 0x00)

| Value | Current | Cut-off | | Value | Current | Cut-off |
|---|---|---|---|---|---|---|
| 1 | 2500 mA | 250 mA | | 7 | 750 mA | 75 mA |
| 2 | 2000 mA | 200 mA | | 8 | 500 mA | 50 mA |
| 3 | 1750 mA | 175 mA | | 9 | 250 mA | 25 mA |
| 4 | 1500 mA | 150 mA | | 10 | 200 mA | 20 mA |
| 5 | 1250 mA | 125 mA | | 11 | 150 mA | 15 mA |
| 6 | 1000 mA | 100 mA | | 12 | 100 mA | 10 mA |

Enum names: `AG105_CHARGE_CURRENT_<n>MA`. `AG105_CHARGE_CURRENT_EXTERNAL` (0) hands control to the
RCS resistor (1000 mA when none is fitted). Pick 0.5 C to 1 C for your cell. Above 45 °C ambient,
derate according to datasheet Table 9.

### 6.3 MPPT threshold (field 0x02)

`V = 11 V + raw × 0.088 V`, where raw is 0 to 250. Raw values of 251 and above select the MPPTS
resistor (18 V when it is open). Charging starts only when Vin is above this threshold.

---

## 7. Error handling

| Code | Meaning |
|---|---|
| `ESP_OK` | Success |
| `ESP_ERR_INVALID_ARG` | NULL pointer or value out of range |
| `ESP_ERR_INVALID_STATE` | Driver not initialised or already initialised, or the measurement is invalid (`0xFF`) |
| `ESP_ERR_NOT_FOUND` | `ag105_init()`: the module did not ACK at the configured address |
| `ESP_ERR_NOT_SUPPORTED` | MPPT is on the external resistor, or no LD pin is configured |
| `ESP_ERR_TIMEOUT`, `ESP_FAIL`, … | I2C failure after all retries |

Each failed attempt is logged at WARN and a final failure at ERROR. Successful transfers are logged
only at DEBUG. To trace every transfer, set the `ag105` tag to DEBUG:

```c
esp_log_level_set("ag105", ESP_LOG_DEBUG);
```

---

## 8. Implementation notes

- **Read protocol.** A read is `[addr+W][field] STOP`, then `[addr+R][status][data]` (datasheet
  Fig. 8). The Ag105 needs the STOP, so the driver does not use a repeated-start
  `i2c_master_transmit_receive()`.
- **Thread safety.** A mutex covers each read's transmit and receive pair, so another task cannot
  slip a transfer between the field-ID write and the read. Any task may call the API.
- **EEPROM wear.** Setters read the current value first and write only when it differs. Calling
  them on every boot costs one read per setting and no EEPROM cycles.
- **LD pin.** With direct wiring the pin runs open-drain, so "enabled" releases LD and never drives
  3.3 V into the module. The level is set before the pin becomes an output, which avoids a glitch
  on the load at boot.
- **Single instance.** The driver supports one Ag105 per firmware image.

---

## 9. Migrating from v1

### API changes

| v1 | v2 |
|---|---|
| `ag105_initialize()` | `ag105_init(&cfg)` or `ag105_init(NULL)` |
| `float ag105_get_battery_voltage(void)` (returned -1 on error) | `esp_err_t ag105_get_battery_voltage(float *)` |
| `ag105_get_charge_current()` (printed as mA) | Returns **amps** through `float *` |
| `ag105_get_mppt_voltage()` | Now returns the threshold *setting* in volts |
| `uint8_t ag105_get_address()` | Removed; the address is in your config |
| `bool ag105_set_*(uint8_t)` | `esp_err_t ag105_set_*(typed value)` |
| `ag105_set_timeout(raw)` / `ag105_set_recovery_time(raw)` | `ag105_set_timeout_minutes()` / `ag105_set_recovery_minutes()` |
| `ag105_set_jeita_profile(uint8_t)` | `ag105_set_extended_jeita(bool)` |
| `ag105_read_register(reg, *status, *data)` → `bool` | `ag105_read_field(field, *data, *status)` → `esp_err_t` |
| `ag105_status(raw)` (logged on every read) | `ag105_decode_status()` + `ag105_log_status()` (on demand) |
| `charge_voltage_*` / `charge_current_*mh` macros in `main/` | `AG105_CHARGE_VOLTAGE_*` / `AG105_CHARGE_CURRENT_*MA` enums in `ag105.h` |

### Bugs fixed in v2

- **`ag105_reset_memory()` crashed.** It cast `0xE6` to a pointer and passed it to
  `i2c_master_transmit`.
- **Wrong SCL speed.** `scl_speed_hz` was set to the enum `I2C_CLK_SRC_APB` instead of 100 kHz.
- **Wrong timeout unit.** I2C timeouts were divided by `portTICK_PERIOD_MS`, but the API takes
  milliseconds. Writes also used `-1`, which waits forever.
- **Wrong MPPT scaling.** `ag105_get_mppt_voltage()` used the input-voltage scale (0.141) instead of
  11 V + raw × 0.088.
- **Link errors.** `ag105_registers.h` *defined* the variables `ag105_dev_handle`,
  `ag105_bus_handle` and `TAG`, so including it from two files broke the link.
- **Missing includes.** `ag105.h` did not include `esp_err.h`, `stdint.h` or `stdbool.h`.
- **Ambiguous error values.** The `uint8_t` getters returned `-1`, which reads back as `255` and
  cannot be told apart from real data.
- **Invalid measurements passed as data.** A `0xFF` reading (Vin below 9 V) was turned into
  16.3 V, 2.8 A, and so on.
- **No cleanup on init failure.** The bus leaked if adding the device failed. The firmware-version
  getters were also not declared in the header.
- **Log flooding.** Every read logged the full status at INFO level (about 6 lines × 3 reads every
  500 ms).

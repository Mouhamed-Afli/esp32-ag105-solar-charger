/**
 * @file    ag105.h
 * @brief   ESP-IDF driver for the Silvertel Ag105 solar MPPT Li-ion charge controller.
 * @version 2.0.0
 *
 * @details The Ag105 is controlled over I2C (default address 0x30, 100 kHz).
 *          Every read returns a status byte followed by the requested data byte;
 *          the driver decodes the status byte into ::ag105_status_t and caches it.
 *
 *          All functions return `esp_err_t`:
 *          - `ESP_OK`                 success
 *          - `ESP_ERR_INVALID_ARG`    NULL pointer or value out of range
 *          - `ESP_ERR_INVALID_STATE`  driver not initialised, or the module reports
 *                                     no valid measurement (raw value 0xFF)
 *          - `ESP_ERR_TIMEOUT`, ...   I2C error after all retries
 *
 *          The driver is thread safe: every I2C transaction is serialised with a mutex.
 *
 * @attention
 *  COPYRIGHT (c) 2025 INSPIRETECH Company. All rights reserved.
 */
#ifndef AG105_H
#define AG105_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "ag105_registers.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * Types
 * ========================================================================= */

/** GENSTAT field (status byte bits 0..2). */
typedef enum {
    AG105_GENSTAT_BATTERY_DISCONNECTED = 0,
    AG105_GENSTAT_LOW_POWER            = 1,
    AG105_GENSTAT_CHARGING             = 2,
    AG105_GENSTAT_FULLY_CHARGED        = 3,
    AG105_GENSTAT_BRING_UP_CHARGE      = 4,
    AG105_GENSTAT_OC_REGULATION_ERROR  = 5,
    AG105_GENSTAT_THERMAL_SHUTDOWN     = 6,
    AG105_GENSTAT_TIMEOUT_ERROR        = 7,
} ag105_genstat_t;

/** Decoded status byte. */
typedef struct {
    uint8_t         raw;              /**< Raw status byte as received.            */
    ag105_genstat_t genstat;          /**< General state (bits 0..2).              */
    bool            mppt_enabled;     /**< Bit 3: MPPT enabled.                    */
    bool            power_tracking;   /**< Bit 4: charge profile tracks input power.*/
    bool            constant_voltage; /**< Bit 5: CV phase.                        */
    bool            constant_current; /**< Bit 6: CC phase.                        */
    bool            thermal_limiting; /**< Bit 7: limited by battery temperature.  */
} ag105_status_t;

/** Charge voltage setting (field 0x01, datasheet Table 3). */
typedef enum {
    AG105_CHARGE_VOLTAGE_EXTERNAL = 0,  /**< Use RVS resistor (4.2 V if not fitted). */
    AG105_CHARGE_VOLTAGE_1S_3V9   = 1,
    AG105_CHARGE_VOLTAGE_1S_4V0   = 2,
    AG105_CHARGE_VOLTAGE_1S_4V1   = 3,
    AG105_CHARGE_VOLTAGE_1S_4V2   = 4,
    AG105_CHARGE_VOLTAGE_2S_7V8   = 5,
    AG105_CHARGE_VOLTAGE_2S_8V0   = 6,
    AG105_CHARGE_VOLTAGE_2S_8V2   = 7,
    AG105_CHARGE_VOLTAGE_2S_8V4   = 8,
    AG105_CHARGE_VOLTAGE_3S_11V7  = 9,
    AG105_CHARGE_VOLTAGE_3S_12V0  = 10,
    AG105_CHARGE_VOLTAGE_3S_12V3  = 11,
    AG105_CHARGE_VOLTAGE_3S_12V6  = 12,
} ag105_charge_voltage_t;

/** Constant-current charge setting (field 0x00, datasheet Table 4). Cut-off = 10 %. */
typedef enum {
    AG105_CHARGE_CURRENT_EXTERNAL = 0,  /**< Use RCS resistor (1000 mA if not fitted). */
    AG105_CHARGE_CURRENT_2500MA   = 1,
    AG105_CHARGE_CURRENT_2000MA   = 2,
    AG105_CHARGE_CURRENT_1750MA   = 3,
    AG105_CHARGE_CURRENT_1500MA   = 4,
    AG105_CHARGE_CURRENT_1250MA   = 5,
    AG105_CHARGE_CURRENT_1000MA   = 6,
    AG105_CHARGE_CURRENT_750MA    = 7,
    AG105_CHARGE_CURRENT_500MA    = 8,
    AG105_CHARGE_CURRENT_250MA    = 9,
    AG105_CHARGE_CURRENT_200MA    = 10,
    AG105_CHARGE_CURRENT_150MA    = 11,
    AG105_CHARGE_CURRENT_100MA    = 12,
} ag105_charge_current_t;

/** Snapshot of all live measurements. Invalid readings (raw 0xFF) are set to NAN. */
typedef struct {
    float          battery_voltage_v;
    float          charge_current_a;
    float          input_voltage_v;
    ag105_status_t status;            /**< Status byte received with the last read. */
} ag105_measurements_t;

/** Driver configuration. Start from ::AG105_CONFIG_DEFAULT() and override fields. */
typedef struct {
    /* I2C bus */
    i2c_master_bus_handle_t bus;      /**< Existing bus to attach to, or NULL to let
                                           the driver create (and own) one.         */
    i2c_port_num_t i2c_port;          /**< Used only when bus == NULL.              */
    gpio_num_t     sda_io;            /**< Used only when bus == NULL.              */
    gpio_num_t     scl_io;            /**< Used only when bus == NULL.              */
    bool           internal_pullup;   /**< Used only when bus == NULL. External 10k
                                           pull-ups are still recommended.         */
    /* Device */
    uint8_t        address;           /**< 7-bit I2C address (default 0x30).        */
    uint32_t       scl_speed_hz;      /**< <= 100 kHz.                              */
    int            timeout_ms;        /**< Per-transfer timeout.                    */
    uint8_t        max_retries;       /**< Attempts per transaction (>= 1).          */
    uint32_t       retry_delay_ms;    /**< Delay between attempts.                  */
    /* Load-disable (LD) pin */
    gpio_num_t     ld_io;             /**< GPIO wired to LD, or GPIO_NUM_NC.        */
    uint8_t        ld_disable_level;  /**< Level that disables the load: 0 when LD is
                                           wired directly (pin is driven open-drain),
                                           1 when driven through an inverting
                                           transistor (pin is driven push-pull).    */
    bool           load_enabled_at_init; /**< Initial state of the load output.     */
} ag105_config_t;

/** Default configuration: I2C0, SDA=21, SCL=22, 100 kHz, LD on GPIO5 (direct). */
#define AG105_CONFIG_DEFAULT() {                     \
    .bus                  = NULL,                    \
    .i2c_port             = I2C_NUM_0,               \
    .sda_io               = GPIO_NUM_21,             \
    .scl_io               = GPIO_NUM_22,             \
    .internal_pullup      = true,                    \
    .address              = AG105_DEFAULT_I2C_ADDRESS, \
    .scl_speed_hz         = AG105_I2C_MAX_FREQ_HZ,   \
    .timeout_ms           = 100,                     \
    .max_retries          = 3,                       \
    .retry_delay_ms       = 10,                      \
    .ld_io                = GPIO_NUM_5,              \
    .ld_disable_level     = 0,                       \
    .load_enabled_at_init = false,                   \
}

/* ============================================================================
 * Lifecycle
 * ========================================================================= */

/**
 * @brief Initialise the driver: create/attach the I2C bus, add the device,
 *        configure the LD pin and probe the module.
 *
 * @param config Configuration, or NULL to use ::AG105_CONFIG_DEFAULT().
 * @return ESP_OK, ESP_ERR_INVALID_STATE if already initialised,
 *         ESP_ERR_NOT_FOUND if the module does not ACK, or an I2C/GPIO error.
 *         On failure every resource acquired so far is released.
 */
esp_err_t ag105_init(const ag105_config_t *config);

/** @brief Release the device, the bus (if the driver created it) and the mutex. */
esp_err_t ag105_deinit(void);

/* ============================================================================
 * Low-level field access
 * ========================================================================= */

/**
 * @brief Read one field. Protocol: [addr+W][field] STOP, [addr+R][status][data].
 * @param field  Field ID (AG105_REG_*).
 * @param data   Out: data byte.
 * @param status Out (optional, may be NULL): decoded status byte.
 */
esp_err_t ag105_read_field(uint8_t field, uint8_t *data, ag105_status_t *status);

/** @brief Write one field. Protocol: [addr+W][field][data]. Retries on failure. */
esp_err_t ag105_write_field(uint8_t field, uint8_t value);

/* ============================================================================
 * Status
 * ========================================================================= */

/** @brief Query the module and return the current decoded status. */
esp_err_t ag105_get_status(ag105_status_t *status);

/** @brief Decode a raw status byte (no I2C traffic). */
void ag105_decode_status(uint8_t raw, ag105_status_t *status);

/** @brief Human-readable name of a GENSTAT value. Never returns NULL. */
const char *ag105_genstat_to_str(ag105_genstat_t genstat);

/** @brief True for GENSTAT values that indicate a fault (disconnect, OC, thermal, timeout). */
bool ag105_genstat_is_fault(ag105_genstat_t genstat);

/** @brief Log a decoded status at INFO (normal) or WARN (fault) level. */
void ag105_log_status(const ag105_status_t *status);

/* ============================================================================
 * Measurements
 * All return ESP_ERR_INVALID_STATE if the module reports 0xFF
 * (Vin < 9 V or error state).
 * ========================================================================= */

esp_err_t ag105_get_battery_voltage(float *volts);
esp_err_t ag105_get_charge_current(float *amps);
esp_err_t ag105_get_input_voltage(float *volts);

/**
 * @brief Read battery voltage, charge current and input voltage in one call.
 * @return ESP_OK if all I2C transfers succeeded (individual invalid readings are NAN),
 *         otherwise the first I2C error.
 */
esp_err_t ag105_read_measurements(ag105_measurements_t *out);

/** @brief Read firmware version (either pointer may be NULL). */
esp_err_t ag105_get_firmware_version(uint8_t *major, uint8_t *minor);

/* ============================================================================
 * Settings (stored in the module EEPROM)
 * Setters read the field first and only write when the value differs,
 * so they are cheap and EEPROM-friendly to call on every boot.
 * ========================================================================= */

esp_err_t ag105_set_charge_voltage(ag105_charge_voltage_t setting);
esp_err_t ag105_get_charge_voltage(ag105_charge_voltage_t *setting);

esp_err_t ag105_set_charge_current(ag105_charge_current_t setting);
esp_err_t ag105_get_charge_current_setting(ag105_charge_current_t *setting);

/**
 * @brief Set the MPPT threshold voltage.
 * @param volts 11.0 .. 33.0 V (resolution ~0.088 V).
 */
esp_err_t ag105_set_mppt_voltage(float volts);

/** @brief Hand MPPT threshold back to the MPPTS resistor (18 V if open). */
esp_err_t ag105_set_mppt_external(void);

/**
 * @brief Read the MPPT threshold setting.
 * @return ESP_ERR_NOT_SUPPORTED if the resistor setting is in use (raw >= 251).
 */
esp_err_t ag105_get_mppt_voltage(float *volts);

/**
 * @brief Charge timeout. 0 disables. Rounded up to 3-minute steps, max 762 min.
 */
esp_err_t ag105_set_timeout_minutes(uint16_t minutes);
esp_err_t ag105_get_timeout_minutes(uint16_t *minutes);

/**
 * @brief Major-error recovery time. 0 disables. Rounded up to 3-minute steps, max 762 min.
 */
esp_err_t ag105_set_recovery_minutes(uint16_t minutes);
esp_err_t ag105_get_recovery_minutes(uint16_t *minutes);

/** @brief Enable charging up to 60 degC at reduced voltage (Extended JEITA). */
esp_err_t ag105_set_extended_jeita(bool enable);
esp_err_t ag105_get_extended_jeita(bool *enabled);

/**
 * @brief Change the module I2C address (0x01..0x7F, stored in EEPROM)
 *        and re-attach the driver at the new address.
 */
esp_err_t ag105_set_i2c_address(uint8_t new_address);

/** @brief Restore every EEPROM setting to factory defaults. */
esp_err_t ag105_reset_memory(void);

/* ============================================================================
 * Load output (LD pin)
 * ========================================================================= */

/**
 * @brief Enable or disable the Vload output via the LD pin.
 * @return ESP_ERR_NOT_SUPPORTED if no LD GPIO was configured.
 */
esp_err_t ag105_set_load_enabled(bool enable);

#ifdef __cplusplus
}
#endif

#endif /* AG105_H */

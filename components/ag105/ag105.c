/**
 * @file    ag105.c
 * @brief   ESP-IDF driver for the Silvertel Ag105 solar MPPT Li-ion charge controller.
 * @version 2.0.0
 *
 * @attention
 *  COPYRIGHT (c) 2025 INSPIRETECH Company. All rights reserved.
 */
#include <math.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_log.h"

#include "ag105.h"

static const char *TAG = "ag105";

/* ============================================================================
 * Driver context (single instance)
 * ========================================================================= */

typedef struct {
    bool                    initialised;
    bool                    owns_bus;
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    SemaphoreHandle_t       lock;
    ag105_config_t          cfg;
} ag105_ctx_t;

static ag105_ctx_t s_ctx;

#define AG105_CHECK_INIT() \
    ESP_RETURN_ON_FALSE(s_ctx.initialised, ESP_ERR_INVALID_STATE, TAG, "not initialised")

static inline void ctx_lock(void)   { xSemaphoreTake(s_ctx.lock, portMAX_DELAY); }
static inline void ctx_unlock(void) { xSemaphoreGive(s_ctx.lock); }

static inline void retry_delay(void)
{
    vTaskDelay(pdMS_TO_TICKS(s_ctx.cfg.retry_delay_ms));
}

/* ============================================================================
 * Device attach / detach helpers
 * ========================================================================= */

static esp_err_t attach_device(uint8_t address)
{
    const i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = address,
        .scl_speed_hz    = s_ctx.cfg.scl_speed_hz,
    };
    return i2c_master_bus_add_device(s_ctx.bus, &dev_cfg, &s_ctx.dev);
}

static void release_resources(void)
{
    if (s_ctx.dev) {
        i2c_master_bus_rm_device(s_ctx.dev);
        s_ctx.dev = NULL;
    }
    if (s_ctx.bus && s_ctx.owns_bus) {
        i2c_del_master_bus(s_ctx.bus);
    }
    s_ctx.bus = NULL;
    s_ctx.owns_bus = false;
    if (s_ctx.lock) {
        vSemaphoreDelete(s_ctx.lock);
        s_ctx.lock = NULL;
    }
    if (s_ctx.cfg.ld_io != GPIO_NUM_NC) {
        gpio_reset_pin(s_ctx.cfg.ld_io);
    }
    s_ctx.initialised = false;
}

static esp_err_t ld_write(bool load_enabled)
{
    const uint32_t level = load_enabled ? !s_ctx.cfg.ld_disable_level
                                        : s_ctx.cfg.ld_disable_level;
    return gpio_set_level(s_ctx.cfg.ld_io, level);
}

static esp_err_t configure_ld_pin(void)
{
    if (s_ctx.cfg.ld_io == GPIO_NUM_NC) {
        return ESP_OK;
    }
    /* Direct wiring (disable level 0): open-drain, so "enabled" releases the pin
     * instead of driving 3.3 V into the module. Inverting stage: push-pull. */
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << s_ctx.cfg.ld_io,
        .mode         = s_ctx.cfg.ld_disable_level ? GPIO_MODE_OUTPUT : GPIO_MODE_OUTPUT_OD,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    /* Set the level before switching to output to avoid a glitch on the load. */
    ESP_RETURN_ON_ERROR(ld_write(s_ctx.cfg.load_enabled_at_init), TAG, "LD level");
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "LD gpio_config");
    return ld_write(s_ctx.cfg.load_enabled_at_init);
}

/* ============================================================================
 * Lifecycle
 * ========================================================================= */

esp_err_t ag105_init(const ag105_config_t *config)
{
    ESP_RETURN_ON_FALSE(!s_ctx.initialised, ESP_ERR_INVALID_STATE, TAG, "already initialised");

    const ag105_config_t defaults = AG105_CONFIG_DEFAULT();
    s_ctx.cfg = config ? *config : defaults;

    ESP_RETURN_ON_FALSE(s_ctx.cfg.address >= AG105_I2C_ADDRESS_MIN &&
                        s_ctx.cfg.address <= AG105_I2C_ADDRESS_MAX,
                        ESP_ERR_INVALID_ARG, TAG, "bad address 0x%02X", s_ctx.cfg.address);
    ESP_RETURN_ON_FALSE(s_ctx.cfg.scl_speed_hz > 0 &&
                        s_ctx.cfg.scl_speed_hz <= AG105_I2C_MAX_FREQ_HZ,
                        ESP_ERR_INVALID_ARG, TAG, "SCL must be 1..100000 Hz");
    if (s_ctx.cfg.max_retries == 0) {
        s_ctx.cfg.max_retries = 1;
    }

    esp_err_t ret = ESP_OK;

    s_ctx.lock = xSemaphoreCreateMutex();
    ESP_GOTO_ON_FALSE(s_ctx.lock, ESP_ERR_NO_MEM, fail, TAG, "mutex");

    if (s_ctx.cfg.bus) {
        s_ctx.bus = s_ctx.cfg.bus;
        s_ctx.owns_bus = false;
    } else {
        const i2c_master_bus_config_t bus_cfg = {
            .clk_source        = I2C_CLK_SRC_DEFAULT,
            .i2c_port          = s_ctx.cfg.i2c_port,
            .sda_io_num        = s_ctx.cfg.sda_io,
            .scl_io_num        = s_ctx.cfg.scl_io,
            .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = s_ctx.cfg.internal_pullup,
        };
        ESP_GOTO_ON_ERROR(i2c_new_master_bus(&bus_cfg, &s_ctx.bus), fail, TAG, "create bus");
        s_ctx.owns_bus = true;
    }

    ESP_GOTO_ON_ERROR(attach_device(s_ctx.cfg.address), fail, TAG, "add device");
    ESP_GOTO_ON_ERROR(configure_ld_pin(), fail, TAG, "LD pin");

    ret = i2c_master_probe(s_ctx.bus, s_ctx.cfg.address, s_ctx.cfg.timeout_ms);
    ESP_GOTO_ON_FALSE(ret == ESP_OK, ESP_ERR_NOT_FOUND, fail, TAG,
                      "no ACK at 0x%02X (%s)", s_ctx.cfg.address, esp_err_to_name(ret));

    s_ctx.initialised = true;
    ESP_LOGI(TAG, "initialised at 0x%02X", s_ctx.cfg.address);
    return ESP_OK;

fail:
    release_resources();
    return ret;
}

esp_err_t ag105_deinit(void)
{
    AG105_CHECK_INIT();
    release_resources();
    return ESP_OK;
}

/* ============================================================================
 * Low-level field access
 * ========================================================================= */

void ag105_decode_status(uint8_t raw, ag105_status_t *status)
{
    if (!status) {
        return;
    }
    status->raw              = raw;
    status->genstat          = (ag105_genstat_t)(raw & AG105_STATUS_GENSTAT_MASK);
    status->mppt_enabled     = raw & AG105_STATUS_MPPT_EN_BIT;
    status->power_tracking   = raw & AG105_STATUS_POWER_TRACKING_BIT;
    status->constant_voltage = raw & AG105_STATUS_CONST_VOLTAGE_BIT;
    status->constant_current = raw & AG105_STATUS_CONST_CURRENT_BIT;
    status->thermal_limiting = raw & AG105_STATUS_THERMAL_LIMIT_BIT;
}

esp_err_t ag105_read_field(uint8_t field, uint8_t *data, ag105_status_t *status)
{
    AG105_CHECK_INIT();
    ESP_RETURN_ON_FALSE(data, ESP_ERR_INVALID_ARG, TAG, "data is NULL");

    uint8_t rx[2] = {0};
    esp_err_t ret = ESP_FAIL;

    ctx_lock();
    for (uint8_t attempt = 1; attempt <= s_ctx.cfg.max_retries; attempt++) {
        /* The Ag105 requires a STOP between the field ID and the read
         * (datasheet Fig. 8), so a combined repeated-start transfer is not used. */
        ret = i2c_master_transmit(s_ctx.dev, &field, 1, s_ctx.cfg.timeout_ms);
        if (ret == ESP_OK) {
            ret = i2c_master_receive(s_ctx.dev, rx, sizeof(rx), s_ctx.cfg.timeout_ms);
            if (ret == ESP_OK) {
                break;
            }
        }
        ESP_LOGW(TAG, "read 0x%02X attempt %u/%u: %s",
                 field, attempt, s_ctx.cfg.max_retries, esp_err_to_name(ret));
        if (attempt < s_ctx.cfg.max_retries) {
            retry_delay();
        }
    }
    ctx_unlock();

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "read 0x%02X failed: %s", field, esp_err_to_name(ret));
        return ret;
    }

    *data = rx[1];
    ag105_decode_status(rx[0], status);
    ESP_LOGD(TAG, "read 0x%02X -> status 0x%02X data 0x%02X", field, rx[0], rx[1]);
    return ESP_OK;
}

esp_err_t ag105_write_field(uint8_t field, uint8_t value)
{
    AG105_CHECK_INIT();

    const uint8_t tx[2] = {field, value};
    esp_err_t ret = ESP_FAIL;

    ctx_lock();
    for (uint8_t attempt = 1; attempt <= s_ctx.cfg.max_retries; attempt++) {
        ret = i2c_master_transmit(s_ctx.dev, tx, sizeof(tx), s_ctx.cfg.timeout_ms);
        if (ret == ESP_OK) {
            break;
        }
        ESP_LOGW(TAG, "write 0x%02X attempt %u/%u: %s",
                 field, attempt, s_ctx.cfg.max_retries, esp_err_to_name(ret));
        if (attempt < s_ctx.cfg.max_retries) {
            retry_delay();
        }
    }
    ctx_unlock();

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "write 0x%02X failed: %s", field, esp_err_to_name(ret));
        return ret;
    }
    ESP_LOGD(TAG, "write 0x%02X <- 0x%02X", field, value);
    return ESP_OK;
}

/** Write only if the stored value differs (saves EEPROM cycles and bus time). */
static esp_err_t update_field(uint8_t field, uint8_t value)
{
    uint8_t current;
    ESP_RETURN_ON_ERROR(ag105_read_field(field, &current, NULL), TAG, "read-back 0x%02X", field);
    if (current == value) {
        ESP_LOGD(TAG, "0x%02X already 0x%02X, skipping write", field, value);
        return ESP_OK;
    }
    ESP_RETURN_ON_ERROR(ag105_write_field(field, value), TAG, "write 0x%02X", field);
    ESP_LOGI(TAG, "field 0x%02X: 0x%02X -> 0x%02X", field, current, value);
    return ESP_OK;
}

/* ============================================================================
 * Status
 * ========================================================================= */

esp_err_t ag105_get_status(ag105_status_t *status)
{
    ESP_RETURN_ON_FALSE(status, ESP_ERR_INVALID_ARG, TAG, "status is NULL");
    uint8_t unused;
    /* Any read returns the status byte; the major firmware field is read-only and cheap. */
    return ag105_read_field(AG105_REG_FW_VERSION_MAJOR, &unused, status);
}

const char *ag105_genstat_to_str(ag105_genstat_t genstat)
{
    static const char *const names[] = {
        [AG105_GENSTAT_BATTERY_DISCONNECTED] = "battery disconnected",
        [AG105_GENSTAT_LOW_POWER]            = "low power",
        [AG105_GENSTAT_CHARGING]             = "charging",
        [AG105_GENSTAT_FULLY_CHARGED]        = "fully charged",
        [AG105_GENSTAT_BRING_UP_CHARGE]      = "bring-up charge",
        [AG105_GENSTAT_OC_REGULATION_ERROR]  = "OC/regulation error",
        [AG105_GENSTAT_THERMAL_SHUTDOWN]     = "thermal shutdown",
        [AG105_GENSTAT_TIMEOUT_ERROR]        = "timeout error",
    };
    return ((unsigned)genstat < sizeof(names) / sizeof(names[0])) ? names[genstat] : "unknown";
}

bool ag105_genstat_is_fault(ag105_genstat_t genstat)
{
    switch (genstat) {
    case AG105_GENSTAT_BATTERY_DISCONNECTED:
    case AG105_GENSTAT_OC_REGULATION_ERROR:
    case AG105_GENSTAT_THERMAL_SHUTDOWN:
    case AG105_GENSTAT_TIMEOUT_ERROR:
        return true;
    default:
        return false;
    }
}

void ag105_log_status(const ag105_status_t *status)
{
    if (!status) {
        return;
    }
    const esp_log_level_t lvl = ag105_genstat_is_fault(status->genstat) || status->thermal_limiting
                              ? ESP_LOG_WARN : ESP_LOG_INFO;
    ESP_LOG_LEVEL(lvl, TAG, "status 0x%02X: %s%s%s%s%s%s",
                  status->raw,
                  ag105_genstat_to_str(status->genstat),
                  status->mppt_enabled     ? ", MPPT on"          : "",
                  status->power_tracking   ? ", tracking power"   : "",
                  status->constant_voltage ? ", CV"               : "",
                  status->constant_current ? ", CC"               : "",
                  status->thermal_limiting ? ", THERMAL LIMITING" : "");
}

/* ============================================================================
 * Measurements
 * ========================================================================= */

static esp_err_t read_scaled(uint8_t field, float scale, float *out, ag105_status_t *status)
{
    ESP_RETURN_ON_FALSE(out, ESP_ERR_INVALID_ARG, TAG, "out is NULL");
    uint8_t raw;
    ESP_RETURN_ON_ERROR(ag105_read_field(field, &raw, status), TAG, "field 0x%02X", field);
    if (raw == AG105_MEAS_INVALID) {
        *out = NAN;
        return ESP_ERR_INVALID_STATE;
    }
    *out = raw * scale;
    return ESP_OK;
}

esp_err_t ag105_get_battery_voltage(float *volts)
{
    return read_scaled(AG105_REG_MEAS_BATTERY_VOLTAGE, AG105_SCALE_BATTERY_V, volts, NULL);
}

esp_err_t ag105_get_charge_current(float *amps)
{
    return read_scaled(AG105_REG_MEAS_CHARGE_CURRENT, AG105_SCALE_CHARGE_A, amps, NULL);
}

esp_err_t ag105_get_input_voltage(float *volts)
{
    return read_scaled(AG105_REG_MEAS_INPUT_VOLTAGE, AG105_SCALE_INPUT_V, volts, NULL);
}

esp_err_t ag105_read_measurements(ag105_measurements_t *out)
{
    ESP_RETURN_ON_FALSE(out, ESP_ERR_INVALID_ARG, TAG, "out is NULL");

    const struct { uint8_t field; float scale; float *dst; } items[] = {
        { AG105_REG_MEAS_BATTERY_VOLTAGE, AG105_SCALE_BATTERY_V, &out->battery_voltage_v },
        { AG105_REG_MEAS_CHARGE_CURRENT,  AG105_SCALE_CHARGE_A,  &out->charge_current_a  },
        { AG105_REG_MEAS_INPUT_VOLTAGE,   AG105_SCALE_INPUT_V,   &out->input_voltage_v   },
    };

    for (size_t i = 0; i < sizeof(items) / sizeof(items[0]); i++) {
        esp_err_t ret = read_scaled(items[i].field, items[i].scale, items[i].dst, &out->status);
        if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
            return ret; /* bus error; invalid readings are already NAN */
        }
    }
    return ESP_OK;
}

esp_err_t ag105_get_firmware_version(uint8_t *major, uint8_t *minor)
{
    uint8_t v;
    if (major) {
        ESP_RETURN_ON_ERROR(ag105_read_field(AG105_REG_FW_VERSION_MAJOR, &v, NULL), TAG, "fw major");
        *major = v;
    }
    if (minor) {
        ESP_RETURN_ON_ERROR(ag105_read_field(AG105_REG_FW_VERSION_MINOR, &v, NULL), TAG, "fw minor");
        *minor = v;
    }
    return ESP_OK;
}

/* ============================================================================
 * Settings
 * ========================================================================= */

esp_err_t ag105_set_charge_voltage(ag105_charge_voltage_t setting)
{
    ESP_RETURN_ON_FALSE((unsigned)setting <= AG105_SETTING_MAX, ESP_ERR_INVALID_ARG, TAG,
                        "charge voltage %d out of range", setting);
    return update_field(AG105_REG_BATTERY_VOLTAGE_SETTING, (uint8_t)setting);
}

esp_err_t ag105_get_charge_voltage(ag105_charge_voltage_t *setting)
{
    ESP_RETURN_ON_FALSE(setting, ESP_ERR_INVALID_ARG, TAG, "setting is NULL");
    uint8_t raw;
    ESP_RETURN_ON_ERROR(ag105_read_field(AG105_REG_BATTERY_VOLTAGE_SETTING, &raw, NULL), TAG, "read");
    *setting = (ag105_charge_voltage_t)raw;
    return ESP_OK;
}

esp_err_t ag105_set_charge_current(ag105_charge_current_t setting)
{
    ESP_RETURN_ON_FALSE((unsigned)setting <= AG105_SETTING_MAX, ESP_ERR_INVALID_ARG, TAG,
                        "charge current %d out of range", setting);
    return update_field(AG105_REG_CHARGE_CURRENT_SETTING, (uint8_t)setting);
}

esp_err_t ag105_get_charge_current_setting(ag105_charge_current_t *setting)
{
    ESP_RETURN_ON_FALSE(setting, ESP_ERR_INVALID_ARG, TAG, "setting is NULL");
    uint8_t raw;
    ESP_RETURN_ON_ERROR(ag105_read_field(AG105_REG_CHARGE_CURRENT_SETTING, &raw, NULL), TAG, "read");
    *setting = (ag105_charge_current_t)raw;
    return ESP_OK;
}

esp_err_t ag105_set_mppt_voltage(float volts)
{
    const float v_max = AG105_MPPT_OFFSET_V + AG105_MPPT_RAW_MAX * AG105_SCALE_MPPT_V;
    ESP_RETURN_ON_FALSE(volts >= AG105_MPPT_OFFSET_V && volts <= v_max + 0.01f,
                        ESP_ERR_INVALID_ARG, TAG, "MPPT %.2f V outside 11..33 V", volts);
    long raw = lroundf((volts - AG105_MPPT_OFFSET_V) / AG105_SCALE_MPPT_V);
    if (raw > AG105_MPPT_RAW_MAX) {
        raw = AG105_MPPT_RAW_MAX;
    }
    return update_field(AG105_REG_MPPT_VOLTAGE, (uint8_t)raw);
}

esp_err_t ag105_set_mppt_external(void)
{
    return update_field(AG105_REG_MPPT_VOLTAGE, AG105_MPPT_RAW_EXTERNAL);
}

esp_err_t ag105_get_mppt_voltage(float *volts)
{
    ESP_RETURN_ON_FALSE(volts, ESP_ERR_INVALID_ARG, TAG, "volts is NULL");
    uint8_t raw;
    ESP_RETURN_ON_ERROR(ag105_read_field(AG105_REG_MPPT_VOLTAGE, &raw, NULL), TAG, "read");
    if (raw > AG105_MPPT_RAW_MAX) {
        *volts = NAN;
        return ESP_ERR_NOT_SUPPORTED; /* external resistor in use */
    }
    *volts = AG105_MPPT_OFFSET_V + raw * AG105_SCALE_MPPT_V;
    return ESP_OK;
}

static esp_err_t set_timer_minutes(uint8_t field, uint16_t minutes)
{
    const uint32_t max_min = AG105_TIMER_RAW_MAX * AG105_TIMER_STEP_MIN;
    ESP_RETURN_ON_FALSE(minutes <= max_min, ESP_ERR_INVALID_ARG, TAG,
                        "%u min exceeds %lu min", minutes, (unsigned long)max_min);
    /* Round up so a requested non-zero time never becomes "disabled". */
    const uint8_t raw = (uint8_t)((minutes + AG105_TIMER_STEP_MIN - 1) / AG105_TIMER_STEP_MIN);
    return update_field(field, raw);
}

static esp_err_t get_timer_minutes(uint8_t field, uint16_t *minutes)
{
    ESP_RETURN_ON_FALSE(minutes, ESP_ERR_INVALID_ARG, TAG, "minutes is NULL");
    uint8_t raw;
    ESP_RETURN_ON_ERROR(ag105_read_field(field, &raw, NULL), TAG, "read");
    *minutes = (uint16_t)raw * AG105_TIMER_STEP_MIN;
    return ESP_OK;
}

esp_err_t ag105_set_timeout_minutes(uint16_t minutes)
{
    return set_timer_minutes(AG105_REG_TIMEOUT, minutes);
}

esp_err_t ag105_get_timeout_minutes(uint16_t *minutes)
{
    return get_timer_minutes(AG105_REG_TIMEOUT, minutes);
}

esp_err_t ag105_set_recovery_minutes(uint16_t minutes)
{
    return set_timer_minutes(AG105_REG_RECOVERY_TIME, minutes);
}

esp_err_t ag105_get_recovery_minutes(uint16_t *minutes)
{
    return get_timer_minutes(AG105_REG_RECOVERY_TIME, minutes);
}

esp_err_t ag105_set_extended_jeita(bool enable)
{
    return update_field(AG105_REG_EXTENDED_JEITA, enable ? 1 : 0);
}

esp_err_t ag105_get_extended_jeita(bool *enabled)
{
    ESP_RETURN_ON_FALSE(enabled, ESP_ERR_INVALID_ARG, TAG, "enabled is NULL");
    uint8_t raw;
    ESP_RETURN_ON_ERROR(ag105_read_field(AG105_REG_EXTENDED_JEITA, &raw, NULL), TAG, "read");
    *enabled = raw != 0;
    return ESP_OK;
}

esp_err_t ag105_set_i2c_address(uint8_t new_address)
{
    AG105_CHECK_INIT();
    ESP_RETURN_ON_FALSE(new_address >= AG105_I2C_ADDRESS_MIN && new_address <= AG105_I2C_ADDRESS_MAX,
                        ESP_ERR_INVALID_ARG, TAG, "bad address 0x%02X", new_address);
    if (new_address == s_ctx.cfg.address) {
        return ESP_OK;
    }

    ESP_RETURN_ON_ERROR(ag105_write_field(AG105_REG_I2C_ADDRESS, new_address), TAG, "write address");

    ctx_lock();
    esp_err_t ret = i2c_master_bus_rm_device(s_ctx.dev);
    s_ctx.dev = NULL;
    if (ret == ESP_OK) {
        ret = attach_device(new_address);
    }
    if (ret == ESP_OK) {
        s_ctx.cfg.address = new_address;
    }
    ctx_unlock();

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "re-attach at 0x%02X failed: %s; call ag105_deinit()/ag105_init()",
                 new_address, esp_err_to_name(ret));
        return ret;
    }
    ESP_LOGI(TAG, "address changed to 0x%02X", new_address);
    return ESP_OK;
}

esp_err_t ag105_reset_memory(void)
{
    /* Any write to field 0xE6 restores factory defaults (including address 0x30). */
    ESP_RETURN_ON_ERROR(ag105_write_field(AG105_REG_RESET_MEMORY, 0x00), TAG, "reset");
    ESP_LOGW(TAG, "EEPROM reset to factory defaults");
    return ESP_OK;
}

/* ============================================================================
 * Load output
 * ========================================================================= */

esp_err_t ag105_set_load_enabled(bool enable)
{
    AG105_CHECK_INIT();
    ESP_RETURN_ON_FALSE(s_ctx.cfg.ld_io != GPIO_NUM_NC, ESP_ERR_NOT_SUPPORTED, TAG, "no LD pin");
    return ld_write(enable);
}

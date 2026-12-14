/**
 * @file    AG105_Test.c
 * @brief   Example / bench test for the ag105 component.
 *
 * Configures a 3S pack (12.3 V, 500 mA), then logs measurements and status
 * every 500 ms. Status is logged only when it changes.
 */
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "AG105.Test.h"
#include "ag105.h"

static const char *TAG = "app";

static esp_err_t app_configure_charger(void)
{
    ESP_ERROR_CHECK_WITHOUT_ABORT(ag105_set_charge_voltage(APP_CHARGE_VOLTAGE));
    ESP_ERROR_CHECK_WITHOUT_ABORT(ag105_set_charge_current(APP_CHARGE_CURRENT));

    uint8_t fw_major = 0, fw_minor = 0;
    if (ag105_get_firmware_version(&fw_major, &fw_minor) == ESP_OK) {
        ESP_LOGI(TAG, "Ag105 firmware %u.%u", fw_major, fw_minor);
    }
    return ESP_OK;
}

void app_main(void)
{
    ag105_config_t cfg = AG105_CONFIG_DEFAULT();
    cfg.load_enabled_at_init = true;

    esp_err_t err = ag105_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ag105_init failed: %s", esp_err_to_name(err));
        return;
    }
    app_configure_charger();

    uint8_t last_status = 0xFF; /* impossible value forces the first log */
    ag105_measurements_t m;

    while (1) {
        if (ag105_read_measurements(&m) == ESP_OK) {
            printf("Battery: %.3f V | Charge: %.3f A | Input: %.3f V\n",
                   m.battery_voltage_v, m.charge_current_a, m.input_voltage_v);
            if (m.status.raw != last_status) {
                ag105_log_status(&m.status);
                last_status = m.status.raw;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(APP_POLL_PERIOD_MS));
    }
}

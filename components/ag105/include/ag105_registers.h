/**
 * @file    ag105_registers.h
 * @brief   AG105 I2C field (register) map, status-byte layout and scaling factors.
 * @version 2.0.0
 *
 * @note    Values are taken from the Silvertel Ag105 datasheet V1.1 (Nov 2021),
 *          section "I2C Interface" (Table 6: I2C Status Byte, Table 7: I2C Parameters).
 *          This header only contains constants: it is safe to include from any
 *          number of translation units.
 *
 * @attention
 *  COPYRIGHT (c) 2025 INSPIRETECH Company. All rights reserved.
 */
#ifndef AG105_REGISTERS_H
#define AG105_REGISTERS_H

#ifdef __cplusplus
extern "C" {
#endif

/* ----------------------------------------------------------------------------
 * Bus defaults
 * ------------------------------------------------------------------------- */
#define AG105_DEFAULT_I2C_ADDRESS        0x30    /**< Factory 7-bit address.            */
#define AG105_I2C_MAX_FREQ_HZ            100000  /**< Standard mode, 100 kHz.          */

/* ----------------------------------------------------------------------------
 * Field IDs (Table 7)
 * ------------------------------------------------------------------------- */
#define AG105_REG_CHARGE_CURRENT_SETTING 0x00    /**< R/W, EEPROM, 0 = resistor, 1..12   */
#define AG105_REG_BATTERY_VOLTAGE_SETTING 0x01   /**< R/W, EEPROM, 0 = resistor, 1..12   */
#define AG105_REG_MPPT_VOLTAGE           0x02    /**< R/W, EEPROM, 0..250 => 11..33 V     */
#define AG105_REG_TIMEOUT                0x03    /**< R/W, EEPROM, 0 = off, 1..254 x 3min */
#define AG105_REG_RECOVERY_TIME          0x04    /**< R/W, EEPROM, 0 = off, 1..254 x 3min */
#define AG105_REG_MEAS_BATTERY_VOLTAGE   0x05    /**< R,   raw x 0.064 = V               */
#define AG105_REG_MEAS_CHARGE_CURRENT    0x06    /**< R,   raw x 0.011 = A               */
#define AG105_REG_MEAS_INPUT_VOLTAGE     0x07    /**< R,   raw x 0.141 = V               */
#define AG105_REG_EXTENDED_JEITA         0x0A    /**< R/W, EEPROM, 0 / 1                 */
#define AG105_REG_I2C_ADDRESS            0xE5    /**< R/W, EEPROM, 0x01..0x7F            */
#define AG105_REG_RESET_MEMORY           0xE6    /**< W,   any write restores defaults   */
#define AG105_REG_FW_VERSION_MAJOR       0xFD    /**< R                                  */
#define AG105_REG_FW_VERSION_MINOR       0xFE    /**< R                                  */

/* ----------------------------------------------------------------------------
 * Field ranges
 * ------------------------------------------------------------------------- */
#define AG105_SETTING_MAX                0x0C    /**< Max index for current/voltage.     */
#define AG105_MPPT_RAW_MAX               250     /**< 250 => 33 V                        */
#define AG105_MPPT_RAW_EXTERNAL          0xFF    /**< >= 251 => use MPPTS resistor       */
#define AG105_TIMER_RAW_MAX              254     /**< Timeout / recovery upper limit.    */
#define AG105_TIMER_STEP_MIN             3       /**< One timer count ~= 3 minutes.      */
#define AG105_I2C_ADDRESS_MIN            0x01
#define AG105_I2C_ADDRESS_MAX            0x7F

/** All measurement fields read back as 0xFF when Vin < 9 V or the module is in an error state. */
#define AG105_MEAS_INVALID               0xFF

/* ----------------------------------------------------------------------------
 * Approximate scaling factors (Table 7)
 * ------------------------------------------------------------------------- */
#define AG105_SCALE_MPPT_V               0.088f  /**< V per LSB, offset AG105_MPPT_OFFSET_V */
#define AG105_MPPT_OFFSET_V              11.0f   /**< MPPT raw 0 == 11 V                 */
#define AG105_SCALE_BATTERY_V            0.064f  /**< V per LSB                          */
#define AG105_SCALE_CHARGE_A             0.011f  /**< A per LSB                          */
#define AG105_SCALE_INPUT_V              0.141f  /**< V per LSB                          */

/* ----------------------------------------------------------------------------
 * Status byte (Table 6) - returned before every data byte on a read
 * ------------------------------------------------------------------------- */
#define AG105_STATUS_GENSTAT_MASK        0x07
#define AG105_STATUS_MPPT_EN_BIT         (1u << 3)  /**< MPPT enabled                      */
#define AG105_STATUS_POWER_TRACKING_BIT  (1u << 4)  /**< Profile tracking input power      */
#define AG105_STATUS_CONST_VOLTAGE_BIT   (1u << 5)  /**< Constant-voltage (CV) phase       */
#define AG105_STATUS_CONST_CURRENT_BIT   (1u << 6)  /**< Constant-current (CC) phase       */
#define AG105_STATUS_THERMAL_LIMIT_BIT   (1u << 7)  /**< Limited by battery temperature    */

#ifdef __cplusplus
}
#endif

#endif /* AG105_REGISTERS_H */

#ifndef AG105_TEST_H
#define AG105_TEST_H

#include "ag105.h"

/* Application settings for the bench test. Charge voltage/current enums
 * now live in the driver (ag105.h): ag105_charge_voltage_t / ag105_charge_current_t. */
#define APP_CHARGE_VOLTAGE   AG105_CHARGE_VOLTAGE_3S_12V3
#define APP_CHARGE_CURRENT   AG105_CHARGE_CURRENT_500MA
#define APP_POLL_PERIOD_MS   500

#endif /* AG105_TEST_H */

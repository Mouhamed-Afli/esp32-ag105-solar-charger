# AG105_Test: bench test application

This ESP-IDF application exercises the [`ag105` driver](../components/ag105/README.md) on an ESP32.
It:

1. Initialises the Ag105 (I2C0, SDA 21, SCL 22, LD on GPIO5, load enabled).
2. Configures a **3S pack: 12.3 V charge voltage, 500 mA charge current**. The setters write
   EEPROM only when a value changes.
3. Logs the firmware version.
4. Prints battery voltage, charge current and input voltage every 500 ms, and logs the decoded
   status whenever it changes.

Example output (the values are illustrative):

```
I (312) ag105: initialised at 0x30
I (318) app: Ag105 firmware 1.4
Battery: 11.392 V | Charge: 0.495 A | Input: 18.330 V
I (325) ag105: status 0x4A: charging, MPPT on, CC
```

## Hardware

- ESP32 development board (ESP-WROOM-32)
- Silvertel Ag105 module, battery pack, and solar panel or DC supply above 9 V
- 10 kΩ pull-ups on SDA and SCL

Wiring is listed in the [driver README](../components/ag105/README.md#1-wiring).

## Build and flash

Built with ESP-IDF 6.1.1 (5.3 or later also works). In PowerShell, activate the environment
first, for example with the EIM profile `C:\Espressif\tools\Microsoft.v6.1.1.PowerShell_profile.ps1`.

```sh
idf.py set-target esp32
idf.py build
idf.py -p COMx flash monitor
```

## Changing the test parameters

Edit [`AG105.Test.h`](AG105.Test.h):

```c
#define APP_CHARGE_VOLTAGE   AG105_CHARGE_VOLTAGE_3S_12V3
#define APP_CHARGE_CURRENT   AG105_CHARGE_CURRENT_500MA
#define APP_POLL_PERIOD_MS   500
```

All available values are listed in the
[driver settings reference](../components/ag105/README.md#6-settings-reference).

## Project layout

```
AG105_Test/
├── components/ag105/           Ag105 driver
│   ├── include/ag105.h             public API
│   ├── include/ag105_registers.h   field IDs, masks, scale factors
│   ├── ag105.c
│   ├── CMakeLists.txt
│   └── README.md                   driver documentation
├── main/
│   ├── AG105_Test.c                this application
│   ├── AG105.Test.h                test parameters
│   └── CMakeLists.txt
├── Documentations/             Ag105 and ESP-WROOM-32 datasheets
├── Reports/                    state diagrams and test reports
├── CMakeLists.txt
└── readme.md                   how the Ag105 charges (theory of operation)
```

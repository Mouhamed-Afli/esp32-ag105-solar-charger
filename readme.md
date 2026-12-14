# AG105 BMS Driver
## Overview
The AG105 from Silvertel is a Battery Management System (BMS) module designed to monitor and manage rechargeable batteries. This driver allows users to interact with the AG105 using I2C communication, enabling functionalities like:

* Monitoring battery voltage, charge current and input voltage.
* Reading the charge state, fault statuses and temperature limiting.
* Configuring charge voltage/current, MPPT threshold, timers and JEITA profile, and switching the load output.

> **Documentation:** driver API → [components/ag105/README.md](components/ag105/README.md) ·
> example application → [main/README.md](main/README.md)

This README.md explains the AG105 module's behavior and how it works.
## let's understand how AG105 BMS works
### 1- Functional Description 
#### 1.1 Charging stage
This BMS has three stags charging (two stage charging process + additional third stage).Lest's undrestand how they are working:
* ##### First Stage (constant current mode):
- We can set it with CS pin or by i²C through "Charge Current Setting" register.
- This stage continue until cell voltage reaches the configured charge voltage(Battery Voltage Setting).In this case AG105 will switch to the second stage.
* ##### Second Stage (constant voltage mode):
- We can set it with CS pin or by i²C through "Battery Voltage Setting" register.
- This stage continue with constante voltage and current draw by the battery until reduce to 10% of constant charge current to flagged "Fully Charged" in status register and the charging will ceased.
- The AG105 return to charging mode "Charging" when the battery voltage be lower than 0.2V/cell (< 0.2*Battery Charge Voltage/cell).
* ##### Third Stage (Pre-Charge mode ::: Charge with 10%  of charge current):
- This stage commences in the critical case when the battery voltage (Measured Battery Voltage) be lower to 2.7V/cell (< 2.7V/cell).
- The AG105  exits when 30 min (constat timer value) will elapsed or battery voltage exceeds 3V/cell.
##### Charge Profile 
 ![Basic Ag105 Charge Profile](pictures/curve1.jpg)
#### 1.2 Battery Charging  and status
- AG105 detect  battery through measering it voltage.when it measure 0V , it perfoms a "Bring_Up status" that provid to graduate ramped the output untile it detect draw current.
- In the "Bring-Up" charge status, if AG105 doesn't detect draw current, it will flagged "Battery disconnect" status, and it repeat the detection cycle.
- The AG105 will trigger the "Major Battery Fault Status" when battery voltage (Measure Battery Voltage) less 2V and draw 10% of current charge (Charge Current Setting).
- The AG105 will enter to "Pre-Charge" when battery voltage (Measure Battery Voltage) below 2.7V/cell and draw 10% of charge current(Charge Current Setting) ,this will charge the battery with 10% of charge current until battery voltage reachs 3V or 30 min has elapsed.
- When th AG105 detect that the battery volatge reaches 0.2V of charge voltage  (Battery Voltage Setting), it triggers "Fully Charged" status.
##### Battery Charging Diagram
![charge diagram](pictures/Diagram.png)

Now that we know how the AG105 behaves, see the [driver documentation](components/ag105/README.md) to use it.

##### Good Luck

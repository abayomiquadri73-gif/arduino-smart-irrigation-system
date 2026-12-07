# Arduino-based smart irrigation system

An automatic irrigation system built around an Arduino Uno. It reads soil moisture, air humidity and temperature, and the water level in a storage tank, then waters the plants through a solenoid valve and sprinkler, refills the tank with a pump, and sends status updates to the farmer by SMS. I designed and built the system, covering circuit and power supply design, hardware build, firmware and testing on real plants.

![Finished system](images/18_construction.jpg)

## What it does

- Opens a solenoid valve to water the plants when the soil is dry and closes it when the soil is moist enough
- Measures the tank level with an ultrasonic sensor, switches the pump on when the tank is low and off when it is full
- Reads air humidity and temperature with a DHT11 sensor
- Shows moisture status, humidity, temperature, water level and "watering" or "pumping" on a 16×2 LCD
- Sends SMS alerts about farm conditions through a SIM800L GSM module, so the farmer gets updates without internet access

## System design

The system has a monitoring side (soil moisture, DHT11 and ultrasonic sensors) and a control side (Arduino Uno, two relays, solenoid valve and pump).

![Block diagram](images/01_block_diagram.png)

### Hardware

| Part | Role |
|---|---|
| Arduino Uno (ATmega328P) | Reads the sensors and runs the control logic |
| Soil moisture sensor | Measures soil moisture through the resistance between two probes |
| DHT11 | Air humidity (20 to 90%) and temperature (0 to 50 °C) |
| HC-SR04 ultrasonic sensor | Distance from the tank lid to the water surface |
| 12 V submersible pump | Refills the storage tank from the water source |
| 3/4-inch 12 V solenoid valve | Lets water from the tank into the sprinkler |
| Three-arm rotating sprinkler | Spreads the water over the plants |
| Two relay modules with BC548 drivers | Switch the pump and the valve from Arduino pins |
| SIM800L GSM module | Sends SMS alerts |
| 16×2 LCD | Local display |

### Pin connections

| Arduino pin | Connected to |
|---|---|
| A0 | Soil moisture sensor output |
| A5 | DHT11 data |
| D13 | Ultrasonic trigger |
| D12 | Ultrasonic echo |
| D10 | Pump relay driver |
| D11 | Solenoid valve relay driver |
| D2, D3 | LCD Enable and Register Select |
| D4 to D7 | LCD data lines D4 to D7 |
| D8 | SIM800L TX (Arduino software-serial RX) |
| D9 | SIM800L RX (Arduino software-serial TX) |

The SIM800L uses software serial on D8 and D9 so that D0 and D1 stay free for uploading code and serial debugging.

![Full circuit](images/10_full_circuit.jpg)

## Power supply design

The system runs on mains power through two purpose-built supplies.

### Main supply: 12 V, 5 V and 4 V

![Main power supply](images/02_main_power_supply.png)

- A 12-0-12 V, 2 A transformer steps 230 V AC down to 24 V AC.
- A bridge rectifier of four 1N4007 diodes converts it to DC. Peak output is 24 × √2 − 1.4 = 32.5 V.
- Smoothing capacitor: allowing for mains 20% below 230 V, the peak falls to 25.75 V. The 7812 needs at least 14 V, so the capacitor can drop 11.75 V per half cycle. With a 2 A load and a 10 ms half cycle, C = I·t / ΔV = 1702 µF, so a 2200 µF capacitor was fitted.
- A 7812 gives 12 V for the relays and a 7805 gives 5 V for the Arduino and sensors.
- The SIM800L needs about 4 V and can draw up to 2 A when it transmits. An LM358 op-amp, set up as a voltage follower with a 4 V reference from a 1 kΩ and 4 kΩ divider, drives a TIP41C Darlington pair that boosts its 20 mA output to the current the module needs.

### Separate supply for the pump and valve

![Pump and valve power supply](images/03_pump_valve_power_supply.png)

The pump draws a large current, and the pump and valve can run at the same time, so they get their own supply to stop voltage drops from affecting either one.

- A 15-0-15 V, 2 A transformer feeds two separate bridge rectifiers, with a peak of 15 × √2 − 1.4 = 19.8 V each.
- Pump side: a 13 V Zener diode (1N4743) sets the reference and a TIP41 Darlington pair supplies the current, giving about 11.8 V at the output. A series resistor keeps the Zener current at 15 mA: R = (19.8 − 13) / 0.015 = 453 Ω, so 470 Ω was used.
- Valve side: a 7812 regulator gives 12 V, with input and output decoupling capacitors.

## Relay driver design

![Relay driver circuit](images/05_relay_driver.png)

Each relay is switched by a BC548 transistor driven from an Arduino pin (D10 for the pump, D11 for the valve).

- Base resistor: aiming for 4 mA of base current, (5 − 0.7) / 0.004 = 1075 Ω, so a 1 kΩ resistor was used.
- Indicator LED: (12 − 3.3) / 0.010 = 870 Ω for 10 mA, so a 1 kΩ resistor was used. The pump LED is blue and the valve LED is green.
- A 1N4007 flyback diode across each relay coil protects the transistor from voltage spikes when the coil switches off.

## Sensor wiring

| Soil moisture sensor | DHT11 |
|---|---|
| ![Soil moisture sensor](images/04_soil_moisture_connection.png) | ![DHT11](images/06_dht11_connection.png) |

| Ultrasonic sensor | LCD |
|---|---|
| ![Ultrasonic sensor](images/07_ultrasonic_connection.png) | ![LCD](images/08_lcd_connection.png) |

![SIM800L module](images/09_sim800l_connection.png)

## Software

The firmware is in [`code/irrigation_system/irrigation_system.ino`](code/irrigation_system/irrigation_system.ino). It is written in C++ for the Arduino Uno and uses the `LiquidCrystal`, `SoftwareSerial` and Adafruit `DHT sensor library` libraries.

`setup()` starts the LCD, sensors and GSM module and sends a start-up SMS with the current farm status. `loop()` then runs on timers rather than long delays, so the system keeps responding while the LCD and SMS are updated:

1. Every 2 seconds, read soil moisture, humidity, temperature and the tank level.
2. Switch the pump on when the tank is low and off when it is full. Between the two levels the pump keeps its current state, so it doesn't flicker on and off.
3. Open the solenoid valve when the soil is dry and close it once the moisture recovers.
4. Every 3 seconds, switch the LCD between the moisture/humidity/temperature page and the tank/pump page.
5. Send an SMS when watering starts, when the tank runs low or fills, or if the tank sensor stops responding. Each alert type is limited to one message every 30 minutes, and a routine status message goes out every 12 hours.

If the ultrasonic sensor stops returning an echo, the pump is switched off rather than left running without a level reading.

To run it, install "DHT sensor library" by Adafruit from the Arduino Library Manager, set `FARMER_PHONE` near the top of the sketch to the number that should receive alerts, and upload to an Arduino Uno.

![Flowchart](images/12_flowchart.png)

### Control thresholds

| Measurement | Condition | Action |
|---|---|---|
| Soil moisture (0 to 1023) | 600 or higher (dry) | Open valve |
| Soil moisture | 370 to 600 (adequate) | Keep valve closed |
| Soil moisture | Below 370 (wet) | Keep valve closed |
| Distance to water | More than 30 cm | "Tank low", pump on |
| Distance to water | Less than 8 cm | "Tank full", pump off |

## Testing and results

The system was tested on real plants, one component at a time and then as a whole.

- Soil moisture: the sensor was placed in soil of different dryness. The valve opened at readings of 600 and above and stayed closed below that.
- Tank level: the tank was a 25-litre bucket, 40 cm tall and 35 cm across, with the ultrasonic sensor mounted on the lid. The pump switched on when the water fell more than 30 cm below the sensor and off when it came within 8 cm.
- Humidity and temperature: the DHT11 gave humidity readings between 20 and 90% and temperatures of 25 to 28 °C, in line with its datasheet.
- Sprinkler: the tank sat 1.3 m above the plants, giving a water pressure at the valve of P = ρgh = 1000 × 9.81 × 1.3 = 12,753 Pa. At that pressure the sprinkler covered a circle about 0.9 m across. Raising the tank would increase the pressure and widen the coverage.
- Power supply: all outputs stayed within tolerance with every load connected.
- Whole system: the sensors, valve, pump, LCD and SMS module worked together without manual input.

| LCD: soil moisture low, with humidity and temperature | LCD: tank low, pump running |
|---|---|
| ![LCD moisture reading](images/13_lcd_moisture_reading.jpg) | ![LCD tank low](images/14_lcd_tank_low.jpg) |

| Tank and pipe to the sprinkler | Sprinkler watering the plants |
|---|---|
| ![Tank and pipe](images/15_tank_and_pipe.jpg) | ![Sprinkler running](images/16_sprinkler_running.jpg) |

| Sprinkler head | Control box |
|---|---|
| ![Sprinkler](images/11_sprinkler.jpg) | ![Control box](images/17_control_box.jpg) |

## Possible improvements

- Battery or solar backup so the system keeps running during power cuts
- Water quality sensing for the irrigation water
- Logging sensor data over time and using it to adjust the watering schedule

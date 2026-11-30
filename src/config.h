// Pins and hardware options. If you rewire something, change it here only.
#pragma once

// Name shown on the boot screen (9 characters at most fits nicely)
#define DEVICE_NAME "OFFGRID"

// Radio (already wired on the DX-PJ26)
#define PIN_NSS   PA4
#define PIN_RST   PA3
#define PIN_BUSY  PA2
#define PIN_DIO1  PC15
#define PIN_TXEN  PA0
#define PIN_RXEN  PA1

// Board LED: blinks when a message arrives.
#define PIN_LED    PB11

// GPS (NEO-6M): only its "TX" wire is needed. USART3 receives on PB10 alone
// ("single-wire" mode). The firmware never drives this pin.
#define PIN_GPS_RX PB10   // connect to GPS "TX"
#define GPS_BAUD   9600

// OLED
#define PIN_SCL   PB6
#define PIN_SDA   PB7

// Buttons (active LOW)
#define PIN_STAR  PB12  // *
#define PIN_HASH  PB13  // #
#define PIN_DOWN  PB14
#define PIN_UP    PB15

// ---- Optional hardware. Leave at 0 until it is wired. ----

// Buzzer: check that the pin is free on your board before enabling.
#define BUZZER_ENABLED 0
#define PIN_BUZZER     PA8

// Battery voltage: battery+ --[100k]--+--[100k]-- GND, with "+" to PIN_BATTERY.
// NEVER connect a LiPo straight to the pin: 4.2 V is above the 3.3 V limit.
#define BATTERY_ENABLED 0
#define PIN_BATTERY     PB1
#define BATTERY_DIVIDER 2     // two equal resistors halve the voltage
#define ADC_REF_MV      3300

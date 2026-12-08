# Phase 1: UV-K6 UART connection test
Target: kerpz/esp32-uart2-bridge, ESP-IDF 5.5. No radio firmware change.
Copy main/*.c and main/*.h from this package into the existing project's main directory.
Add "uvk6.c" "uvk6_protocol.c" to SRCS in main/CMakeLists.txt.
Add #include "uvk6.h" and uvk6_start(); in app_main after adc_start().
Keep UART2 GPS (GPIO16/17) and battery ADC unchanged.
UART1: GPIO25 TX -> radio RX, GPIO32 RX <- radio TX, common ground.
Verify connector pinout, 3.3 V logic levels and signal direction before wiring.
Do not connect radio power or speaker output to the UART pins.
Baud: 38400, 8N1. One version query at boot, no RF transmission.
The radio's existing 0x0514 command briefly enters serial configuration mode
and turns off backlight; allow it to return to normal after the query.
Expected log: Radio firmware: <version>.
Host test: gcc -std=c99 -Wall -Wextra -Werror main/uvk6_protocol.c tests/test_protocol.c -o /tmp/uvk6-test && /tmp/uvk6-test
Host tests passed; ESP-IDF build and physical UART test not yet performed.
No APRS transmission or reception implemented in this phase.

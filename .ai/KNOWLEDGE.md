# Quansheng UV-K6 accessory — AI handoff

Branch: feature/quansheng-k6
Repository: kerpz/esp32-uart2-bridge

## Goal
Extend the existing ESP-IDF 5.5 C firmware into a detachable multifunction radio accessory for the original ESP32-WROOM-32 Wemos D1 Mini ESP32. Preserve main and existing generic bridge behavior where practical. No radio firmware changes required for serial programming.

## Current state
Branch created from main; K6 functionality has not yet been implemented or compiled. Existing project has UART2 TCP bridge (port 5000), Wi-Fi AP/STA, web configuration, NVS, OTA, WebSocket monitoring and GPS/NMEA processing. Inspect current source before editing: main/main.c, uart2.c/.h, storage.c/.h, webserver.c, html.h, network.c, CMakeLists.txt, sdkconfig, partitions.csv and CI workflows.

## First milestone
- Add a selectable K6 profile and mode manager: AUTO, BT_SERIAL, USB_SERIAL, WIFI_SERIAL. Reserve BT_HEADSET, BT_PTT, RF_MODEM and CONFIG for later; do not present unimplemented modes as working.
- Bluetooth Classic SPP server named K6-BT using ESP-IDF Bluedroid APIs; secure pairing and explicit access controls. Windows outgoing virtual COM port for CHIRP.
- K6 UART2: GPIO16 RX, GPIO17 TX, 38400 baud, 8N1, no flow control. Keep generic profile defaults intact.
- Reuse TCP bridge, add USB UART0 bridge (GPIO1 TX / GPIO3 RX); suppress or redirect all console logs during binary USB operation, account for bootloader output and USB auto-reset.
- One transport owns UART at a time. AUTO acquires on valid incoming activity; never preempt an active session. Explicit disconnect/release or conservative configurable idle timeout; USB has no reliable disconnect signal. Handle buffering, partial writes, congestion and stale data. No text transformations, debug bytes, NMEA parsing or WebSocket text broadcasts in K6 binary mode.
- Persist profile/mode/baud in NVS with backward-compatible defaults and expose settings in existing web UI. Require deliberate mode changes; disable PTT/audio during programming. Do not expose unauthenticated programming on untrusted networks.
- Verify actual radio connector pinout and voltage levels before wiring. No direct connection to unknown voltage or speaker outputs. Power ESP32 via USB initially.
- Existing sdkconfig targets 2 MB flash with OTA slots. Verify physical flash capacity; if 4 MB is confirmed, create appropriate build configuration and partition layout, preserving existing build support. Measure binary size and heap with Bluetooth/Wi-Fi coexistence.
- Build with ESP-IDF 5.5 (idf.py build), review CI and document test results. Test UART loopback, binary integrity, contention, reconnect, CHIRP read then write with backup. Do not attempt radio firmware flashing until stable.

## Future milestones
HFP Audio Gateway for bidirectional headset voice, BLE PTT, audio ADC/DAC or external codec, RF messaging and DSP. Proposed reserved pins GPIO34 ADC, GPIO25 DAC, GPIO27 PTT, GPIO26 mode button, GPIO18 status LED, GPIO21/22 I2C; verify board and circuit first. Shared radio signals may require hardware isolation. Do not enable PTT until verified.

## Working conventions
Use existing C/ESP-IDF architecture; no Arduino migration. Keep changes scoped to feature branch, inspect diffs, avoid committing credentials, report actual build/test status. Update README and this handoff as work progresses. Do not merge into main without user approval.

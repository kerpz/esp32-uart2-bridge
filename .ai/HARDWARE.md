# Hardware (proposed, not verified)

Original Wemos D1 Mini ESP32 / ESP32-WROOM-32. UART2 RX GPIO16, TX GPIO17, common ground, 38400 8N1. USB UART0 GPIO1/3. Reserve GPIO34 ADC, GPIO25 DAC, GPIO27 PTT, GPIO26 mode button, GPIO18 LED, GPIO21/22 I2C. Verify radio K1 connector pinout, voltage and shared signals before connecting; use appropriate isolation and level conditioning. USB power initially. Existing project targets 2 MB flash; confirm actual capacity before changing partition layout. Do not enable PTT until verified.

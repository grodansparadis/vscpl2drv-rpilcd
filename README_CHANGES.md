# Changes in vscpl2drv-rpilcd

Every change that goes into a release is listed here, newest release first.
Add each change under **Unreleased** when it is made. When a release is
tagged, rename **Unreleased** to the version and date, and start a new
**Unreleased** section above it.

## Unreleased

- Docs: link to the documentation at the top of the README
- vscp library b77097bc: VSCP event dates read from JSON and XML were one month late, and the legacy JSON key `vscpObId` is read
## v2026.12.8-alpha - 2026-12-23

Alpha: tested with simulated hardware only.

- Docs: install with apt from the VSCP apt repository, https://apt.vscp.org
- Fix: a log file that cannot be opened no longer stops the driver: it is reported, and the driver logs without it. The log file is only opened when file logging is enabled.
- Fix: debug and trace messages reach the log when its level asks for them (the logger itself held them back at info).

## v2026.12.6-alpha - 2026-12-16

Alpha: tested with simulated hardware only.

- Docs: wiring diagrams for the I2C backpack, the 4-bit GPIO connection, the Raspberry Pi header pins and the backpack's PCF8574 pins.
- Test: the screen checks wait for a slow computer (the CI failed now and then).
- Fix: VSCPRead failed at once with a timeout of four seconds or more (vscp_sem_wait refuses such waits); it now waits in parts.
- Fix: 32-bit builds (armhf) use 64-bit file offsets, so listing a folder with large inode numbers does not fail.

## v2026.12.3-alpha - 2026-12-16

First alpha of the rewritten driver: tested with simulated hardware only, not yet on a Raspberry Pi with real hardware.

- The driver is rewritten for Linux on the Raspberry Pi (32-bit and 64-bit) and other Linux computers, without wiringPi/pigpio.
- HD44780 displays over I2C with a PCF8574/PCF8574A backpack (bus and address found by the driver, configurable backpack wiring), or in 4-bit mode on GPIO lines through the kernel's GPIO character device.
- CLASS1.DISPLAY events: Clear Display, Position cursor, Write Display, Write and Show Display Buffer with %pnnn parameters (Set Display Buffer Parameter), %t and %d escapes, Show Text and Set LED (backlight on, off, blink). CLASS2.LEVEL1.DISPLAY with the driver's GUID.
- Variables from any event (measurements with unit, numbers and text from the data), pages of templates with formats, time and date, and actions (clear, text, backlight, display, pages).
- UTF-8 text with the display's own characters, and custom characters.
- JSON configuration (the old XML configuration is gone), spdlog logging, a simulated display that writes its screen to a file.
- CMake build with the VSCP code, spdlog and nlohmann/json fetched by CMake (the vscp submodule is gone), Debian packages for amd64, arm64 and armhf, and a test with the simulated display.
- docsify manual with a PDF, and a man page.
- The vscp submodule (vscp) points to the latest vscp master (d75d4f5c6)
- Added submodule (1d23421)
- Transfered from main repository (a9c5b15)
- Initial commit (b064c2d)

No release has been tagged yet.

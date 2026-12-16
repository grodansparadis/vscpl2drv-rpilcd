# vscpl2drv-rpilcd

<img src="images/logo_100.png" alt="VSCP logo" width="100">

**vscpl2drv-rpilcd** is a VSCP Level II driver that shows text and values from VSCP events on an HD44780 character LCD (16 x 2, 20 x 4 and other sizes up to 40 x 4).

* **Two ways to connect the display**: an I2C backpack with a PCF8574 (the common "LCD1602 I2C" modules, address 0x27 or 0x3F, found by the driver), or four data lines and RS and E straight to GPIO pins (4-bit mode).
* **CLASS1.DISPLAY events**: Clear Display, Position Cursor, Write Display, Write and Show Display Buffer with parameters (`%p001`), Show Text and Set LED for the backlight.
* **Variables** take values from any event (measurements with their unit, numbers or text from the event data) and **pages** of templates show them, in turn, with the time and date: `Temp {temp:5.1f}{temp.unit}`.
* **Actions** tie any event to clear, text (with the event's values), backlight on/off/toggle, display on/off or a page.
* UTF-8 text: the degree sign, µ, Ω, arrows and more are shown with the display's own characters, and up to eight custom characters can be defined.
* Raspberry Pi with 32-bit (armhf) or 64-bit (arm64) Raspberry Pi OS, and other Linux computers. The driver uses the kernel's I2C and GPIO interfaces directly: no wiringPi, pigpio or other library, and no root rights.
* A simulated display that writes its screen to a file, to try configurations without hardware.

The driver is loaded by the [VSCP daemon](https://github.com/grodansparadis/vscp), [VSCP Works](https://github.com/grodansparadis/vscp-works-qt) or any other program that uses the [VSCP Level II driver API](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_driver_interfaces).

* Driver version: ${/var/driver-name} ${/var/document-version}
* Document created: ${/var/creation-time}
* Source code: [GitHub](https://github.com/grodansparadis/vscpl2drv-rpilcd)
* Manual as PDF: [vscpl2drv-rpilcd.pdf](https://github.com/grodansparadis/vscpl2drv-rpilcd/releases/download/docs-latest/vscpl2drv-rpilcd.pdf)

[filename](./bottom-copyright.md ':include')

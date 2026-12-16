% VSCPL2DRV-RPILCD(1) VSCP Level II driver
% Åke Hedman, Grodans Paradis AB
% December 2026

# NAME

vscpl2drv-rpilcd - VSCP Level II driver for HD44780 character LCDs on I2C or GPIO

# SYNOPSIS

**libvscpl2drv-rpilcd.so**

A VSCP Level II driver. It is loaded by the VSCP daemon (**vscpd**(8)), VSCP Works or any other program that uses the VSCP Level II driver API, and is configured with the JSON configuration file described below. The path of the configuration file is given to the driver when it is opened (**path-config** in the daemon's driver configuration).

# DESCRIPTION

The driver shows text and values from VSCP events on an HD44780 character LCD (1-4 rows, 8-40 columns) connected to a Raspberry Pi (32-bit or 64-bit Raspberry Pi OS) or another Linux computer:

* over I2C with a PCF8574/PCF8574A backpack (*/dev/i2c-N*; bus and address can be found by the driver), or
* in 4-bit mode on six GPIO lines (*/dev/gpiochipN*), or
* simulated, with the screen written to a file.

It acts on CLASS1.DISPLAY (class 102) events for its zone and subzone: Clear Display (1), Position cursor (2), Write Display (3), Write Display buffer (4), Show Display Buffer (5), Set Display Buffer Parameter (6, for the **%pnnn** escapes), Show Text (32) and Set LED (48, the backlight). CLASS2.LEVEL1.DISPLAY (614) with the driver's GUID first does the same.

**Variables** take values from any event (measurements with their unit, numbers or text from the data). **Pages** of templates show them in turn, with the time and date, for example "Temp {temp:5.1f}{temp.unit}". **Actions** tie events to clear, text, backlight, display on/off and page changes.

UTF-8 text is shown with the display's own characters where it has them (degree sign, micro, Omega, arrows and more), and eight custom characters can be defined.

# CONFIGURATION

```json
{
    "debug" : false,
    "write" : false,
    "rx-filter" : "0,0,0,-,0,0,0,-",
    "max-queue-size" : 32000,
    "interface" : "i2c",
    "i2c-bus" : "auto",
    "i2c-address" : "auto",
    "i2c-pins" : { "rs" : 0, "rw" : 1, "e" : 2, "backlight" : 3, "d4" : 4, "d5" : 5, "d6" : 6, "d7" : 7 },
    "gpio-chip" : "auto",
    "gpio-pins" : { "rs" : 25, "e" : 24, "d4" : 23, "d5" : 17, "d6" : 18, "d7" : 22, "backlight" : -1 },
    "backlight-active-low" : false,
    "rows" : 2,
    "columns" : 16,
    "zone" : 0,
    "subzone" : 0,
    "backlight" : true,
    "cursor" : "off",
    "backlight-index" : 0,
    "start-text" : "VSCP rpilcd\nwaiting...",
    "display-events" : true,
    "page-hold" : 10,
    "custom-chars" : [],
    "variables" : [
      { "name" : "temp", "class" : 10, "type" : 6, "sensor-index" : 0, "value" : "measurement" }
    ],
    "pages" : [
      { "time" : 5, "rows" : [ "Temp {temp:5.1f}{temp.unit}", "{date:%d %b}  {time:%H:%M}" ] }
    ],
    "actions" : [],
    "logging" : {
      "console-enable-log": false,
      "console-log-level" : "info",
      "console-pattern" : "[vscpl2drv-rpilcd %c] [%^%l%$] %v",
      "file-enable-log": true,
      "file-log-level" : "info",
      "file-pattern" : "[vscpl2drv-rpilcd %c] [%^%l%$] %v",
      "file-path" : "/var/log/vscp/vscpl2drv-rpilcd.log",
      "file-max-size" : 5242880,
      "file-max-files" : 7
    }
}
```

**interface**
:   **i2c** (default), **gpio** or **simulate**.

**i2c-bus**, **i2c-address**
:   I2C bus (auto, a number, i2c-N, /dev/i2c-N) and address (auto or a number such as "0x27").

**i2c-pins**
:   PCF8574 output (0-7) of **rs**, **rw**, **e**, **backlight**, **d4**-**d7**.

**gpio-chip**, **gpio-pins**
:   GPIO chip, and the GPIO numbers of **rs**, **e**, **d4**-**d7** and optionally **backlight**.

**simulate-file**
:   File the simulated display writes its screen to.

**rows**, **columns**
:   Size of the display. Default 2 x 16.

**zone**, **subzone**
:   Zone and subzone of the display. Default 0.

**backlight**, **backlight-active-low**, **backlight-index**
:   Backlight at start, its polarity, and its index in Set LED events.

**cursor**
:   off, line, block or both.

**start-text**
:   Text shown at start.

**display-events**
:   Act on CLASS1.DISPLAY events. Default true.

**page-hold**
:   Seconds pages wait after other output. Default 10.

**custom-chars**
:   Custom characters: **code** (0-7) and eight **rows**.

**variables**
:   **name**, **class**, **type**, **sensor-index**, **index**, **zone**, **subzone**, **value** (measurement, data, text), **offset**, **data-type**, **initial**.

**pages**
:   **time** (seconds) and **rows** (templates).

**actions**
:   **class**, **type**, **sensor-index**, **index**, **zone**, **subzone**, **action** (clear, text, backlight-on, backlight-off, backlight-toggle, display-on, display-off, next-page, previous-page, page), **text**, **row**, **column**, **clear-row**, **param**.

**debug**, **rx-filter**, **max-queue-size**, **write**, **logging**
:   As for all VSCP Level II drivers.

# EXAMPLES

Clear the display, write "Hello" on row 1 from column 3 and turn the backlight off, from a VSCP tcp/ip link connection to the daemon:

    send 0,102,1,,,,-,0,0,0
    send 0,102,2,,,,-,0,0,0,1,3
    send 0,102,3,,,,-,0,0,0,72,101,108,108,111
    send 0,102,48,,,,-,0,0,0,0

# FILES

*/var/lib/vscp/drivers/level2/libvscpl2drv-rpilcd.so*
:   The driver.

*/usr/local/share/vscpl2drv-rpilcd/rpilcd.json*
:   Sample configuration.

*/dev/i2c-1*
:   The I2C bus of the Raspberry Pi header (enable I2C with **raspi-config**; the user needs the **i2c** group).

# SEE ALSO

**vscpd**(8), **i2cdetect**(8), **vscpl2drv-rpigpio**(1), **vscpl2drv-rpimax6675**(1)

The source code and the full documentation: <https://github.com/grodansparadis/vscpl2drv-rpilcd> and <https://grodansparadis.github.io/vscpl2drv-rpilcd>

The VSCP specification: <https://grodansparadis.github.io/vscp-doc-spec>

# COPYRIGHT

Copyright 2000-2026 Åke Hedman, Grodans Paradis AB. See the LICENSE file of the driver.

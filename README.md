# vscpl2drv-rpilcd

![License](https://img.shields.io/badge/license-MIT-blue.svg)
[![Linux](https://github.com/grodansparadis/vscpl2drv-rpilcd/actions/workflows/build-linux.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-rpilcd/actions/workflows/build-linux.yml?query=branch%3Amaster+is%3Asuccess)
[![Raspberry Pi arm64](https://github.com/grodansparadis/vscpl2drv-rpilcd/actions/workflows/build-raspberry-pi-arm64.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-rpilcd/actions/workflows/build-raspberry-pi-arm64.yml?query=branch%3Amaster+is%3Asuccess)
[![Raspberry Pi armhf](https://github.com/grodansparadis/vscpl2drv-rpilcd/actions/workflows/build-raspberry-pi-armhf.yml/badge.svg?branch=master)](https://github.com/grodansparadis/vscpl2drv-rpilcd/actions/workflows/build-raspberry-pi-armhf.yml?query=branch%3Amaster+is%3Asuccess)
[![Project Status: Active](https://www.repostatus.org/badges/latest/active.svg)](https://www.repostatus.org/#active)

<img src="./logo.png" width="100">

**Documentation:** <https://grodansparadis.github.io/vscpl2drv-rpilcd/>

  * **Available for**: Linux (Raspberry Pi 32-bit and 64-bit, and other Linux computers with I2C or GPIO)
  * **Driver**: libvscpl2drv-rpilcd.so

## Introduction

A VSCP Level II driver that shows text and values from VSCP events on an HD44780 character LCD (16 x 2, 20 x 4 and other sizes).

* **I2C** with a PCF8574 backpack (bus and address found by the driver) or **4-bit GPIO** (RS, E, D4-D7).
* **CLASS1.DISPLAY** events: clear, position, write, display buffer with parameters (`%p001`), show text and Set LED for the backlight.
* **Variables and pages**: values from any event (measurements with their unit) shown in pages of templates such as `Temp {temp:5.1f}{temp.unit}`, with time and date.
* **Actions** tie any event to clear, text, backlight, display on/off or a page.
* UTF-8 text with the display's own characters (°, µ, Ω, arrows), and custom characters.
* **No libraries**: the kernel's I2C and GPIO interfaces are used directly (no wiringPi or pigpio), and no root rights are needed.
* `"interface" : "simulate"` writes the screen to a file, to try a configuration without hardware.

## Documentation

The manual is at <https://grodansparadis.github.io/vscpl2drv-rpilcd> and [as a PDF](https://github.com/grodansparadis/vscpl2drv-rpilcd/releases/download/docs-latest/vscpl2drv-rpilcd.pdf). The sources are in the [docs](./docs) folder.

## Install

Download the Debian package for your computer (arm64 for 64-bit Raspberry Pi OS, armhf for 32-bit, amd64 for a PC) from the [releases](https://github.com/grodansparadis/vscpl2drv-rpilcd/releases) and install it with `sudo apt install ./vscpl2drv-rpilcd_x.y.z_arm64.deb`. Turn on I2C with `raspi-config`.

## Build

```bash
sudo apt install build-essential cmake libssl-dev libexpat1-dev pandoc
./build-unix.sh
```

Everything else is fetched by CMake. `ctest --test-dir build` runs the tests. See [docs/build.md](./docs/build.md), which also shows how to cross-compile for the Raspberry Pi.

## Other sources of information

 * The VSCP site - https://www.vscp.org
 * The VSCP document site - https://docs.vscp.org/
 * VSCP discussions - https://github.com/grodansparadis/vscp/discussions

## License

The driver code is released under the [MIT license](./LICENSE). The documentation is licensed under Creative Commons BY 4.0.

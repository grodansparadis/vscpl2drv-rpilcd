# Install the driver

## Install with apt

Released packages (`vscpl2drv-rpilcd`) are served by the signed VSCP apt repository
[apt.vscp.org](https://apt.vscp.org), for Debian and Raspberry Pi OS (bullseye, bookworm and trixie) and Ubuntu (jammy and noble).
Add the repository once:

```bash
curl -fsSL https://apt.vscp.org/vscp-archive-keyring.gpg \
  | sudo tee /usr/share/keyrings/vscp-archive-keyring.gpg >/dev/null
. /etc/os-release
echo "deb [signed-by=/usr/share/keyrings/vscp-archive-keyring.gpg] https://apt.vscp.org/ $VERSION_CODENAME main" \
  | sudo tee /etc/apt/sources.list.d/vscp.list
sudo apt update
```

then install with

```bash
sudo apt install vscpl2drv-rpilcd
```

and `sudo apt upgrade` brings new releases. Not every release is built for
every distribution and architecture: if apt does not find the package or the
newest version, take it from the
[releases page](https://github.com/grodansparadis/vscpl2drv-rpilcd/releases). See the
[VSCP apt repository](https://github.com/grodansparadis/vscp/wiki/VSCP-apt-repository) wiki page for more.

## Debian package

Download the package for your computer from the [releases](https://github.com/grodansparadis/vscpl2drv-rpilcd/releases):

| Computer | Package |
|----------|---------|
| Raspberry Pi with 64-bit Raspberry Pi OS (Pi 3, 4, 5, Zero 2 W) | `vscpl2drv-rpilcd_x.y.z_arm64.deb` |
| Raspberry Pi with 32-bit Raspberry Pi OS | `vscpl2drv-rpilcd_x.y.z_armhf.deb` |
| Other Linux PC (x86-64) | `vscpl2drv-rpilcd_x.y.z_amd64.deb` |

`uname -m` tells which one: `aarch64` is arm64, `armv7l` is armhf, `x86_64` is amd64. The armhf package is built for ARMv7; build from source on a Pi 1 or Pi Zero (ARMv6).

```bash
sudo apt install ./vscpl2drv-rpilcd_x.y.z_arm64.deb
```

The driver is installed to */var/lib/vscp/drivers/level2/libvscpl2drv-rpilcd.so* and a sample configuration file to */usr/local/share/vscpl2drv-rpilcd/rpilcd.json*.

## I2C display

Most displays are sold with an I2C backpack: a small board with a PCF8574 (or PCF8574A) on the back of the display, with four pins (GND, VCC, SDA, SCL) and a contrast potentiometer.

![I2C backpack wiring](images/lcd-i2c-wiring.svg)

The pins on the Raspberry Pi header:

![Raspberry Pi header pins used by the display](images/lcd-pi-header.svg)

1. Turn on I2C: `sudo raspi-config`, *Interface Options*, *I2C*, or `dtparam=i2c_arm=on` in */boot/firmware/config.txt* (*/boot/config.txt* on older systems), and reboot.
2. Connect the backpack: GND to pin 6, VCC to pin 2 (5 V), SDA to pin 3 (GPIO 2), SCL to pin 5 (GPIO 3).
3. Look for it: `sudo apt install i2c-tools` and `i2cdetect -y 1`. A PCF8574 is at 0x20-0x27 (usually 0x27), a PCF8574A at 0x38-0x3F (usually 0x3F).

**5 V and 3.3 V.** The display needs 5 V. Most backpacks have pull-up resistors on SDA and SCL to their own VCC, which puts 5 V on the Pi's 3.3 V pins. It usually works, but it is safer to remove the backpack's two pull-ups (the Pi has its own to 3.3 V) or to use a level shifter.

With `"i2c-bus" : "auto"` and `"i2c-address" : "auto"` (the defaults) the driver looks on */dev/i2c-1* first, the bus of the Pi's header, then the other buses, at the usual addresses. Set them in the configuration if other I2C devices are on the bus, so the driver does not take another chip at one of those addresses for the display.

Some backpacks wire the PCF8574 to the display in another order. If the display shows nothing or blocks, set `i2c-pins` (see [Configure the driver](./configure.md#i2c)).

![How a backpack connects the PCF8574 to the display](images/lcd-backpack-pins.svg)

`/dev/i2c-*` belongs to the group **i2c** on Raspberry Pi OS. The user that runs the driver (the *vscp* user for the VSCP daemon) must be a member of it:

```bash
sudo usermod -aG i2c vscp
```

## GPIO display (4-bit)

Without a backpack the display is connected to six GPIO pins. The sample configuration uses these (the same as many tutorials):

![Four-bit GPIO wiring](images/lcd-gpio-wiring.svg)

See the header picture under [I2C display](#i2c-display) for where the pins are.


| LCD pin | Signal | Raspberry Pi |
|---------|--------|--------------|
| 1 | VSS | GND |
| 2 | VDD | 5 V |
| 3 | V0 (contrast) | Potentiometer between 5 V and GND (or a resistor to GND) |
| 4 | RS | GPIO 25 (pin 22) |
| 5 | RW | GND (the driver only writes) |
| 6 | E | GPIO 24 (pin 18) |
| 7-10 | D0-D3 | Not connected |
| 11 | D4 | GPIO 23 (pin 16) |
| 12 | D5 | GPIO 17 (pin 11) |
| 13 | D6 | GPIO 18 (pin 12) |
| 14 | D7 | GPIO 22 (pin 15) |
| 15 | A (backlight +) | 5 V through a resistor, or a transistor on a GPIO for `backlight` |
| 16 | K (backlight -) | GND |

RW must be tied to ground: the display then never drives the data lines, so its 5 V cannot reach the Pi.

`/dev/gpiochip*` belongs to the group **gpio**:

```bash
sudo usermod -aG gpio vscp
```

## Use with the VSCP daemon

Add the driver to the daemon's configuration file (*/etc/vscp/vscpd.json*), see [Configure the driver](./configure.md), and put the driver's own configuration file in */etc/vscp/* (for example */etc/vscp/rpilcd.json*). Restart the daemon:

```bash
sudo systemctl restart vscpd
```

## Build from source

See [Build the driver from source](./build.md).

[filename](./bottom-copyright.md ':include')

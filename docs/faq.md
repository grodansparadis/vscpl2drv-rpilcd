# FAQ

## The display shows only blocks on the first row

The display has power but was not set up: the driver did not reach it. Check the log. For I2C, check the address (`i2cdetect -y 1`) and `i2c-pins`; for GPIO, the wiring. A display that was not set up shows a row of blocks when the contrast is turned up.

## The display shows nothing at all

Turn the contrast potentiometer (on the backpack, or on V0). With the wrong contrast the text is there but cannot be seen.

## The text is garbled

* I2C: the backpack is wired another way; set `i2c-pins`.
* GPIO: two data lines are swapped, or RW is not tied to ground.
* Long cables: keep the wires to the display short.

## "Failed to open /dev/i2c-1: Permission denied"

The user that runs the driver is not in the **i2c** group (**gpio** for a GPIO display):

```bash
sudo usermod -aG i2c vscp
```

## "No LCD backpack found"

I2C is not turned on, or the backpack does not answer. Run `i2cdetect -y 1`: if no address shows, check the wiring and the power.

## Are other characters than ASCII shown?

Yes, the driver translates the degree sign, µ, Ω, π, Σ, √, ∞, ä, ö, ü, ñ, arrows and a few more to the display's own characters (the common A00 character ROM). Others are shown as `?`; define them as custom characters.

## Can I use a 20 x 4 or 40 x 2 display?

Yes, set `rows` and `columns`. Displays with two controllers (40 x 4) are not supported.

## Does it work with OLED character displays?

Displays with an HD44780 compatible controller (such as many Winstar OLEDs) work in 4-bit mode.

## Does it work on other computers than the Raspberry Pi?

Yes, on any Linux computer with I2C (`/dev/i2c-*`) or GPIO (`/dev/gpiochip*`). Name the bus or chip in the configuration.

## Where do I find the VSCP level II driver API specification?

[Here](https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_driver_interfaces).

## Which license is used?

The driver code is released under the MIT license. The documentation is licensed under Creative Commons BY 4.0.

[filename](./bottom-copyright.md ':include')

# Configure the driver

The driver is configured with a JSON file, or a JSON string given to the driver in place of the path to the file. Sample files are in the *resources/* folder of the repository, and */usr/local/share/vscpl2drv-rpilcd/rpilcd.json* is installed with the driver.

## Adding the driver to the VSCP daemon

Add the driver to the level II driver section of the VSCP daemon configuration file (default */etc/vscp/vscpd.json*):

```json
"drivers" : {
  "level2" : [
    {
      "enable" : true,
      "name" : "lcd",
      "path-driver" : "/var/lib/vscp/drivers/level2/libvscpl2drv-rpilcd.so",
      "path-config" : "/etc/vscp/rpilcd.json",
      "guid" : "FF:FF:FF:FF:FF:FF:FF:FC:88:99:AA:BB:CC:DD:EE:03"
    }
  ]
}
```

| Option | Description |
|--------|-------------|
| `enable` | The driver is loaded if `true`. |
| `name` | A name of your choice for the driver instance. |
| `path-driver` | Path to the driver. |
| `path-config` | Path to the driver configuration file (described below). |
| `guid` | GUID of the driver instance. CLASS2.LEVEL1.DISPLAY events must be addressed to it. |

For more displays, load the driver once per display, each with its own configuration file, GUID and zone/subzone.

## The configuration file

The sample configuration: an I2C display that shows a temperature and the time.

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

### The display

| Option | Default | Description |
|--------|---------|-------------|
| `interface` | `"i2c"` | `i2c`, `gpio` or `simulate`. |
| `rows`, `columns` | 2, 16 | Size of the display: 1-4 rows, 8-40 columns. |
| `zone`, `subzone` | 0 | Zone and subzone the display answers to in CLASS1.DISPLAY events (255 in an event = all). |
| `backlight` | true | Backlight on when the driver starts. |
| `backlight-active-low` | false | The backlight is on when its signal is low. |
| `backlight-index` | 0 | Index of the backlight in Set LED events. |
| `cursor` | `"off"` | `off`, `line` (underline), `block` (blinking block) or `both`. |
| `start-text` | none | Text shown when the driver starts. `\n` starts a new row. |
| `display-events` | true | Act on CLASS1.DISPLAY events. |
| `custom-chars` | none | Custom characters, see below. |

### I2C

| Option | Default | Description |
|--------|---------|-------------|
| `i2c-bus` | `"auto"` | `auto` (*/dev/i2c-1*, then the other buses), a number, `i2c-N` or `/dev/i2c-N`. |
| `i2c-address` | `"auto"` | `auto` (0x27, 0x3F, then 0x20-0x26 and 0x38-0x3E), or the address, such as `"0x27"` or 39. |
| `i2c-pins` | see below | Which PCF8574 output (0-7) each LCD signal is on. |

The common backpack has `{ "rs" : 0, "rw" : 1, "e" : 2, "backlight" : 3, "d4" : 4, "d5" : 5, "d6" : 6, "d7" : 7 }`. Some (for example older ones from DFRobot and Adafruit) use other wiring; follow the traces on the board or the seller's documentation. `"backlight" : -1` for a backpack without backlight control.

### GPIO

| Option | Default | Description |
|--------|---------|-------------|
| `gpio-chip` | `"auto"` | The GPIO chip: `auto` (the Raspberry Pi header, else gpiochip0), a number, `gpiochipN`, `/dev/gpiochipN` or a label. |
| `gpio-pins` | none | GPIO numbers of `rs`, `e`, `d4`, `d5`, `d6`, `d7` (all needed), and `backlight` (-1 or left out: not controlled). |

### Simulated display

`"interface" : "simulate"` keeps the screen in memory. With `simulate-file` the driver writes the screen to that file whenever it changes: one line per row, in the display's character codes, then a line with the backlight and display state. `watch -n 0.5 cat /tmp/screen.txt` shows it live.

### Custom characters

The display has eight characters of your own, codes 0-7. Each is eight rows of five dots:

```json
"custom-chars" : [
  { "code" : 1, "rows" : [ "0x04", "0x0E", "0x1F", "0x04", "0x04", "0x04", "0x04", "0x00" ] }
]
```

Use them in text as `\u0001` to `\u0007` (code 0 as `\u0008`, since a zero ends a string).

### Variables

Variables take a value from events. Pages and texts show them as `{name}`.

```json
"variables" : [
  { "name" : "out", "class" : 10, "type" : 6, "sensor-index" : 1 },
  { "name" : "power", "class" : 1060, "type" : 14, "index" : 0 },
  { "name" : "count", "class" : 20, "type" : 11, "value" : "data", "offset" : 3, "data-type" : "uint16" },
  { "name" : "status", "class" : 20, "type" : 12, "value" : "text", "offset" : 3, "initial" : "-" }
]
```

| Option | Default | Description |
|--------|---------|-------------|
| `name` | (required) | Name in templates. |
| `class`, `type` | any | Class and type of the events it takes. |
| `sensor-index` | any | Sensor index of a measurement event. |
| `index`, `zone`, `subzone` | any | Data bytes 0, 1 and 2 must have this value, or 255 (after the GUID for CLASS2.LEVEL1 classes). |
| `value` | `"measurement"` | `measurement`: the value and unit of a measurement event (all measurement classes). `data`: a number from the data. `text`: characters from the data. |
| `offset` | 0 | Data byte where the number or text starts. |
| `data-type` | `"uint8"` | `uint8`, `int8`, `uint16`, `int16`, `uint32`, `int32`, `float` or `double`, MSB first. |
| `initial` | none | Value before an event has come (a number or a text). Without it the variable shows `--`. |
| `enable` | true | Set to false to leave it out. |

### Pages

Pages are shown in turn, each for its `time` in seconds, and drawn again every second so times and values are always current:

```json
"pages" : [
  { "time" : 5, "rows" : [ "Out {out:5.1f}{out.unit}", "Power {power:6.0f} W" ] },
  { "time" : 3, "rows" : [ "{date:%a %d %b}", "{time:%H:%M:%S}" ] }
]
```

Rows that are longer than the display are cut, shorter ones are filled with spaces, and missing rows are empty. When something else is written to the display (display events, text actions, Clear), the pages wait `page-hold` seconds (default 10) before they come back.

### Templates

Pages and text actions are templates: UTF-8 text with fields in braces.

| Field | Shows |
|-------|-------|
| `{name}` | The variable *name*. |
| `{name:format}` | The variable with a format: `.1f` one decimal, `5.1f` five wide, `>8` right aligned in eight, `04.0f` zero filled. The format is the [fmt format specification](https://fmt.dev/latest/syntax/), the same as in C++20 and Python. |
| `{name.unit}` | The unit of a measurement variable, such as °C or W. |
| `{time}`, `{time:format}` | The time, `%H:%M` by default. The format is [strftime's](https://man7.org/linux/man-pages/man3/strftime.3.html). |
| `{date}`, `{date:format}` | The date, `%Y-%m-%d` by default. |
| `{value}`, `{unit}` | In actions: the value and unit of the event, if it is a measurement. |
| `{index}`, `{zone}`, `{subzone}` | In actions: data bytes 0, 1 and 2 of the event. |
| `{class}`, `{type}` | In actions: the event's class and type. |
| `{data[n]}` | In actions: data byte *n* of the event as a number. |
| `{text[n]}` | In actions: the event's data from byte *n* as text. |
| `{{`, `}}` | A brace. |

### Actions

Actions tie events to things the display does:

```json
"actions" : [
  { "class" : 1, "type" : 2, "action" : "text", "row" : 1, "column" : 0, "text" : "ALARM zone {zone}" },
  { "class" : 1, "type" : 2, "action" : "backlight-on" },
  { "class" : 30, "type" : 5, "index" : 9, "action" : "backlight-on" },
  { "class" : 30, "type" : 6, "index" : 9, "action" : "backlight-off" },
  { "class" : 20, "type" : 3, "index" : 7, "action" : "next-page" }
]
```

| Option | Default | Description |
|--------|---------|-------------|
| `class`, `type`, `sensor-index`, `index`, `zone`, `subzone` | any | Events it takes, as for variables. |
| `action` | (required) | `clear`, `text`, `backlight-on`, `backlight-off`, `backlight-toggle`, `display-on`, `display-off`, `next-page`, `previous-page` or `page`. |
| `text` | none | Template of a text action. |
| `row`, `column` | -1, 0 | Where the text goes. Row -1: at the cursor. |
| `clear-row` | true | Clear the rest of the row after the text. |
| `param` | 0 | Page number (from 0) of a `page` action. |
| `enable` | true | Set to false to leave it out. |

### General

| Option | Default | Description |
|--------|---------|-------------|
| `debug` | false | Log every event and variable change. |
| `rx-filter` | all | Filter for the events from the host the driver acts on. |
| `max-queue-size` | 32000 | Maximum number of events in the queues. |
| `write` | false | Not used. |

### Logging

| Option | Description |
|--------|-------------|
| `console-enable-log` | Log to the console. |
| `console-log-level` | off, critical, error, warn, info, debug or trace. |
| `console-pattern` | [spdlog pattern](https://github.com/gabime/spdlog/wiki/3.-Custom-formatting). |
| `file-enable-log` | Log to a file. |
| `file-log-level` | off, critical, error, warn, info, debug or trace. |
| `file-pattern` | spdlog pattern. |
| `file-path` | The log file. The user that runs the driver must be allowed to write it. |
| `file-max-size` | Size in bytes at which the file is rotated. |
| `file-max-files` | Number of rotated files kept. |

[filename](./bottom-copyright.md ':include')

# Events and examples

## Display events

With `display-events` on (the default), the driver acts on [CLASS1.DISPLAY](https://grodansparadis.github.io/vscp-doc-spec/#/./class1.display) (class 102) events for its zone and subzone (data bytes 1 and 2; 255 = all). [CLASS2.LEVEL1.DISPLAY](https://grodansparadis.github.io/vscp-doc-spec/#/./class2.level1.display) (class 614) with the driver's GUID in data bytes 0-15, and the same data after it, does the same.

| Type | Event | Data | Does |
|------|-------|------|------|
| 1 | Clear Display | code, zone, subzone | Clears the display; the cursor goes to row 0, column 0. |
| 2 | Position cursor | index, zone, subzone, row, column | Moves the cursor (rows and columns from 0). |
| 3 | Write Display | index, zone, subzone, characters | Writes the characters at the cursor at once. A character 10 (`\n`) starts the next row. |
| 4 | Write Display buffer | index, zone, subzone, characters | Adds the characters to the display buffer; index 0 starts a new buffer. |
| 5 | Show Display Buffer | index, zone, subzone | Clears the display and shows the buffer, with its escapes. |
| 6 | Set Display Buffer Parameter | parameter, data coding, value | Sets parameter *n* for the `%pnnn` escape. If the buffer is shown, it is shown again with the new value. |
| 32 | Show Text | index, zone, subzone, characters | Collects text; index 0 starts a new text. An event with fewer than five characters (or none) ends it, and the text is written at the cursor, with its escapes. |
| 48 | Set LED | index, zone, subzone, state, on time, off time | With index `backlight-index`: state 0 turns the backlight off, 1 on, 2 makes it blink (on and off times in ms, MSB first, 500 ms if left out). |

Characters are the display's own codes (ASCII from 32 to 125, the display's ROM above 160, custom characters 0-7).

### Escapes

The display buffer and Show Text can have escapes:

| Escape | Shows |
|--------|-------|
| `%%` | % |
| `%pnnn` | Parameter *nnn* (three digits), set with Set Display Buffer Parameter. |
| `%t` | The time, hh:mm:ss. |
| `%d` | The date, yyyy-mm-dd. |

### Examples

From a VSCP tcp/ip link connection to the daemon: clear the display, write "Hello" on row 1 from column 3, and turn the backlight off.

```
send 0,102,1,,,,-,0,0,0
send 0,102,2,,,,-,0,0,0,1,3
send 0,102,3,,,,-,0,0,0,72,101,108,108,111
send 0,102,48,,,,-,0,0,0,0
```

A buffer with a value that is updated: "Out 21.5" (parameter 1 as a float, 21.5).

```
send 0,102,4,,,,-,0,0,0,79,117,116,32
send 0,102,4,,,,-,1,0,0,37,112,48,48,49
send 0,102,6,,,,-,1,160,65,172,0,0
send 0,102,5,,,,-,0,0,0
```

## Pages of values

The usual way to show values from the system is variables and pages: the display then shows them without any display events. A display for a heating system:

```json
"rows" : 4, "columns" : 20,
"variables" : [
  { "name" : "out", "class" : 10, "type" : 6, "sensor-index" : 0 },
  { "name" : "in", "class" : 10, "type" : 6, "sensor-index" : 1 },
  { "name" : "supply", "class" : 10, "type" : 6, "sensor-index" : 2 }
],
"pages" : [
  { "time" : 10, "rows" : [ "Out    {out:6.1f}{out.unit}", "In     {in:6.1f}{in.unit}", "Supply {supply:6.1f}{supply.unit}", "{date:%a %d %b}  {time}" ] }
]
```

The values come from the MAX6675 driver, a 1-Wire driver or any other node that sends CLASS1.MEASUREMENT temperatures.

## Actions

Actions let other events change the display. An alarm on row 3 with the backlight on:

```json
"actions" : [
  { "class" : 1, "type" : 2, "action" : "text", "row" : 3, "text" : "ALARM {index} zone {zone}" },
  { "class" : 1, "type" : 2, "action" : "backlight-on" }
]
```

The pages come back `page-hold` seconds later. Use a longer `page-hold`, or no pages, to keep the text.

[filename](./bottom-copyright.md ':include')

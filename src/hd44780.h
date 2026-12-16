// hd44780.h:
//
// This file is part of the VSCP (https://www.vscp.org)
//
// The MIT License (MIT)
//
// Copyright © 2000-2026 Ake Hedman and contributors, the VSCP Project
// <info@vscp.org>
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//
// ----------------------------------------------------------------------------
//  HD44780 character LCD in 4-bit mode, connected
//
//   * over I2C through a PCF8574/PCF8574A backpack (/dev/i2c-N), or
//   * directly to GPIO pins (RS, E, D4-D7, optional backlight), or
//   * simulated (the screen is kept in memory and can be written to a file).
//
//  A copy of the screen is kept, so only characters that change are sent.
// ----------------------------------------------------------------------------

#if !defined(VSCP_HD44780_H__INCLUDED_)
#define VSCP_HD44780_H__INCLUDED_

#include <stdint.h>

#include <string>
#include <vector>

#include "gpio.h"

// How the display is connected
enum class lcdInterface { I2C, GPIO, SIMULATE };

// Cursor
enum class lcdCursor { OFF, LINE, BLOCK, BOTH };

// PCF8574 bits of the LCD signals (the common backpack: P0 RS, P1 RW,
// P2 E, P3 backlight, P4-P7 D4-D7)
struct lcdI2cPins {
  int rs = 0, rw = 1, e = 2, backlight = 3, d4 = 4, d5 = 5, d6 = 6, d7 = 7;
};

// GPIO lines of the LCD signals (-1 = not connected)
struct lcdGpioPins {
  int rs = -1, e = -1, d4 = -1, d5 = -1, d6 = -1, d7 = -1, backlight = -1;
};

///////////////////////////////////////////////////////////////////////////////
// CHd44780
//

class CHd44780 {

public:
  CHd44780(void);
  ~CHd44780(void);

  /*!
    @brief Open an LCD on I2C
    @param bus "auto", a number, i2c-N or /dev/i2c-N
    @param address 0x03-0x77, or -1 to find a PCF8574 backpack
    @param errmsg Set to a description of the problem if the open fails
  */
  bool openI2c(const std::string &bus, int address, const lcdI2cPins &pins, std::string &errmsg);

  /*!
    @brief Open an LCD on GPIO lines
    @param chip GPIO chip (see CGpioChip::open)
  */
  bool openGpio(const std::string &chip, const lcdGpioPins &pins, std::string &errmsg);

  /*!
    @brief Open a simulated LCD
    @param file Write the screen to this file when it changes (empty: no file)
  */
  bool openSimulated(const std::string &file, std::string &errmsg);

  /*!
    @brief Set up the controller
    @param rows Number of rows (1-4)
    @param columns Number of columns (8-40)
  */
  bool init(int rows, int columns);

  void close(void);

  void clear(void);
  void setCursorPos(int row, int column);
  void setCursorType(lcdCursor cursor);
  void setDisplayOn(bool bOn);
  void setBacklight(bool bOn);
  bool getBacklight(void) const { return m_bBacklight; }
  void setBacklightActiveLow(bool b) { m_bBacklightActiveLow = b; }

  /*!
    @brief Write characters at the cursor (LCD character codes), wrapping
      to the next row; '\n' goes to the start of the next row
  */
  void write(const std::string &chars);

  /*!
    @brief Write characters at a position, without moving into other rows
  */
  void writeAt(int row, int column, const std::string &chars);

  /*!
    @brief Define a custom character (code 0-7)
    @param code 0-7
    @param rows Eight rows of five bits
  */
  void defineChar(int code, const uint8_t rows[8]);

  /*!
    @brief Write the screen to the simulation file if it changed
  */
  void flush(void);

  /*!
    @brief UTF-8 text to LCD character codes (ROM A00: degree sign,
      micro, arrows and a few more; others become '?')
  */
  static std::string fromUtf8(const std::string &utf8);

  int getRows(void) const { return m_rows; }
  int getColumns(void) const { return m_columns; }
  const std::vector<std::string> &getScreen(void) const { return m_screen; }
  const std::string &getDescription(void) const { return m_description; }

private:
  void command(uint8_t cmd);
  void data(uint8_t value);
  void send(uint8_t value, bool bData);
  void writeNibble(uint8_t nibble, bool bData);
  void setAddress(int row, int column);
  void putChar(uint8_t ch);
  uint8_t i2cByte(uint8_t nibble, bool bData, bool bE);
  void i2cWrite(const uint8_t *pbuf, size_t len);

  lcdInterface m_interface;
  std::string m_description;  // For the log

  // I2C
  int m_fd;
  lcdI2cPins m_i2cPins;

  // GPIO
  CGpioChip m_chip;
  lcdGpioPins m_gpioPins;

  // Simulation
  std::string m_simFile;
  bool m_bDirty;

  int m_rows;
  int m_columns;
  int m_row;                     // Cursor row (where write() goes)
  int m_column;                  // Cursor column
  int m_addrRow;                 // Where the controller's address counter is
  int m_addrColumn;
  bool m_bBacklight;
  bool m_bBacklightActiveLow;
  bool m_bDisplayOn;
  lcdCursor m_cursor;
  std::vector<std::string> m_screen; // What the display shows
  bool m_bAddressKnown;           // m_addrRow/m_addrColumn are valid
};

#endif // !defined(VSCP_HD44780_H__INCLUDED_)

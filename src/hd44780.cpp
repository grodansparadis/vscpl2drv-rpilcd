// hd44780.cpp:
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

#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <linux/i2c-dev.h>

#include <algorithm>
#include <chrono>
#include <thread>

#include "hd44780.h"

// HD44780 commands
#define LCD_CLEAR         0x01
#define LCD_ENTRY_MODE    0x06 // Increment, no shift
#define LCD_DISPLAY_CTRL  0x08
#define LCD_DISPLAY_ON    0x04
#define LCD_CURSOR_ON     0x02
#define LCD_BLINK_ON      0x01
#define LCD_FUNCTION_4BIT 0x20
#define LCD_TWO_LINES     0x08
#define LCD_SET_CGRAM     0x40
#define LCD_SET_DDRAM     0x80

static void
sleepUs(unsigned us)
{
  std::this_thread::sleep_for(std::chrono::microseconds(us));
}

///////////////////////////////////////////////////////////////////////////////
// Constructor/destructor
//

CHd44780::CHd44780(void)
{
  m_interface          = lcdInterface::SIMULATE;
  m_fd                 = -1;
  m_bDirty             = false;
  m_rows               = 2;
  m_columns            = 16;
  m_row                = 0;
  m_column             = 0;
  m_addrRow            = 0;
  m_addrColumn         = 0;
  m_bBacklight         = true;
  m_bBacklightActiveLow = false;
  m_bDisplayOn         = true;
  m_cursor             = lcdCursor::OFF;
  m_bAddressKnown      = false;
}

CHd44780::~CHd44780(void)
{
  close();
}

///////////////////////////////////////////////////////////////////////////////
// openI2c
//

bool
CHd44780::openI2c(const std::string &bus, int address, const lcdI2cPins &pins, std::string &errmsg)
{
  close();
  m_interface = lcdInterface::I2C;
  m_i2cPins   = pins;

  // The buses to look at
  std::vector<std::string> buses;
  if (bus.empty() || ("auto" == bus)) {
    // The Raspberry Pi header has i2c-1; then the others
    struct stat st;
    if (0 == stat("/dev/i2c-1", &st)) {
      buses.push_back("/dev/i2c-1");
    }
    glob_t g;
    if (0 == glob("/dev/i2c-*", 0, NULL, &g)) {
      for (size_t i = 0; i < g.gl_pathc; i++) {
        if (std::string("/dev/i2c-1") != g.gl_pathv[i]) {
          buses.push_back(g.gl_pathv[i]);
        }
      }
    }
    globfree(&g);
    if (buses.empty()) {
      errmsg = "No I2C bus found (on a Raspberry Pi, turn on I2C with raspi-config)";
      return false;
    }
  }
  else if (0 == bus.rfind("/dev/", 0)) {
    buses.push_back(bus);
  }
  else if (0 == bus.rfind("i2c-", 0)) {
    buses.push_back("/dev/" + bus);
  }
  else {
    buses.push_back("/dev/i2c-" + bus);
  }

  // The addresses to look at: PCF8574A (0x38-0x3F) and PCF8574 (0x20-0x27),
  // the usual 0x27 and 0x3F first
  std::vector<int> addresses;
  if (address >= 0) {
    addresses.push_back(address);
  }
  else {
    addresses = { 0x27, 0x3F };
    for (int a = 0x20; a <= 0x26; a++) {
      addresses.push_back(a);
    }
    for (int a = 0x38; a <= 0x3E; a++) {
      addresses.push_back(a);
    }
  }

  std::string lastError;
  for (const std::string &dev : buses) {
    int fd = ::open(dev.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) {
      lastError = "Failed to open " + dev + ": " + strerror(errno);
      if (EACCES == errno) {
        lastError += " (add the user to the group that owns the device, normally i2c)";
      }
      continue;
    }
    for (int a : addresses) {
      if (ioctl(fd, I2C_SLAVE, a) < 0) {
        lastError = "Failed to address 0x" + std::to_string(a) + " on " + dev + ": " + strerror(errno);
        continue;
      }
      // A device that answers a read is there (a PCF8574 returns its pins)
      uint8_t b;
      if ((1 == read(fd, &b, 1)) || (address >= 0)) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%s address 0x%02X", dev.c_str(), a);
        m_description = buf;
        m_fd          = fd;
        return true;
      }
    }
    ::close(fd);
    if (lastError.empty()) {
      lastError = "No LCD backpack answers on " + dev;
    }
  }

  errmsg = lastError.empty() ? "No LCD backpack found" : lastError;
  return false;
}

///////////////////////////////////////////////////////////////////////////////
// openGpio
//

bool
CHd44780::openGpio(const std::string &chip, const lcdGpioPins &pins, std::string &errmsg)
{
  close();
  m_interface = lcdInterface::GPIO;
  m_gpioPins  = pins;

  if ((pins.rs < 0) || (pins.e < 0) || (pins.d4 < 0) || (pins.d5 < 0) || (pins.d6 < 0) || (pins.d7 < 0)) {
    errmsg = "The GPIO interface needs the pins rs, e, d4, d5, d6 and d7";
    return false;
  }
  if (!m_chip.open(chip, errmsg)) {
    return false;
  }

  struct {
    int pin;
    const char *name;
  } lines[] = { { pins.rs, "lcd-rs" }, { pins.e, "lcd-e" },   { pins.d4, "lcd-d4" },          { pins.d5, "lcd-d5" },
                { pins.d6, "lcd-d6" }, { pins.d7, "lcd-d7" }, { pins.backlight, "lcd-backlight" } };
  for (auto &l : lines) {
    if (l.pin < 0) {
      continue;
    }
    bool bInitial = (pins.backlight == l.pin) ? !m_bBacklightActiveLow : false;
    if (!m_chip.requestOutput(l.pin, l.name, gpioDrive::PUSH_PULL, false, bInitial, errmsg)) {
      m_chip.close();
      return false;
    }
  }

  m_description = m_chip.getPath() + " (" + m_chip.getLabel() + ") RS " + std::to_string(pins.rs) + ", E " +
                  std::to_string(pins.e) + ", D4-D7 " + std::to_string(pins.d4) + "," + std::to_string(pins.d5) +
                  "," + std::to_string(pins.d6) + "," + std::to_string(pins.d7);
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// openSimulated
//

bool
CHd44780::openSimulated(const std::string &file, std::string & /*errmsg*/)
{
  close();
  m_interface   = lcdInterface::SIMULATE;
  m_simFile     = file;
  m_description = "simulated" + (file.empty() ? std::string() : " (screen in " + file + ")");
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// close
//

void
CHd44780::close(void)
{
  if (m_fd >= 0) {
    ::close(m_fd);
  }
  m_fd = -1;
  m_chip.close();
}

///////////////////////////////////////////////////////////////////////////////
// i2cByte, i2cWrite
//

uint8_t
CHd44780::i2cByte(uint8_t nibble, bool bData, bool bE)
{
  uint8_t b = 0;
  if (nibble & 0x01) {
    b |= 1 << m_i2cPins.d4;
  }
  if (nibble & 0x02) {
    b |= 1 << m_i2cPins.d5;
  }
  if (nibble & 0x04) {
    b |= 1 << m_i2cPins.d6;
  }
  if (nibble & 0x08) {
    b |= 1 << m_i2cPins.d7;
  }
  if (bData) {
    b |= 1 << m_i2cPins.rs;
  }
  if (bE) {
    b |= 1 << m_i2cPins.e;
  }
  if ((m_i2cPins.backlight >= 0) && (m_bBacklight != m_bBacklightActiveLow)) {
    b |= 1 << m_i2cPins.backlight;
  }
  return b; // RW stays low (write)
}

void
CHd44780::i2cWrite(const uint8_t *pbuf, size_t len)
{
  if ((m_fd >= 0) && (::write(m_fd, pbuf, len) != (ssize_t) len)) {
    // Try once more: a busy bus can lose a transfer
    sleepUs(100);
    if (::write(m_fd, pbuf, len) != (ssize_t) len) {
      m_bAddressKnown = false;
    }
  }
}

///////////////////////////////////////////////////////////////////////////////
// writeNibble
//

void
CHd44780::writeNibble(uint8_t nibble, bool bData)
{
  if (lcdInterface::I2C == m_interface) {
    // The PCF8574 sets its pins after each byte: E high, then E low
    uint8_t buf[2] = { i2cByte(nibble, bData, true), i2cByte(nibble, bData, false) };
    i2cWrite(buf, 2);
  }
  else if (lcdInterface::GPIO == m_interface) {
    m_chip.setValue(m_gpioPins.rs, bData);
    m_chip.setValue(m_gpioPins.d4, nibble & 0x01);
    m_chip.setValue(m_gpioPins.d5, nibble & 0x02);
    m_chip.setValue(m_gpioPins.d6, nibble & 0x04);
    m_chip.setValue(m_gpioPins.d7, nibble & 0x08);
    m_chip.setValue(m_gpioPins.e, true);
    sleepUs(1); // E high at least 450 ns
    m_chip.setValue(m_gpioPins.e, false);
    sleepUs(50); // Most commands take 37 us
  }
}

///////////////////////////////////////////////////////////////////////////////
// send, command, data
//

void
CHd44780::send(uint8_t value, bool bData)
{
  if (lcdInterface::I2C == m_interface) {
    uint8_t buf[4] = { i2cByte(value >> 4, bData, true),
                       i2cByte(value >> 4, bData, false),
                       i2cByte(value & 0x0F, bData, true),
                       i2cByte(value & 0x0F, bData, false) };
    i2cWrite(buf, 4);
  }
  else {
    writeNibble(value >> 4, bData);
    writeNibble(value & 0x0F, bData);
  }
}

void
CHd44780::command(uint8_t cmd)
{
  send(cmd, false);
  if ((LCD_CLEAR == cmd) || (0x02 == cmd)) {
    sleepUs(2000); // Clear and home take 1.52 ms
  }
}

void
CHd44780::data(uint8_t value)
{
  send(value, true);
}

///////////////////////////////////////////////////////////////////////////////
// init
//

bool
CHd44780::init(int rows, int columns)
{
  m_rows    = std::clamp(rows, 1, 4);
  m_columns = std::clamp(columns, 8, 40);
  m_screen.assign(m_rows, std::string(m_columns, ' '));

  if (lcdInterface::SIMULATE != m_interface) {
    // The 4-bit start sequence (HD44780 data sheet, figure 24)
    sleepUs(50000);
    writeNibble(0x03, false);
    sleepUs(4500);
    writeNibble(0x03, false);
    sleepUs(4500);
    writeNibble(0x03, false);
    sleepUs(150);
    writeNibble(0x02, false);
    command(LCD_FUNCTION_4BIT | ((m_rows > 1) ? LCD_TWO_LINES : 0));
    command(LCD_DISPLAY_CTRL); // Off while set up
    command(LCD_CLEAR);
    command(LCD_ENTRY_MODE);
  }
  setCursorType(m_cursor);
  setBacklight(m_bBacklight);

  m_row = m_column = 0;
  m_addrRow = m_addrColumn = 0;
  m_bAddressKnown          = true;
  m_bDirty                 = true;
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// Display control
//

void
CHd44780::clear(void)
{
  command(LCD_CLEAR);
  m_screen.assign(m_rows, std::string(m_columns, ' '));
  m_row = m_column = 0;
  m_addrRow = m_addrColumn = 0;
  m_bAddressKnown          = true;
  m_bDirty                 = true;
}

void
CHd44780::setCursorType(lcdCursor cursor)
{
  m_cursor    = cursor;
  uint8_t cmd = LCD_DISPLAY_CTRL;
  if (m_bDisplayOn) {
    cmd |= LCD_DISPLAY_ON;
  }
  if ((lcdCursor::LINE == cursor) || (lcdCursor::BOTH == cursor)) {
    cmd |= LCD_CURSOR_ON;
  }
  if ((lcdCursor::BLOCK == cursor) || (lcdCursor::BOTH == cursor)) {
    cmd |= LCD_BLINK_ON;
  }
  command(cmd);
}

void
CHd44780::setDisplayOn(bool bOn)
{
  m_bDisplayOn = bOn;
  setCursorType(m_cursor);
  m_bDirty = true;
}

void
CHd44780::setBacklight(bool bOn)
{
  m_bBacklight = bOn;
  if (lcdInterface::I2C == m_interface) {
    uint8_t b = i2cByte(0, false, false);
    i2cWrite(&b, 1);
  }
  else if ((lcdInterface::GPIO == m_interface) && (m_gpioPins.backlight >= 0)) {
    m_chip.setValue(m_gpioPins.backlight, bOn != m_bBacklightActiveLow);
  }
  m_bDirty = true;
}

///////////////////////////////////////////////////////////////////////////////
// setAddress, setCursorPos
//

void
CHd44780::setAddress(int row, int column)
{
  // DDRAM address of the rows: 0x00, 0x40, then the same + columns (a
  // 20x4 display: 0x00, 0x40, 0x14, 0x54; 16x4: 0x00, 0x40, 0x10, 0x50)
  static const int base[4] = { 0x00, 0x40, 0x00, 0x40 };
  int addr                 = base[row] + ((row >= 2) ? m_columns : 0) + column;
  command(LCD_SET_DDRAM | (addr & 0x7F));
  m_addrRow       = row;
  m_addrColumn    = column;
  m_bAddressKnown = true;
}

void
CHd44780::setCursorPos(int row, int column)
{
  m_row    = std::clamp(row, 0, m_rows - 1);
  m_column = std::clamp(column, 0, m_columns - 1);
  if (lcdCursor::OFF != m_cursor) {
    setAddress(m_row, m_column);
  }
}

///////////////////////////////////////////////////////////////////////////////
// writeAt
//

void
CHd44780::writeAt(int row, int column, const std::string &chars)
{
  if ((row < 0) || (row >= m_rows)) {
    return;
  }
  for (size_t i = 0; i < chars.length(); i++) {
    int col = column + static_cast<int>(i);
    if ((col < 0) || (col >= m_columns)) {
      continue;
    }
    char ch = chars[i];
    if (m_screen[row][col] == ch) {
      continue; // Already shown
    }
    if (!m_bAddressKnown || (m_addrRow != row) || (m_addrColumn != col)) {
      setAddress(row, col);
    }
    data(static_cast<uint8_t>(ch));
    m_screen[row][col] = ch;
    m_addrColumn       = col + 1;
    m_bAddressKnown    = (m_addrColumn < m_columns);
    m_bDirty           = true;
  }
}

///////////////////////////////////////////////////////////////////////////////
// write
//

void
CHd44780::write(const std::string &chars)
{
  for (char ch : chars) {
    if ('\n' == ch) {
      m_row    = (m_row + 1) % m_rows;
      m_column = 0;
      continue;
    }
    if (m_column >= m_columns) {
      m_row    = (m_row + 1) % m_rows;
      m_column = 0;
    }
    writeAt(m_row, m_column, std::string(1, ch));
    m_column++;
  }
  if (lcdCursor::OFF != m_cursor) {
    setAddress(m_row, std::min(m_column, m_columns - 1));
  }
}

///////////////////////////////////////////////////////////////////////////////
// defineChar
//

void
CHd44780::defineChar(int code, const uint8_t rows[8])
{
  command(LCD_SET_CGRAM | ((code & 7) << 3));
  for (int i = 0; i < 8; i++) {
    data(rows[i] & 0x1F);
  }
  m_bAddressKnown = false;
  // Positions showing the character show the new pattern: in the
  // simulation file it is still the code
  m_bDirty = true;
}

///////////////////////////////////////////////////////////////////////////////
// flush
//

void
CHd44780::flush(void)
{
  if (!m_bDirty || (lcdInterface::SIMULATE != m_interface) || m_simFile.empty()) {
    m_bDirty = false;
    return;
  }
  m_bDirty = false;

  // Write to a new file and rename it, so a reader never sees half a screen
  std::string tmp = m_simFile + ".tmp";
  FILE *fp        = fopen(tmp.c_str(), "w");
  if (NULL == fp) {
    return;
  }
  for (const std::string &row : m_screen) {
    fprintf(fp, "%s\n", row.c_str());
  }
  fprintf(fp, "backlight=%s display=%s\n", m_bBacklight ? "on" : "off", m_bDisplayOn ? "on" : "off");
  fclose(fp);
  rename(tmp.c_str(), m_simFile.c_str());
}

///////////////////////////////////////////////////////////////////////////////
// fromUtf8
//

std::string
CHd44780::fromUtf8(const std::string &utf8)
{
  // Characters of the A00 (Japanese) character ROM, the usual one
  static const struct {
    uint32_t cp;
    uint8_t code;
  } map[] = { { 0x00B0, 0xDF }, // degree
              { 0x00B5, 0xE4 }, // micro
              { 0x03BC, 0xE4 }, // mu
              { 0x03B1, 0xE0 }, // alpha
              { 0x00E4, 0xE1 }, // a umlaut
              { 0x03B2, 0xE2 }, // beta
              { 0x00DF, 0xE2 }, // sharp s
              { 0x03B5, 0xE3 }, // epsilon
              { 0x03C3, 0xE5 }, // sigma
              { 0x03C1, 0xE6 }, // rho
              { 0x221A, 0xE8 }, // square root
              { 0x00A2, 0xEC }, // cent
              { 0x00F1, 0xEE }, // n tilde
              { 0x00F6, 0xEF }, // o umlaut
              { 0x03B8, 0xF2 }, // theta
              { 0x221E, 0xF3 }, // infinity
              { 0x03A9, 0xF4 }, // Omega
              { 0x00FC, 0xF5 }, // u umlaut
              { 0x03A3, 0xF6 }, // Sigma
              { 0x03C0, 0xF7 }, // pi
              { 0x00F7, 0xFD }, // division
              { 0x2588, 0xFF }, // full block
              { 0x2192, 0x7E }, // right arrow
              { 0x2190, 0x7F }, // left arrow
              { 0x00A5, 0x5C }, // yen
              { 0, 0 } };

  std::string out;
  size_t i = 0;
  while (i < utf8.length()) {
    uint8_t c   = static_cast<uint8_t>(utf8[i]);
    uint32_t cp = 0;
    int n       = 0;
    if (c < 0x80) {
      cp = c;
      n  = 1;
    }
    else if ((c & 0xE0) == 0xC0) {
      cp = c & 0x1F;
      n  = 2;
    }
    else if ((c & 0xF0) == 0xE0) {
      cp = c & 0x0F;
      n  = 3;
    }
    else if ((c & 0xF8) == 0xF0) {
      cp = c & 0x07;
      n  = 4;
    }
    else {
      out += '?';
      i++;
      continue;
    }
    if (i + n > utf8.length()) {
      out += '?';
      break;
    }
    for (int k = 1; k < n; k++) {
      cp = (cp << 6) | (static_cast<uint8_t>(utf8[i + k]) & 0x3F);
    }
    i += n;

    if ('\n' == cp) {
      out += '\n';
    }
    else if ((cp >= 1) && (cp <= 0x0F)) {
      // Custom characters 0-7 (also at 8-15)
      out += static_cast<char>(cp & 0x07 ? cp : 0x08);
    }
    else if ((cp >= 0x20) && (cp <= 0x7D) && ('\\' != cp)) {
      out += static_cast<char>(cp);
    }
    else {
      uint8_t code = '?';
      for (int k = 0; map[k].cp; k++) {
        if (map[k].cp == cp) {
          code = map[k].code;
          break;
        }
      }
      out += static_cast<char>(code);
    }
  }
  return out;
}

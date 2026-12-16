// test-rpilcd.cpp
//
// Loads the driver through the VSCP Level II driver API with a simulated
// LCD, which writes its screen to a file, and checks the display events,
// the display buffer and its parameters, the backlight, variables, pages,
// actions and the character translation.
//
// Usage: test-rpilcd <path to the driver shared library>
//
// This file is part of the VSCP (https://www.vscp.org)
//
// The MIT License (MIT)
//
// Copyright © 2000-2026 Ake Hedman and contributors, the VSCP Project
// <info@vscp.org>
//

#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <chrono>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <vscp.h>
#include <vscp-class.h>
#include <vscp-type.h>

// The driver API
typedef long (*fnOpen)(const char *, const char *);
typedef int (*fnClose)(long);
typedef int (*fnWrite)(long, const vscpEvent *, unsigned long);
typedef unsigned long (*fnGetVersion)(void);

static fnOpen pOpen;
static fnClose pClose;
static fnWrite pWrite;
static fnGetVersion pGetVersion;

static int g_failed = 0;
static int g_passed = 0;
static std::string g_file;

// The driver's GUID
static const uint8_t g_guid[16] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFC,
                                    0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x00, 0x04 };

static void
check(bool ok, const std::string &what)
{
  if (ok) {
    g_passed++;
    printf("PASS: %s\n", what.c_str());
  }
  else {
    g_failed++;
    printf("FAIL: %s\n", what.c_str());
  }
}

static std::string
config(const std::string &extra)
{
  return std::string("{ \"interface\" : \"simulate\", \"simulate-file\" : \"") + g_file + "\", " + extra +
         " \"logging\" : { \"console-enable-log\" : false, \"file-enable-log\" : false } }";
}

static void
send(long h, uint16_t vscp_class, uint16_t vscp_type, const std::vector<uint8_t> &data)
{
  vscpEvent ev;
  memset(&ev, 0, sizeof(ev));
  ev.head       = VSCP_PRIORITY_NORMAL;
  ev.vscp_class = vscp_class;
  ev.vscp_type  = vscp_type;
  ev.sizeData   = static_cast<uint16_t>(data.size());
  ev.pdata      = ev.sizeData ? const_cast<uint8_t *>(data.data()) : NULL;
  if (0 != pWrite(h, &ev, 100)) {
    check(false, "VSCPWrite");
  }
}

// Text as display data: index, zone, subzone, then the characters
static std::vector<uint8_t>
text(uint8_t index, const std::string &chars, uint8_t zone = 0, uint8_t subzone = 0)
{
  std::vector<uint8_t> d = { index, zone, subzone };
  d.insert(d.end(), chars.begin(), chars.end());
  return d;
}

// The screen file after the driver had time to draw: rows, then the state line
static std::vector<std::string>
screen(int waitMs = 250)
{
  std::this_thread::sleep_for(std::chrono::milliseconds(waitMs));
  std::vector<std::string> rows;
  std::ifstream f(g_file);
  std::string line;
  while (std::getline(f, line)) {
    rows.push_back(line);
  }
  return rows;
}

static std::string
show(const std::vector<std::string> &s)
{
  std::string out;
  for (const std::string &r : s) {
    out += "      |" + r + "|\n";
  }
  return out;
}

static void
expectScreen(const std::vector<std::string> &want, const std::string &what, int waitMs = 250)
{
  // After the wait the screen is read until it is right, for at most 1.5 s
  // more: a busy computer (CI) can be slow to draw
  std::vector<std::string> got = screen(waitMs);
  bool ok                      = false;
  for (int n = 0; n <= 60; n++) {
    ok = (got.size() >= want.size());
    for (size_t i = 0; ok && (i < want.size()); i++) {
      ok = (got[i] == want[i]);
    }
    if (ok || (60 == n)) {
      break;
    }
    got = screen(25);
  }
  if (!ok) {
    printf("%s", show(got).c_str());
  }
  check(ok, what);
}

int
main(int argc, char *argv[])
{
  // Unbuffered: if the test is stopped, what it printed is not lost
  setvbuf(stdout, NULL, _IONBF, 0);

  if (argc < 2) {
    fprintf(stderr, "Usage: %s <path to the driver>\n", argv[0]);
    return 2;
  }

  void *lib = dlopen(argv[1], RTLD_NOW);
  if (NULL == lib) {
    fprintf(stderr, "Failed to load %s: %s\n", argv[1], dlerror());
    return 2;
  }
  pOpen       = (fnOpen) dlsym(lib, "VSCPOpen");
  pClose      = (fnClose) dlsym(lib, "VSCPClose");
  pWrite      = (fnWrite) dlsym(lib, "VSCPWrite");
  pGetVersion = (fnGetVersion) dlsym(lib, "VSCPGetVersion");
  if (!pOpen || !pClose || !pWrite || !pGetVersion) {
    fprintf(stderr, "The driver does not have the Level II driver API\n");
    return 2;
  }
  printf("Driver version 0x%08lX\n", pGetVersion());

  char tmpl[] = "/tmp/test-rpilcd-XXXXXX";
  int fd      = mkstemp(tmpl);
  if (fd < 0) {
    fprintf(stderr, "No temporary file\n");
    return 2;
  }
  close(fd);
  g_file = tmpl;

  const std::string E16(16, ' ');

  // ---- Display events ----

  long h = pOpen(config("\"start-text\" : \"25°C → ok\\nline 2\", ").c_str(), (const char *) g_guid);
  check(0 != h, "VSCPOpen with a simulated 16 x 2 LCD");
  if (0 == h) {
    return 1;
  }
  expectScreen({ "25\xDF" "C \x7E ok       ", "line 2          ", "backlight=on display=on" },
               "Start text, with the degree sign and the arrow in the LCD's codes");

  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_CLEAR_DISPLAY, { 0, 0, 0 });
  expectScreen({ E16, E16 }, "Clear Display");

  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_POSITION_CURSOR, { 0, 0, 0, 1, 3 });
  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_WRITE_DISPLAY, text(0, "Hello"));
  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_WRITE_DISPLAY, text(1, " VSCP"));
  expectScreen({ E16, "   Hello VSCP   " }, "Position cursor (1,3) and two Write Display events");

  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_WRITE_DISPLAY, text(0, "XXXXX", 7));
  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_CLEAR_DISPLAY, { 0, 0, 9 });
  expectScreen({ E16, "   Hello VSCP   " }, "Events for another zone or subzone are ignored");

  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_CLEAR_DISPLAY, { 0, 255, 255 });
  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SHOW_TEXT, text(0, "Temp:"));
  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SHOW_TEXT, text(1, " 100%"));
  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SHOW_TEXT, text(2, "%\nOK"));
  expectScreen({ "Temp: 100%      ", "OK              " }, "Show Text in three events, ended by a short one; %% and a new line");

  // Display buffer with a parameter: 21.5 as a float (coding 0xA0, unit 0, index 0)
  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SET_DISPLAY_BUFFER_PARAM, { 7, 0xA0, 0x41, 0xAC, 0x00, 0x00 });
  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_WRITE_DISPLAY_BUFFER, text(0, "Out "));
  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_WRITE_DISPLAY_BUFFER, text(1, "%p007"));
  expectScreen({ "Temp: 100%      ", "OK              " }, "Write Display Buffer does not show it");
  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SHOW_DISPLAY_BUFFER, { 0, 0, 0 });
  expectScreen({ "Out 21.5        ", E16 }, "Show Display Buffer, with parameter 7 = 21.5");
  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SET_DISPLAY_BUFFER_PARAM, { 7, 0xA0, 0xC1, 0x20, 0x00, 0x00 });
  expectScreen({ "Out -10         ", E16 }, "A new parameter value updates the shown buffer (-10)");

  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SET_LED, { 0, 0, 0, 0 });
  std::vector<std::string> s = screen();
  check((s.size() == 3) && ("backlight=off display=on" == s[2]), "Set LED index 0 off: backlight off");
  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SET_LED, { 0, 0, 0, 1 });
  s = screen();
  check((s.size() == 3) && ("backlight=on display=on" == s[2]), "Set LED index 0 on: backlight on");
  send(h, VSCP_CLASS1_DISPLAY, VSCP_TYPE_DISPLAY_SET_LED, { 1, 0, 0, 0 });
  s = screen();
  check((s.size() == 3) && ("backlight=on display=on" == s[2]), "Set LED index 1: not the backlight");

  std::vector<uint8_t> d(g_guid, g_guid + 16);
  std::vector<uint8_t> t = text(0, "GUID");
  d.insert(d.end(), t.begin(), t.end());
  send(h, VSCP_CLASS2_LEVEL1_DISPLAY, VSCP_TYPE_DISPLAY_CLEAR_DISPLAY, std::vector<uint8_t>(d.begin(), d.begin() + 19));
  send(h, VSCP_CLASS2_LEVEL1_DISPLAY, VSCP_TYPE_DISPLAY_WRITE_DISPLAY, d);
  expectScreen({ "GUID            ", E16 }, "CLASS2.LEVEL1.DISPLAY with the driver's GUID");
  pClose(h);

  // ---- Variables, pages and actions ----

  std::string cfg =
    std::string("\"rows\" : 2, \"columns\" : 20, \"page-hold\" : 0.6, ") +
    "\"variables\" : [ { \"name\" : \"temp\", \"class\" : 10, \"type\" : 6, \"sensor-index\" : 1 }, " +
    "{ \"name\" : \"count\", \"class\" : 20, \"type\" : 11, \"value\" : \"data\", \"offset\" : 3, \"data-type\" : \"uint16\" }, " +
    "{ \"name\" : \"msg\", \"class\" : 20, \"type\" : 12, \"value\" : \"text\", \"offset\" : 3, \"initial\" : \"none\" } ], " +
    "\"pages\" : [ { \"time\" : 1.5, \"rows\" : [ \"T={temp:.1f}{temp.unit}\", \"n={count} {msg:>8}\" ] }, " +
    "{ \"time\" : 1.5, \"rows\" : [ \"Page 2\" ] } ], " +
    "\"actions\" : [ { \"class\" : 20, \"type\" : 3, \"action\" : \"text\", \"row\" : 1, \"column\" : 0, " +
    "\"text\" : \"On {index} z{zone} d3={data[3]}\" }, " +
    "{ \"class\" : 20, \"type\" : 4, \"index\" : 2, \"action\" : \"backlight-toggle\" }, " +
    "{ \"class\" : 20, \"type\" : 9, \"action\" : \"page\", \"param\" : 1 } ], ";
  h = pOpen(config(cfg).c_str(), (const char *) g_guid);
  check(0 != h, "VSCPOpen with variables, two pages and actions");
  if (h) {
    const std::string E20(20, ' ');
    expectScreen({ "T=--                ", "n=--     none       " }, "Page 1 before any values: -- and the initial text", 150);

    // 21.5 C as a float measurement from sensor 1 (0xA0 | unit 1 << 3 | 1)
    send(h, VSCP_CLASS1_MEASUREMENT, VSCP_TYPE_MEASUREMENT_TEMPERATURE, { 0xA9, 0x41, 0xAC, 0x00, 0x00 });
    send(h, VSCP_CLASS1_MEASUREMENT, VSCP_TYPE_MEASUREMENT_TEMPERATURE, { 0xA8, 0x42, 0xC8, 0x00, 0x00 });
    send(h, VSCP_CLASS1_INFORMATION, 11, { 0, 0, 0, 0x01, 0x2C });
    send(h, VSCP_CLASS1_INFORMATION, 12, { 0, 0, 0, 'h', 'e', 'l', 'l', 'o' });
    expectScreen({ "T=21.5\xDF" "C            ", "n=300    hello      " },
                 "Variables: measurement of sensor 1 only (not sensor 0), uint16 300 and text", 150);

    expectScreen({ "Page 2              ", E20 }, "The next page after its time", 1500);
    expectScreen({ "T=21.5\xDF" "C            ", "n=300    hello      " }, "... and back to page 1", 1500);

    send(h, VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_ON, { 4, 5, 6, 77 });
    expectScreen({ "T=21.5\xDF" "C            ", "On 4 z5 d3=77       " }, "Action: text with {index}, {zone} and {data[3]}", 100);
    expectScreen({ "T=21.5\xDF" "C            ", "n=300    hello      " }, "Pages come back after page-hold", 900);

    send(h, VSCP_CLASS1_INFORMATION, 9, { 0, 0, 0 });
    expectScreen({ "Page 2              ", E20 }, "Action: go to page 2", 150);

    send(h, VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_OFF, { 2, 0, 0 });
    s = screen(150);
    check((s.size() == 3) && ("backlight=off display=on" == s[2]), "Action: backlight toggle (index 2)");
    send(h, VSCP_CLASS1_INFORMATION, VSCP_TYPE_INFORMATION_OFF, { 3, 0, 0 });
    s = screen(150);
    check((s.size() == 3) && ("backlight=off display=on" == s[2]), "... index 3 does not match");
    pClose(h);
  }

  // ---- Errors ----

  check(0 == pOpen(config("\"interface\" : \"i2c\", \"i2c-bus\" : \"/dev/i2c-no-such-bus\", ").c_str(),
                   (const char *) g_guid),
        "Missing I2C bus: VSCPOpen fails");
  check(0 == pOpen(config("\"interface\" : \"gpio\", \"gpio-pins\" : { \"rs\" : 1 }, ").c_str(), (const char *) g_guid),
        "GPIO interface without all pins: VSCPOpen fails");
  check(0 == pOpen(config("\"interface\" : \"serial\", ").c_str(), (const char *) g_guid),
        "Unknown interface: VSCPOpen fails");

  unlink(g_file.c_str());
  printf("\n%d passed, %d failed\n", g_passed, g_failed);
  return g_failed ? 1 : 0;
}

// rpilcd.h:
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
//  The main driver class of the LCD driver: shows CLASS1.DISPLAY events,
//  values from other events and pages of templates on an HD44780 LCD.
// ----------------------------------------------------------------------------

#if !defined(VSCP_RPILCD_DRV_H__INCLUDED_)
#define VSCP_RPILCD_DRV_H__INCLUDED_


#include <chrono>
#include <list>
#include <map>
#include <vector>
#include <string>

#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include <semaphore.h>
#include <syslog.h>
#include <unistd.h>

#include <time.h>

#include <guid.h>
#include <vscp.h>

#include <nlohmann/json.hpp> // Needs C++11  -std=c++11

#include "spdlog/sinks/rotating_file_sink.h"
#include "spdlog/spdlog.h"

#include "hd44780.h"

// https://github.com/nlohmann/json
using json = nlohmann::json;

// Maximum number of events in the send queue
const uint16_t MAX_ITEMS_IN_QUEUE = 32000;

#define DRIVER_COPYRIGHT "Copyright © 2000-2026 Ake Hedman, the VSCP Project, https://www.vscp.org"

typedef std::chrono::steady_clock::time_point timepoint_t;

// Which events a variable or an action takes
struct match_t {
  int vscp_class = -1;   // -1 = any
  int vscp_type  = -1;   // -1 = any
  int sensorIndex = -1;  // Sensor index of a measurement, -1 = any
  int index      = -1;   // Data byte 0 (after a GUID for CLASS2.LEVEL1), -1 = any
  int zone       = -1;   // Data byte 1, -1 = any
  int subzone    = -1;   // Data byte 2, -1 = any
};

///////////////////////////////////////////////////////////////////////////////
// variable_t
//
// A value taken from events, shown in pages as {name}
//

struct variable_t {
  std::string name;     // Name in templates
  match_t match;        // Events it takes
  std::string kind;     // measurement, data or text
  int offset;           // Data offset (data, text)
  std::string dataType; // uint8, int8, uint16, int16, uint32, int32, float, double
  bool bValid;          // A value has been received
  bool bNumber;         // value (else text)
  double value;         // Number
  std::string text;     // Text
  std::string unit;     // Unit symbol (UTF-8)
};

// Actions
enum class lcdAction { CLEAR, TEXT, BACKLIGHT_ON, BACKLIGHT_OFF, BACKLIGHT_TOGGLE, NEXT_PAGE, PREVIOUS_PAGE, PAGE, DISPLAY_ON, DISPLAY_OFF };

///////////////////////////////////////////////////////////////////////////////
// action_t
//

struct action_t {
  match_t match;     // Events it takes
  lcdAction action;  // What to do
  std::string text;  // Template (text)
  int row;           // Row of the text, -1 = at the cursor
  int column;        // Column of the text
  double param;      // Page number
  bool bClearRow;    // Clear the rest of the row after the text
};

///////////////////////////////////////////////////////////////////////////////
// page_t
//

struct page_t {
  std::vector<std::string> rows; // Templates of the rows
  double time;                   // Seconds it is shown
};

///////////////////////////////////////////////////////////////////////////////
// CLcdDrv
//
// The main driver class. The VSCP driver API (see vscpl2drv-rpilcd.cpp)
// forwards all calls to an instance of this class.
//

class CLcdDrv {

public:
  CLcdDrv(void);
  ~CLcdDrv(void);

  /*!
    @brief Init and start the driver
    @param path Path to configuration file (or JSON configuration string)
    @param pguid Pointer to GUID for the driver
    @return VSCP_ERROR_SUCCESS if all is OK, otherwise VSCP error code.
  */
  int open(std::string &path, const uint8_t *pguid);

  /*!
    @brief Close the driver
    @return VSCP_ERROR_SUCCESS if all is OK, otherwise VSCP error code.
  */
  int close(void);

  /*!
    @brief Load configuration from file or JSON string
    @param path Path to configuration file or a JSON configuration string
    @return VSCP_ERROR_SUCCESS if all is OK, otherwise VSCP error code.
            VSCP_ERROR_PARSING if there is a parsing error.
  */
  int doLoadConfig(std::string &path);

  /*!
    @brief Save configuration to file
    @return VSCP_ERROR_SUCCESS if all is OK, otherwise VSCP error code.
  */
  int doSaveConfig(void);

  /*!
    @brief Start the driver worker thread
    @return VSCP_ERROR_SUCCESS if all is OK, otherwise VSCP error code.
  */
  int start(void);

  /*!
    @brief Stop the driver worker thread
    @return VSCP_ERROR_SUCCESS if all is OK, otherwise VSCP error code.
  */
  int stop(void);

  /*!
    @brief Restart the driver worker thread
    @return VSCP_ERROR_SUCCESS if all is OK, otherwise VSCP error code.
  */
  int restart(void);

  /*!
    @brief Add an event to the send queue (host --> driver --> device)

    Events written to the driver by the host application (for example the
    VSCP daemon) end up here. The worker thread picks them up and should
    deliver them to the device/service this driver interfaces.

    @param pEvent Pointer to the VSCP event. The driver takes over ownership
      of the event and will free it when it has been handled.
    @return VSCP_ERROR_SUCCESS on success, otherwise VSCP error code.
  */
  int addEvent2SendQueue(const vscpEvent *pEvent);

  /*!
    @brief Add an event to the receive queue (device --> driver --> host)

    Call this method when the device/service this driver interfaces has
    produced data that should be sent as a VSCP event to the host
    application.

    @param pEvent Pointer to the VSCP event. The driver takes over ownership
      of the event and will free it when it has been handled.
    @return VSCP_ERROR_SUCCESS on success, otherwise VSCP error code.
  */
  int addEvent2ReceiveQueue(const vscpEvent *pEvent);

  /*!
    @brief Add an event ex to the receive queue (device --> driver --> host)
    @param ex Reference to the VSCP event ex
    @return VSCP_ERROR_SUCCESS on success, otherwise VSCP error code.
  */
  int addEvent2ReceiveQueue(vscpEventEx &ex);

  /*!
    @brief Called by the worker thread when it starts
  */
  void workerStarted(void);

  /*!
    @brief Act on an event from the host (it has passed the rx-filter)
    @param pEvent The event
  */
  void handleHostEvent(const vscpEvent *pEvent);

  /*!
    @brief Periodic work, called by the worker thread between events
  */
  void poll(void);

  /*!
    @brief Read the display configuration
  */
  void readLcdConfig(void);

  /*!
    @brief Open and set up the display
  */
  bool openLcd(void);

  /*!
    @brief Does an event match?
  */
  static bool matches(const match_t &m, const vscpEvent *pEvent);

  /*!
    @brief Read a match from the configuration
  */
  static match_t readMatch(const json &j);

  /*!
    @brief Handle a CLASS1.DISPLAY event
    @param pdata Data from the index byte on
    @return true if the display changed
  */
  bool handleDisplay(uint16_t type, const uint8_t *pdata, uint16_t size);

  /*!
    @brief Update the variables an event is for
    @return true if a variable changed
  */
  bool updateVariables(const vscpEvent *pEvent);

  /*!
    @brief Do the actions an event is for
  */
  void runActions(const vscpEvent *pEvent);

  /*!
    @brief Expand a template ({name}, {name:format}, {name.unit}, {time}, ...)
    @param tmpl The template (UTF-8)
    @param pEvent Event for {value}, {data[n]} and so on, or NULL
    @return The text (UTF-8)
  */
  std::string expand(const std::string &tmpl, const vscpEvent *pEvent);

  /*!
    @brief Expand the display escapes (%%, %pNNN, %t, %d) of display text
    @param raw Text in LCD codes
    @return Text in LCD codes
  */
  std::string expandEscapes(const std::string &raw);

  /*!
    @brief Show a page
  */
  void showPage(size_t page);

  /*!
    @brief Show the display buffer
  */
  void showBuffer(void);

  /*!
    @brief Stop the pages for a while (something else is shown)
  */
  void holdPages(void);

public:
  /// Parsed Config file
  json m_j_config;

  // ------------------------------------------------------------------------

  // * * * Configuration

  /// Path to configuration file
  std::string m_path;

  /// True if config is remote writable
  bool m_bWriteEnable;

  /// Filters events we are not interested in
  vscpEventFilter m_rxfilter;

  /////////////////////////////////////////////////////////
  //                        LCD
  /////////////////////////////////////////////////////////

  std::string m_interface;            // i2c, gpio or simulate
  std::string m_i2cBus;               // auto or a bus
  int m_i2cAddress;                   // -1 = find it
  lcdI2cPins m_i2cPins;               // PCF8574 bits
  std::string m_gpioChip;             // GPIO chip
  lcdGpioPins m_gpioPins;             // GPIO lines
  std::string m_simFile;              // Screen file of a simulated display
  bool m_bBacklightActiveLow;         // Backlight on when low
  int m_rows;                         // Rows
  int m_columns;                      // Columns
  uint8_t m_zone;                     // Zone of the display
  uint8_t m_subzone;                  // Subzone of the display
  bool m_bBacklight;                  // Backlight at start
  lcdCursor m_cursor;                 // Cursor at start
  uint8_t m_backlightIndex;           // Index of the backlight in Set LED
  std::string m_startText;            // Text at start (UTF-8)
  bool m_bDisplayEvents;              // Act on CLASS1.DISPLAY events
  double m_pageHold;                  // Seconds pages wait after other output
  json m_j_customChars;               // Custom characters
  json m_j_variables;                 // Variables (configuration)
  json m_j_pages;                     // Pages (configuration)
  json m_j_actions;                   // Actions (configuration)

  CHd44780 m_lcd;                     // The display
  std::vector<variable_t> m_variables; // Variables
  std::vector<page_t> m_pages;        // Pages
  std::vector<action_t> m_actions;    // Actions
  size_t m_page;                      // Page shown
  timepoint_t m_pageEnd;              // When the page changes
  timepoint_t m_holdEnd;              // Pages wait until then
  bool m_bHeld;                       // Pages are waiting
  timepoint_t m_nextRefresh;          // The page is drawn again then
  bool m_bPageDirty;                  // Draw the page now
  std::string m_buffer;               // Display buffer (Write Display Buffer)
  bool m_bBufferShown;                // The buffer is on the display
  std::string m_text;                 // Show Text being received
  std::map<int, std::string> m_params; // Display buffer parameters (%pNNN)
  bool m_bBlink;                      // Backlight blinks
  bool m_bBlinkOn;                    // Blink phase
  uint32_t m_blinkOnMs;               // Blink on time
  uint32_t m_blinkOffMs;              // Blink off time
  timepoint_t m_blinkNext;            // Next blink change

  /////////////////////////////////////////////////////////
  //                      Logging
  /////////////////////////////////////////////////////////

  bool m_bEnableFileLog;                       // True to enable logging
  spdlog::level::level_enum m_fileLogLevel;    // log level
  std::string m_fileLogPattern;                // log file pattern
  std::string m_path_to_log_file;              // Path to logfile
  uint32_t m_max_log_size;                     // Max size for logfile before rotating occurs
  uint16_t m_max_log_files;                    // Max log files to keep
  bool m_bConsoleLogEnable;                    // True to enable logging to console
  spdlog::level::level_enum m_consoleLogLevel; // log level
  std::string m_consoleLogPattern;             // Console log pattern

  // ------------------------------------------------------------------------

  bool m_bQuit;  // Flag to indicate that the worker thread should quit
  bool m_bDebug; // Debug flag (gives extra debug output)
  cguid m_guid;  // Driver GUID

  sem_t m_semReceiveQueue; // Semaphore for receive queue
  pthread_mutex_t m_mutexReceiveQueue;   // Mutex for receive queue
  std::list<vscpEvent *> m_receiveQueue; // Receive queue

  sem_t m_semSendQueue; // Semaphore for send queue
  pthread_mutex_t m_mutexSendQueue;   // Mutex for send queue
  std::list<vscpEvent *> m_sendQueue; // Send queue

  pthread_t m_workerThread; // Worker thread for the driver

private:
  uint16_t m_maxQueueSize; // Max size of send/receive queues
};

#endif // !defined(VSCP_RPILCD_DRV_H__INCLUDED_)

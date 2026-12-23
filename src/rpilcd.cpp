// rpilcd.cpp:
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
//  The main driver class of the LCD driver. It shows CLASS1.DISPLAY events,
//  values from other events and pages of templates on an HD44780 LCD.
// ----------------------------------------------------------------------------


#include <fstream>
#include <algorithm>
#include <chrono>
#include <ctime>
#include <iostream>
#include <string>

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include <vscp.h>
#include <vscphelper.h>

#include "spdlog/async.h"
#include "spdlog/fmt/fmt.h"
#include "spdlog/sinks/rotating_file_sink.h"
#include "spdlog/sinks/stdout_color_sinks.h"

#include "rpilcd.h"

// Read an optional value from the configuration. A value of the wrong type or
// out of range is logged and the default is kept.
template<typename T>
static void
readConfigValue(const json &j, const char *name, T &value)
{
  if (!j.contains(name)) {
    return;
  }
  try {
    value = j[name].get<T>();
  }
  catch (const std::exception &ex) {
    spdlog::error("ReadConfig: Failed to read '{}' Error='{}'", name, ex.what());
  }
}

// Read a byte (0-255) from the configuration
static void
readConfigByte(const json &j, const char *name, uint8_t &value)
{
  int v = value;
  readConfigValue(j, name, v);
  if ((v < 0) || (v > 255)) {
    spdlog::error("ReadConfig: '{}' must be 0-255, is {}. {} is used.", name, v, value);
    return;
  }
  value = static_cast<uint8_t>(v);
}

// Read a port value (0-255) or -1 (leave the pins as they are)
static void
readConfigPortValue(const json &j, const char *name, int &value)
{
  int v = value;
  readConfigValue(j, name, v);
  if ((v < -1) || (v > 255)) {
    spdlog::error("ReadConfig: '{}' must be -1 or 0-255, is {}. {} is used.", name, v, value);
    return;
  }
  value = v;
}

// The driver's logger is the default spdlog logger of the library. When an
// instance is closed it is replaced by one without sinks, so a later
// instance in the same process (a driver restart, a failed open followed by
// a new one) can log and set up its own. spdlog::shutdown() is not used: it
// would destroy the thread pool another instance may still use.
static void
releaseLogger(void)
{
  spdlog::drop("logger");
  spdlog::drop("vscpl2drv-rpilcd-idle");
  spdlog::set_default_logger(std::make_shared<spdlog::logger>("vscpl2drv-rpilcd-idle"));
}

// Forward declaration of worker thread
void *
workerThread(void *pData);

////////////////////////////////////////////////////////////////////////////////
// Constructor
//

CLcdDrv::CLcdDrv(void)
{
  m_bQuit = false;


  vscp_clearVSCPFilter(&m_rxfilter); // Accept all events

  m_workerThread = 0;
  m_bDebug       = false;
  m_bWriteEnable = false;
  m_maxQueueSize = MAX_ITEMS_IN_QUEUE;

// Initialise semaphores
  sem_init(&m_semSendQueue, 0, 0);
  sem_init(&m_semReceiveQueue, 0, 0);

  // Initialise mutexes
  pthread_mutex_init(&m_mutexSendQueue, NULL);
  pthread_mutex_init(&m_mutexReceiveQueue, NULL);

  // Setting up logging defaults
  m_bConsoleLogEnable = true;
  m_consoleLogLevel   = spdlog::level::info;
  m_consoleLogPattern = "[vscpl2drv-rpilcd: %c] [%^%l%$] %v";

  m_bEnableFileLog = false;
  m_fileLogLevel   = spdlog::level::info;
  m_fileLogPattern = "[vscpl2drv-rpilcd: %c] [%^%l%$] %v";
  m_path_to_log_file = "/tmp/vscpl2drv-rpilcd.log";
  m_max_log_size  = 5242880; // 5 MB
  m_max_log_files = 7;

  // Init logging pool
  if (nullptr == spdlog::thread_pool()) {
    spdlog::init_thread_pool(8192, 1);
  }

  // Flush log every five seconds
  spdlog::flush_every(std::chrono::seconds(5));

  ////////////////////////////////////////////////////////
  //      Log files are configured in doLoadConfig      //
  ////////////////////////////////////////////////////////

  // LCD defaults
  m_interface           = "i2c";
  m_i2cBus              = "auto";
  m_i2cAddress          = -1;
  m_gpioChip            = "auto";
  m_bBacklightActiveLow = false;
  m_rows                = 2;
  m_columns             = 16;
  m_zone                = 0;
  m_subzone             = 0;
  m_bBacklight          = true;
  m_cursor              = lcdCursor::OFF;
  m_backlightIndex      = 0;
  m_bDisplayEvents      = true;
  m_pageHold            = 10;
  m_j_customChars       = json::array();
  m_j_variables         = json::array();
  m_j_pages             = json::array();
  m_j_actions           = json::array();
  m_page                = 0;
  m_bHeld               = false;
  m_bPageDirty          = false;
  m_bBufferShown        = false;
  m_bBlink              = false;
  m_bBlinkOn            = true;
  m_blinkOnMs           = 500;
  m_blinkOffMs          = 500;
}

////////////////////////////////////////////////////////////////////////////////
// Destructor
//

CLcdDrv::~CLcdDrv(void)
{
  close();

  sem_destroy(&m_semSendQueue);
  sem_destroy(&m_semReceiveQueue);

  pthread_mutex_destroy(&m_mutexSendQueue);
  pthread_mutex_destroy(&m_mutexReceiveQueue);

  // Clear send queue
  while (!m_sendQueue.empty()) {
    vscpEvent *pEvent = m_sendQueue.front();
    m_sendQueue.pop_front();
    vscp_deleteEvent_v2(&pEvent);
  }

  // Clear receive queue
  while (!m_receiveQueue.empty()) {
    vscpEvent *pEvent = m_receiveQueue.front();
    m_receiveQueue.pop_front();
    vscp_deleteEvent_v2(&pEvent);
  }

}

////////////////////////////////////////////////////////////////////////////////
// open
//

int
CLcdDrv::open(std::string &path, const uint8_t *pguid)
{
  int rv;

  // Must have a valid GUID
  if (NULL == pguid) {
    return VSCP_ERROR_PARAMETER;
  }

  // Set GUID
  m_guid.getFromArray(pguid);

  // Save path for config file
  m_path = path;

  // Read configuration file
  if (VSCP_ERROR_SUCCESS != (rv = doLoadConfig(path))) {
    spdlog::error("[vscpl2drv-rpilcd] Failed to load configuration file.");
    return rv;
  }

  // Open and set up the display
  if (!openLcd()) {
    m_lcd.close();
    releaseLogger();
    return VSCP_ERROR_INIT_FAIL;
  }

  // Start the worker thread
  if (VSCP_ERROR_SUCCESS != start()) {
    spdlog::critical("[vscpl2drv-rpilcd] Failed to start driver.");
    m_lcd.close();
    releaseLogger();
    return VSCP_ERROR_INIT_FAIL;
  }

  // Everything is OK
  m_bQuit = false;

  return VSCP_ERROR_SUCCESS;
}

////////////////////////////////////////////////////////////////////////////////
// close
//

int
CLcdDrv::close(void)
{
  // Do nothing if already terminated
  if (m_bQuit) {
    releaseLogger();
    return VSCP_ERROR_SUCCESS;
  }

  // Stop the worker thread
  stop();

  m_lcd.flush();
  m_lcd.close();

  releaseLogger();

  return VSCP_ERROR_SUCCESS;
}

///////////////////////////////////////////////////////////////////////////////
// doLoadConfig
//

int
CLcdDrv::doLoadConfig(std::string &path)
{
  // Take away possible whitespace
  vscp_trim(path);

  // If first character of path is "{" we expect path to be a JSON
  // configuration string for us to parse
  if ('{' == path.at(0)) {
    spdlog::info("Configuration appears to be a JSON string.");
    try {
      m_j_config = json::parse(path);
    }
    catch (json::parse_error) {
      spdlog::critical("Failed to parse JSON configuration.");
      return VSCP_ERROR_PARSING;
    }
    catch (std::exception &e) {
      spdlog::critical("Failed to parse configuration. Exception='{}'", e.what());
      return VSCP_ERROR_PARSING;
    }
    catch (...) {
      spdlog::critical("Failed to parse configuration due to unknown error.");
      return VSCP_ERROR_PARSING;
    }
  }
  // If path is a file read it
  else if (vscp_fileExists(path)) {
    spdlog::info("Configuration appears to be a file.");
    try {
      std::ifstream in(path, std::ifstream::in);
      in >> m_j_config;
    }
    catch (json::parse_error) {
      spdlog::critical("Failed to parse JSON configuration.");
      return VSCP_ERROR_PARSING;
    }
    catch (std::exception &e) {
      spdlog::critical("Failed to parse configuration. Exception='{}'", e.what());
      return VSCP_ERROR_PARSING;
    }
    catch (...) {
      spdlog::critical("Failed to parse configuration due to unknown error.");
      return VSCP_ERROR_PARSING;
    }
  }
  else {
    // Configuration file does not exist
    return VSCP_ERROR_PARAMETER;
  }

  // Enable extra debug output
  if (m_j_config.contains("debug")) {
    try {
      m_bDebug = m_j_config["debug"].get<bool>();
    }
    catch (const std::exception &ex) {
      spdlog::error("ReadConfig: Failed to read 'debug' Error='{0}'", ex.what());
    }
    catch (...) {
      spdlog::error("ReadConfig: Failed to read 'debug' due to unknown error.");
    }
  }
  else {
    spdlog::warn("ReadConfig: Failed to read 'debug' Defaults will be used.");
  }

  // write
  if (m_j_config.contains("write")) {
    try {
      m_bWriteEnable = m_j_config["write"].get<bool>();
    }
    catch (const std::exception &ex) {
      spdlog::error("ReadConfig: Failed to read 'write' Error='{0}'", ex.what());
    }
    catch (...) {
      spdlog::error("ReadConfig: Failed to read 'write' due to unknown error.");
    }
  }
  else {
    spdlog::warn("ReadConfig: Failed to read 'write' Defaults will be used.");
  }

  // Receive filter
  if (m_j_config.contains("rx-filter")) {
    try {
      std::string filter = m_j_config["rx-filter"].get<std::string>();
      if (!vscp_readFilterFromString(&m_rxfilter, filter.c_str())) {
        spdlog::error("ReadConfig: Failed to parse 'rx-filter' filter='{}'", filter);
      }
    }
    catch (const std::exception &ex) {
      spdlog::error("ReadConfig: Failed to read 'rx-filter' Error='{}'", ex.what());
    }
    catch (...) {
      spdlog::error("ReadConfig: Failed to read 'rx-filter' due to unknown error.");
    }
  }
  else {
    spdlog::warn("ReadConfig: Failed to read 'rx-filter' Defaults will be used.");
  }

  // Max queue size
  if (m_j_config.contains("max-queue-size")) {
    try {
      m_maxQueueSize = m_j_config["max-queue-size"].get<uint16_t>();
    }
    catch (const std::exception &ex) {
      spdlog::error("ReadConfig: Failed to read 'max-queue-size' Error='{}'", ex.what());
    }
    catch (...) {
      spdlog::error("ReadConfig: Failed to read 'max-queue-size' due to unknown error.");
    }
  }

  readLcdConfig();

  ///////////////////////////////////////////////////////////////////////////
  //                             Logging
  ///////////////////////////////////////////////////////////////////////////

  if (m_j_config.contains("logging") && m_j_config["logging"].is_object()) {

    json j = m_j_config["logging"];

    // Logging: file-enable-log
    if (j.contains("file-enable-log")) {
      try {
        m_bEnableFileLog = j["file-enable-log"].get<bool>();
      }
      catch (const std::exception &ex) {
        spdlog::error("ReadConfig: Failed to read 'file-enable-log' Error='{}'", ex.what());
      }
      catch (...) {
        spdlog::error("ReadConfig: Failed to read 'file-enable-log' due to unknown error.");
      }
    }

    // Logging: file-log-level
    if (j.contains("file-log-level")) {
      std::string str;
      try {
        str = j["file-log-level"].get<std::string>();
      }
      catch (const std::exception &ex) {
        spdlog::error("ReadConfig: Failed to read 'file-log-level' Error='{0}'", ex.what());
      }
      catch (...) {
        spdlog::error("ReadConfig: Failed to read 'file-log-level' due to unknown error.");
      }
      vscp_makeLower(str);
      if (std::string::npos != str.find("off")) {
        m_fileLogLevel = spdlog::level::off;
      }
      else if (std::string::npos != str.find("critical")) {
        m_fileLogLevel = spdlog::level::critical;
      }
      else if (std::string::npos != str.find("err")) {
        m_fileLogLevel = spdlog::level::err;
      }
      else if (std::string::npos != str.find("warn")) {
        m_fileLogLevel = spdlog::level::warn;
      }
      else if (std::string::npos != str.find("info")) {
        m_fileLogLevel = spdlog::level::info;
      }
      else if (std::string::npos != str.find("debug")) {
        m_fileLogLevel = spdlog::level::debug;
      }
      else if (std::string::npos != str.find("trace")) {
        m_fileLogLevel = spdlog::level::trace;
      }
      else {
        spdlog::error("ReadConfig: LOGGING 'file-log-level' has invalid value [{}]. Default value used.", str);
      }
    }

    // Logging: file-pattern
    if (j.contains("file-pattern")) {
      try {
        m_fileLogPattern = j["file-pattern"].get<std::string>();
      }
      catch (const std::exception &ex) {
        spdlog::error("ReadConfig: Failed to read 'file-pattern' Error='{}'", ex.what());
      }
      catch (...) {
        spdlog::error("ReadConfig: Failed to read 'file-pattern' due to unknown error.");
      }
    }

    // Logging: file-path
    if (j.contains("file-path")) {
      try {
        m_path_to_log_file = j["file-path"].get<std::string>();
      }
      catch (const std::exception &ex) {
        spdlog::error("ReadConfig: Failed to read 'file-path' Error='{}'", ex.what());
      }
      catch (...) {
        spdlog::error("ReadConfig: Failed to read 'file-path' due to unknown error.");
      }
    }

    // Logging: file-max-size
    if (j.contains("file-max-size")) {
      try {
        m_max_log_size = j["file-max-size"].get<uint32_t>();
      }
      catch (const std::exception &ex) {
        spdlog::error("ReadConfig: Failed to read 'file-max-size' Error='{}'", ex.what());
      }
      catch (...) {
        spdlog::error("ReadConfig: Failed to read 'file-max-size' due to unknown error.");
      }
    }

    // Logging: file-max-files
    if (j.contains("file-max-files")) {
      try {
        m_max_log_files = j["file-max-files"].get<uint16_t>();
      }
      catch (const std::exception &ex) {
        spdlog::error("ReadConfig: Failed to read 'file-max-files' Error='{}'", ex.what());
      }
      catch (...) {
        spdlog::error("ReadConfig: Failed to read 'file-max-files' due to unknown error.");
      }
    }

    // Logging: console-enable-log
    if (j.contains("console-enable-log")) {
      try {
        m_bConsoleLogEnable = j["console-enable-log"].get<bool>();
      }
      catch (const std::exception &ex) {
        spdlog::error("ReadConfig: Failed to read 'console-enable-log' Error='{}'", ex.what());
      }
      catch (...) {
        spdlog::error("ReadConfig: Failed to read 'console-enable-log' due to unknown error.");
      }
    }

    // Logging: console-log-level
    if (j.contains("console-log-level")) {
      std::string str;
      try {
        str = j["console-log-level"].get<std::string>();
      }
      catch (const std::exception &ex) {
        spdlog::error("ReadConfig: Failed to read 'console-log-level' Error='{0}'", ex.what());
      }
      catch (...) {
        spdlog::error("ReadConfig: Failed to read 'console-log-level' due to unknown error.");
      }
      vscp_makeLower(str);
      if (std::string::npos != str.find("off")) {
        m_consoleLogLevel = spdlog::level::off;
      }
      else if (std::string::npos != str.find("critical")) {
        m_consoleLogLevel = spdlog::level::critical;
      }
      else if (std::string::npos != str.find("err")) {
        m_consoleLogLevel = spdlog::level::err;
      }
      else if (std::string::npos != str.find("warn")) {
        m_consoleLogLevel = spdlog::level::warn;
      }
      else if (std::string::npos != str.find("info")) {
        m_consoleLogLevel = spdlog::level::info;
      }
      else if (std::string::npos != str.find("debug")) {
        m_consoleLogLevel = spdlog::level::debug;
      }
      else if (std::string::npos != str.find("trace")) {
        m_consoleLogLevel = spdlog::level::trace;
      }
      else {
        spdlog::error("ReadConfig: LOGGING 'console-log-level' has invalid value [{}]. Default value used.", str);
      }
    }

    // Logging: console-pattern
    if (j.contains("console-pattern")) {
      try {
        m_consoleLogPattern = j["console-pattern"].get<std::string>();
      }
      catch (const std::exception &ex) {
        spdlog::error("ReadConfig: Failed to read 'console-pattern' Error='{}'", ex.what());
      }
      catch (...) {
        spdlog::error("ReadConfig: Failed to read 'console-pattern' due to unknown error.");
      }
    }

  } // Logging
  else {
    spdlog::info("ReadConfig: No logging has been setup.");
  }

  ///////////////////////////////////////////////////////////////////////////
  //                          Setup logger
  ///////////////////////////////////////////////////////////////////////////

  // Console log
  auto console_sink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();

  if (m_bConsoleLogEnable) {
    console_sink->set_level(m_consoleLogLevel);
    console_sink->set_pattern(m_consoleLogPattern);
  }
  else {
    // If disabled set to off
    console_sink->set_level(spdlog::level::off);
  }

  std::vector<spdlog::sink_ptr> sinks{ console_sink };

  // The file log, if it is enabled. A log file that cannot be opened must not
  // stop the driver (spdlog throws): it then logs to the console only.
  std::string fileLogError;
  if (m_bEnableFileLog) {
    try {
      auto rotating_file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(m_path_to_log_file.c_str(), m_max_log_size, m_max_log_files);
      rotating_file_sink->set_level(m_fileLogLevel);
      rotating_file_sink->set_pattern(m_fileLogPattern);
      sinks.push_back(rotating_file_sink);
    }
    catch (const std::exception &ex) {
      fileLogError = ex.what();
    }
  }
  auto logger = std::make_shared<spdlog::async_logger>("logger",
                                                       sinks.begin(),
                                                       sinks.end(),
                                                       spdlog::thread_pool(),
                                                       spdlog::async_overflow_policy::block);
  // The sinks have the levels: the logger passes everything to them
  logger->set_level(spdlog::level::trace);
  spdlog::drop("logger"); // From an earlier configuration of this or another instance
  spdlog::register_logger(logger);
  spdlog::set_default_logger(logger);

  if (!fileLogError.empty()) {
    // Shown on the console even when the console log is off
    fprintf(stderr, "[vscpl2drv-rpilcd] No log file: %s\n", fileLogError.c_str());
    spdlog::error("No log file: {}", fileLogError);
  }

  spdlog::debug("Read configuration.");

  return VSCP_ERROR_SUCCESS;
}

///////////////////////////////////////////////////////////////////////////////
// doSaveConfig
//

int
CLcdDrv::doSaveConfig(void)
{
  // The driver has no settings that can be changed remotely
  return VSCP_ERROR_SUCCESS;
}

////////////////////////////////////////////////////////////////////////////////
// start
//

int
CLcdDrv::start(void)
{
  spdlog::debug("[vscpl2drv-rpilcd] Starting worker thread...");

  m_bQuit = false;

  if (pthread_create(&m_workerThread, NULL, workerThread, this)) {
    spdlog::error("[vscpl2drv-rpilcd] Unable to start the worker thread.");
    return VSCP_ERROR_ERROR;
  }

  return VSCP_ERROR_SUCCESS;
}

////////////////////////////////////////////////////////////////////////////////
// stop
//

int
CLcdDrv::stop(void)
{
  // Tell the thread it's time to quit
  m_bQuit = true;

  spdlog::debug("[vscpl2drv-rpilcd] Terminating worker thread.");

// Wait for thread to finish and clean up
  if (!m_workerThread) { // Check if thread was created
    // Not started
    return VSCP_ERROR_SUCCESS;
  }
  pthread_join(m_workerThread, NULL);
  m_workerThread = 0; // Reset thread ID

  spdlog::debug("[vscpl2drv-rpilcd] Terminated worker thread.");

  return VSCP_ERROR_SUCCESS;
}

///////////////////////////////////////////////////////////////////////////////
// restart
//

int
CLcdDrv::restart(void)
{
  if (VSCP_ERROR_SUCCESS != stop()) {
    spdlog::warn("[vscpl2drv-rpilcd] Failed to stop driver.");
  }

  if (VSCP_ERROR_SUCCESS != start()) {
    spdlog::warn("[vscpl2drv-rpilcd] Failed to start driver.");
  }

  return VSCP_ERROR_SUCCESS;
}

////////////////////////////////////////////////////////////////////
// addEvent2SendQueue
//
//  Add event to send queue (host --> driver --> device)
//

int
CLcdDrv::addEvent2SendQueue(const vscpEvent *pEvent)
{
  pthread_mutex_lock(&m_mutexSendQueue);
  if (m_maxQueueSize && (m_sendQueue.size() >= m_maxQueueSize)) {
    pthread_mutex_unlock(&m_mutexSendQueue);
    spdlog::warn("[vscpl2drv-rpilcd] Send queue full, dropping event.");
    return VSCP_ERROR_FIFO_FULL;
  }
  m_sendQueue.push_back((vscpEvent *) pEvent);
  sem_post(&m_semSendQueue);
  pthread_mutex_unlock(&m_mutexSendQueue);
  return VSCP_ERROR_SUCCESS;
}

//////////////////////////////////////////////////////////////////////
// addEvent2ReceiveQueue
//
//  Add event to receive queue (device --> driver --> host)
//

int
CLcdDrv::addEvent2ReceiveQueue(const vscpEvent *pEvent)
{
  pthread_mutex_lock(&m_mutexReceiveQueue);
  if (m_maxQueueSize && (m_receiveQueue.size() >= m_maxQueueSize)) {
    pthread_mutex_unlock(&m_mutexReceiveQueue);
    spdlog::warn("[vscpl2drv-rpilcd] Receive queue full, dropping event.");
    return VSCP_ERROR_FIFO_FULL;
  }
  m_receiveQueue.push_back((vscpEvent *) pEvent);
  pthread_mutex_unlock(&m_mutexReceiveQueue);
  sem_post(&m_semReceiveQueue);
  return VSCP_ERROR_SUCCESS;
}

//////////////////////////////////////////////////////////////////////
// addEvent2ReceiveQueue
//

int
CLcdDrv::addEvent2ReceiveQueue(vscpEventEx &ex)
{
  vscpEvent *pev = new vscpEvent();
  if (NULL == pev) {
    spdlog::error("[vscpl2drv-rpilcd] addEvent2ReceiveQueue - Unable to allocate event storage.");
    return VSCP_ERROR_MEMORY;
  }

  pev->pdata = NULL;

  if (!vscp_convertEventExToEvent(pev, &ex)) {
    spdlog::error("[vscpl2drv-rpilcd] Failed to convert event from ex to ev.");
    vscp_deleteEvent(pev);
    return VSCP_ERROR_ERROR;
  }

  // The rx-filter is for events from the host: the driver's own events
  // always go to the host
  if (VSCP_ERROR_SUCCESS != addEvent2ReceiveQueue(pev)) {
    vscp_deleteEvent(pev);
    return VSCP_ERROR_FIFO_FULL;
  }

  return VSCP_ERROR_SUCCESS;
}

///////////////////////////////////////////////////////////////////////////////
// Configuration helpers
//

// A number that may be a string ("0x27"), or -1 for "auto"
static int
readNumberOrAuto(const json &j, const char *name, int def)
{
  if (!j.contains(name)) {
    return def;
  }
  if (j[name].is_number_integer()) {
    return j[name].get<int>();
  }
  if (j[name].is_string()) {
    std::string s = j[name].get<std::string>();
    if ("auto" == s) {
      return -1;
    }
    return static_cast<int>(vscp_readStringValue(s));
  }
  spdlog::error("ReadConfig: '{}' must be a number or \"auto\". Default used.", name);
  return def;
}

///////////////////////////////////////////////////////////////////////////////
// readMatch
//

match_t
CLcdDrv::readMatch(const json &j)
{
  match_t m;
  m.vscp_class  = readNumberOrAuto(j, "class", -1);
  m.vscp_type   = readNumberOrAuto(j, "type", -1);
  m.sensorIndex = readNumberOrAuto(j, "sensor-index", -1);
  m.index       = readNumberOrAuto(j, "index", -1);
  m.zone        = readNumberOrAuto(j, "zone", -1);
  m.subzone     = readNumberOrAuto(j, "subzone", -1);
  return m;
}

///////////////////////////////////////////////////////////////////////////////
// matches
//

bool
CLcdDrv::matches(const match_t &m, const vscpEvent *pEvent)
{
  if ((m.vscp_class >= 0) && (m.vscp_class != pEvent->vscp_class)) {
    return false;
  }
  if ((m.vscp_type >= 0) && (m.vscp_type != pEvent->vscp_type)) {
    return false;
  }
  if (m.sensorIndex >= 0) {
    if (!vscp_isMeasurement(pEvent) || (vscp_getMeasurementSensorIndex(pEvent) != m.sensorIndex)) {
      return false;
    }
  }
  int off    = ((pEvent->vscp_class >= 512) && (pEvent->vscp_class < 1024)) ? 16 : 0;
  int crit[] = { m.index, m.zone, m.subzone };
  for (int i = 0; i < 3; i++) {
    if (crit[i] < 0) {
      continue;
    }
    if ((off + i >= pEvent->sizeData) ||
        ((255 != pEvent->pdata[off + i]) && (pEvent->pdata[off + i] != crit[i]))) {
      return false;
    }
  }
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// readLcdConfig
//

void
CLcdDrv::readLcdConfig(void)
{
  readConfigValue(m_j_config, "interface", m_interface);
  vscp_makeLower(m_interface);
  readConfigValue(m_j_config, "i2c-bus", m_i2cBus);
  if (m_j_config.contains("i2c-bus") && m_j_config["i2c-bus"].is_number_integer()) {
    m_i2cBus = std::to_string(m_j_config["i2c-bus"].get<int>());
  }
  m_i2cAddress = readNumberOrAuto(m_j_config, "i2c-address", -1);
  if (m_j_config.contains("i2c-pins") && m_j_config["i2c-pins"].is_object()) {
    const json &p     = m_j_config["i2c-pins"];
    m_i2cPins.rs        = p.value("rs", m_i2cPins.rs);
    m_i2cPins.rw        = p.value("rw", m_i2cPins.rw);
    m_i2cPins.e         = p.value("e", m_i2cPins.e);
    m_i2cPins.backlight = p.value("backlight", m_i2cPins.backlight);
    m_i2cPins.d4        = p.value("d4", m_i2cPins.d4);
    m_i2cPins.d5        = p.value("d5", m_i2cPins.d5);
    m_i2cPins.d6        = p.value("d6", m_i2cPins.d6);
    m_i2cPins.d7        = p.value("d7", m_i2cPins.d7);
  }
  readConfigValue(m_j_config, "gpio-chip", m_gpioChip);
  if (m_j_config.contains("gpio-pins") && m_j_config["gpio-pins"].is_object()) {
    const json &p       = m_j_config["gpio-pins"];
    m_gpioPins.rs        = p.value("rs", -1);
    m_gpioPins.e         = p.value("e", -1);
    m_gpioPins.d4        = p.value("d4", -1);
    m_gpioPins.d5        = p.value("d5", -1);
    m_gpioPins.d6        = p.value("d6", -1);
    m_gpioPins.d7        = p.value("d7", -1);
    m_gpioPins.backlight = p.value("backlight", -1);
  }
  readConfigValue(m_j_config, "simulate-file", m_simFile);
  readConfigValue(m_j_config, "backlight-active-low", m_bBacklightActiveLow);
  readConfigValue(m_j_config, "rows", m_rows);
  readConfigValue(m_j_config, "columns", m_columns);
  if ((m_rows < 1) || (m_rows > 4) || (m_columns < 8) || (m_columns > 40)) {
    spdlog::error("ReadConfig: 'rows' must be 1-4 and 'columns' 8-40. 2 x 16 used.");
    m_rows    = 2;
    m_columns = 16;
  }
  readConfigByte(m_j_config, "zone", m_zone);
  readConfigByte(m_j_config, "subzone", m_subzone);
  readConfigValue(m_j_config, "backlight", m_bBacklight);
  std::string cursor = "off";
  readConfigValue(m_j_config, "cursor", cursor);
  vscp_makeLower(cursor);
  m_cursor = ("line" == cursor) ? lcdCursor::LINE : ("block" == cursor) ? lcdCursor::BLOCK
                                                  : ("both" == cursor)  ? lcdCursor::BOTH
                                                                        : lcdCursor::OFF;
  readConfigByte(m_j_config, "backlight-index", m_backlightIndex);
  readConfigValue(m_j_config, "start-text", m_startText);
  readConfigValue(m_j_config, "display-events", m_bDisplayEvents);
  readConfigValue(m_j_config, "page-hold", m_pageHold);

  const char *lists[] = { "custom-chars", "variables", "pages", "actions" };
  json *pj[]          = { &m_j_customChars, &m_j_variables, &m_j_pages, &m_j_actions };
  for (int i = 0; i < 4; i++) {
    if (m_j_config.contains(lists[i])) {
      if (m_j_config[lists[i]].is_array()) {
        *pj[i] = m_j_config[lists[i]];
      }
      else {
        spdlog::error("ReadConfig: '{}' must be a list.", lists[i]);
      }
    }
  }
}

///////////////////////////////////////////////////////////////////////////////
// openLcd
//

bool
CLcdDrv::openLcd(void)
{
  std::string errmsg;
  bool rv = false;

  m_lcd.setBacklightActiveLow(m_bBacklightActiveLow);
  if ("i2c" == m_interface) {
    rv = m_lcd.openI2c(m_i2cBus, m_i2cAddress, m_i2cPins, errmsg);
  }
  else if ("gpio" == m_interface) {
    rv = m_lcd.openGpio(m_gpioChip, m_gpioPins, errmsg);
  }
  else if ("simulate" == m_interface) {
    rv = m_lcd.openSimulated(m_simFile, errmsg);
  }
  else {
    errmsg = "'interface' must be i2c, gpio or simulate, not '" + m_interface + "'";
  }
  if (!rv) {
    spdlog::critical("[vscpl2drv-rpilcd] {}", errmsg);
    return false;
  }

  m_lcd.setCursorType(m_cursor);
  m_lcd.init(m_rows, m_columns);
  m_lcd.setBacklight(m_bBacklight);
  m_lcd.setCursorType(m_cursor);
  spdlog::info("[vscpl2drv-rpilcd] {} x {} LCD on {}.", m_columns, m_rows, m_lcd.getDescription());

  // Custom characters
  for (const json &c : m_j_customChars) {
    if (!c.is_object() || !c.contains("rows") || !c["rows"].is_array() || (8 != c["rows"].size())) {
      spdlog::error("[vscpl2drv-rpilcd] A custom character needs 'code' and eight 'rows': {}", c.dump());
      continue;
    }
    uint8_t rows[8];
    for (int i = 0; i < 8; i++) {
      rows[i] = static_cast<uint8_t>(c["rows"][i].is_number_integer() ? c["rows"][i].get<int>()
                                                                        : vscp_readStringValue(c["rows"][i].get<std::string>()));
    }
    m_lcd.defineChar(c.value("code", 0), rows);
  }

  // Variables
  for (const json &j : m_j_variables) {
    if (!j.is_object() || !j.contains("name") || !j.value("enable", true)) {
      continue;
    }
    variable_t v;
    v.name     = j["name"].get<std::string>();
    v.match    = readMatch(j);
    v.kind     = j.value("value", std::string("measurement"));
    v.offset   = j.value("offset", 0);
    v.dataType = j.value("data-type", std::string("uint8"));
    v.bValid   = false;
    v.bNumber  = true;
    v.value    = 0;
    if (j.contains("initial")) {
      v.bValid = true;
      if (j["initial"].is_number()) {
        v.value = j["initial"].get<double>();
      }
      else if (j["initial"].is_string()) {
        v.bNumber = false;
        v.text    = j["initial"].get<std::string>();
      }
    }
    m_variables.push_back(v);
  }

  // Pages
  for (const json &j : m_j_pages) {
    if (!j.is_object() || !j.value("enable", true)) {
      continue;
    }
    page_t p;
    p.time = j.value("time", 5.0);
    if (j.contains("rows") && j["rows"].is_array()) {
      for (const json &r : j["rows"]) {
        p.rows.push_back(r.is_string() ? r.get<std::string>() : std::string());
      }
    }
    m_pages.push_back(p);
  }

  // Actions
  static const std::map<std::string, lcdAction> names = {
    { "clear", lcdAction::CLEAR },
    { "text", lcdAction::TEXT },
    { "backlight-on", lcdAction::BACKLIGHT_ON },
    { "backlight-off", lcdAction::BACKLIGHT_OFF },
    { "backlight-toggle", lcdAction::BACKLIGHT_TOGGLE },
    { "next-page", lcdAction::NEXT_PAGE },
    { "previous-page", lcdAction::PREVIOUS_PAGE },
    { "page", lcdAction::PAGE },
    { "display-on", lcdAction::DISPLAY_ON },
    { "display-off", lcdAction::DISPLAY_OFF },
  };
  for (const json &j : m_j_actions) {
    if (!j.is_object() || !j.value("enable", true)) {
      continue;
    }
    std::string name = j.value("action", std::string());
    vscp_makeLower(name);
    auto it = names.find(name);
    if (names.end() == it) {
      spdlog::error("[vscpl2drv-rpilcd] Action with unknown 'action' '{}': {}", name, j.dump());
      continue;
    }
    action_t a;
    a.match     = readMatch(j);
    a.action    = it->second;
    a.text      = j.value("text", std::string());
    a.row       = j.value("row", -1);
    a.column    = j.value("column", 0);
    a.param     = j.value("param", 0.0);
    a.bClearRow = j.value("clear-row", true);
    m_actions.push_back(a);
  }

  // Start text, then the pages
  auto now = std::chrono::steady_clock::now();
  m_page   = 0;
  m_holdEnd = now;
  if (!m_startText.empty()) {
    m_lcd.write(CHd44780::fromUtf8(m_startText));
    holdPages();
  }
  m_bHeld       = false;
  m_pageEnd     = now + std::chrono::milliseconds(m_pages.empty() ? 0 : static_cast<int64_t>(m_pages[0].time * 1000));
  m_nextRefresh = now;
  m_bPageDirty  = !m_pages.empty();
  m_lcd.flush();
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// holdPages
//

void
CLcdDrv::holdPages(void)
{
  if (!m_pages.empty()) {
    m_holdEnd    = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int64_t>(m_pageHold * 1000));
    m_bPageDirty = true; // Redraw when the hold ends
  }
  m_bBufferShown = false;
}

///////////////////////////////////////////////////////////////////////////////
// workerStarted
//

void
CLcdDrv::workerStarted(void)
{
}

// Format a number with an fmt format spec ("" = shortest form)
static std::string
formatNumber(double value, const std::string &spec)
{
  try {
    if (spec.empty()) {
      // Shortest form, but no long tails from float measurements
      std::string s = fmt::format("{:.6g}", value);
      return s;
    }
    return fmt::format(fmt::runtime("{:" + spec + "}"), value);
  }
  catch (...) {
    return "?";
  }
}

// Format a string with an fmt format spec
static std::string
formatText(const std::string &text, const std::string &spec)
{
  try {
    if (spec.empty()) {
      return text;
    }
    return fmt::format(fmt::runtime("{:" + spec + "}"), text);
  }
  catch (...) {
    return "?";
  }
}

// strftime of now
static std::string
formatTime(const std::string &spec)
{
  time_t t = time(NULL);
  struct tm tm;
  localtime_r(&t, &tm);
  char buf[128];
  if (0 == strftime(buf, sizeof(buf), spec.c_str(), &tm)) {
    return "";
  }
  return buf;
}

// Unit symbol (UTF-8) of a measurement event
static std::string
unitSymbol(const vscpEvent *pEvent)
{
  int unit = vscp_getMeasurementUnit(pEvent);
  if (unit < 0) {
    return "";
  }
  std::string name, ascii, utf8;
  if (VSCP_ERROR_SUCCESS != vscp_getMeasurementUnitInfo(pEvent->vscp_type, static_cast<uint8_t>(unit), name, ascii, utf8)) {
    return "";
  }
  return utf8;
}

// Big endian number from event data
static bool
readData(const vscpEvent *pEvent, int offset, const std::string &type, double &value)
{
  static const std::map<std::string, int> sizes = { { "uint8", 1 },  { "int8", 1 },  { "uint16", 2 }, { "int16", 2 },
                                                    { "uint32", 4 }, { "int32", 4 }, { "float", 4 },  { "double", 8 } };
  auto it = sizes.find(type);
  if ((sizes.end() == it) || (offset < 0) || (offset + it->second > pEvent->sizeData)) {
    return false;
  }
  uint64_t u = 0;
  for (int i = 0; i < it->second; i++) {
    u = (u << 8) | pEvent->pdata[offset + i];
  }
  if ("uint8" == type) {
    value = static_cast<uint8_t>(u);
  }
  else if ("int8" == type) {
    value = static_cast<int8_t>(u);
  }
  else if ("uint16" == type) {
    value = static_cast<uint16_t>(u);
  }
  else if ("int16" == type) {
    value = static_cast<int16_t>(u);
  }
  else if ("uint32" == type) {
    value = static_cast<uint32_t>(u);
  }
  else if ("int32" == type) {
    value = static_cast<int32_t>(u);
  }
  else if ("float" == type) {
    uint32_t u32 = static_cast<uint32_t>(u);
    float f;
    memcpy(&f, &u32, 4);
    value = f;
  }
  else {
    double d;
    memcpy(&d, &u, 8);
    value = d;
  }
  return true;
}

///////////////////////////////////////////////////////////////////////////////
// expand
//

std::string
CLcdDrv::expand(const std::string &tmpl, const vscpEvent *pEvent)
{
  std::string out;
  size_t i = 0;
  while (i < tmpl.length()) {
    char c = tmpl[i];
    if (('{' == c) && (i + 1 < tmpl.length()) && ('{' == tmpl[i + 1])) {
      out += '{';
      i += 2;
      continue;
    }
    if (('}' == c) && (i + 1 < tmpl.length()) && ('}' == tmpl[i + 1])) {
      out += '}';
      i += 2;
      continue;
    }
    if ('{' != c) {
      out += c;
      i++;
      continue;
    }
    size_t end = tmpl.find('}', i);
    if (std::string::npos == end) {
      out += tmpl.substr(i);
      break;
    }
    std::string field = tmpl.substr(i + 1, end - i - 1);
    i                 = end + 1;

    std::string name = field;
    std::string spec;
    size_t colon = field.find(':');
    if (std::string::npos != colon) {
      name = field.substr(0, colon);
      spec = field.substr(colon + 1);
    }

    // Built in
    if ("time" == name) {
      out += formatTime(spec.empty() ? "%H:%M" : spec);
      continue;
    }
    if ("date" == name) {
      out += formatTime(spec.empty() ? "%Y-%m-%d" : spec);
      continue;
    }

    // From the event
    if (NULL != pEvent) {
      int off = ((pEvent->vscp_class >= 512) && (pEvent->vscp_class < 1024)) ? 16 : 0;
      if ("value" == name) {
        double v = 0;
        out += (vscp_isMeasurement(pEvent) && vscp_getMeasurementAsDouble(&v, pEvent))
                 ? formatNumber(v, spec)
                 : "--";
        continue;
      }
      if ("unit" == name) {
        out += unitSymbol(pEvent);
        continue;
      }
      if (("class" == name) || ("type" == name)) {
        out += formatNumber(("class" == name) ? pEvent->vscp_class : pEvent->vscp_type, spec);
        continue;
      }
      if (("index" == name) || ("zone" == name) || ("subzone" == name)) {
        int pos = off + (("index" == name) ? 0 : ("zone" == name) ? 1 : 2);
        out += (pos < pEvent->sizeData) ? formatNumber(pEvent->pdata[pos], spec) : "--";
        continue;
      }
      if (0 == name.rfind("data[", 0)) {
        int pos = atoi(name.c_str() + 5);
        out += ((pos >= 0) && (pos < pEvent->sizeData)) ? formatNumber(pEvent->pdata[pos], spec) : "--";
        continue;
      }
      if (0 == name.rfind("text[", 0)) {
        int pos = atoi(name.c_str() + 5);
        std::string s;
        for (int k = pos; (k >= 0) && (k < pEvent->sizeData) && pEvent->pdata[k]; k++) {
          s += static_cast<char>(pEvent->pdata[k]);
        }
        out += formatText(s, spec);
        continue;
      }
    }

    // Variables: {name}, {name:spec}, {name.unit}
    bool bUnit = false;
    if ((name.length() > 5) && (".unit" == name.substr(name.length() - 5))) {
      bUnit = true;
      name  = name.substr(0, name.length() - 5);
    }
    bool bFound = false;
    for (const variable_t &v : m_variables) {
      if (v.name != name) {
        continue;
      }
      bFound = true;
      if (bUnit) {
        out += v.unit;
      }
      else if (!v.bValid) {
        out += "--";
      }
      else {
        out += v.bNumber ? formatNumber(v.value, spec) : formatText(v.text, spec);
      }
      break;
    }
    if (!bFound) {
      out += "{" + field + "}";
    }
  }
  return out;
}

///////////////////////////////////////////////////////////////////////////////
// expandEscapes
//

std::string
CLcdDrv::expandEscapes(const std::string &raw)
{
  std::string out;
  for (size_t i = 0; i < raw.length(); i++) {
    if (('%' != raw[i]) || (i + 1 >= raw.length())) {
      out += raw[i];
      continue;
    }
    char e = raw[i + 1];
    if ('%' == e) {
      out += '%';
      i++;
    }
    else if ('t' == e) {
      out += formatTime("%H:%M:%S");
      i++;
    }
    else if ('d' == e) {
      out += formatTime("%Y-%m-%d");
      i++;
    }
    else if (('p' == e) && (i + 4 < raw.length()) && isdigit(raw[i + 2]) && isdigit(raw[i + 3]) &&
             isdigit(raw[i + 4])) {
      int id  = atoi(raw.substr(i + 2, 3).c_str());
      auto it = m_params.find(id);
      out += CHd44780::fromUtf8((m_params.end() == it) ? std::string("--") : it->second);
      i += 4;
    }
    else {
      out += raw[i];
    }
  }
  return out;
}

///////////////////////////////////////////////////////////////////////////////
// showBuffer
//

void
CLcdDrv::showBuffer(void)
{
  m_lcd.clear();
  m_lcd.write(expandEscapes(m_buffer));
  m_bBufferShown = true;
}

///////////////////////////////////////////////////////////////////////////////
// showPage
//

void
CLcdDrv::showPage(size_t page)
{
  if (page >= m_pages.size()) {
    return;
  }
  const page_t &p = m_pages[page];
  for (int r = 0; r < m_rows; r++) {
    std::string text = (r < (int) p.rows.size()) ? CHd44780::fromUtf8(expand(p.rows[r], NULL)) : std::string();
    text.resize(m_columns, ' ');
    m_lcd.writeAt(r, 0, text);
  }
}

///////////////////////////////////////////////////////////////////////////////
// handleDisplay
//

bool
CLcdDrv::handleDisplay(uint16_t type, const uint8_t *pdata, uint16_t size)
{
  // Zone and subzone (bytes 1 and 2; Set Display Buffer Parameter has none)
  if (VSCP_TYPE_DISPLAY_SET_DISPLAY_BUFFER_PARAM != type) {
    if ((size >= 2) && (255 != pdata[1]) && (pdata[1] != m_zone)) {
      return false;
    }
    if ((size >= 3) && (255 != pdata[2]) && (pdata[2] != m_subzone)) {
      return false;
    }
  }

  // Characters in bytes 3-, up to a zero
  std::string chars;
  for (int i = 3; (i < size) && pdata[i]; i++) {
    chars += static_cast<char>(pdata[i]);
  }

  switch (type) {

    case VSCP_TYPE_DISPLAY_CLEAR_DISPLAY:
      m_lcd.clear();
      holdPages();
      return true;

    case VSCP_TYPE_DISPLAY_POSITION_CURSOR:
      if (size >= 5) {
        m_lcd.setCursorPos(pdata[3], pdata[4]);
      }
      return true;

    case VSCP_TYPE_DISPLAY_WRITE_DISPLAY:
      m_lcd.write(chars);
      holdPages();
      return true;

    case VSCP_TYPE_DISPLAY_WRITE_DISPLAY_BUFFER:
      if ((size >= 1) && (0 == pdata[0])) {
        m_buffer.clear();
      }
      m_buffer += chars;
      return false;

    case VSCP_TYPE_DISPLAY_SHOW_DISPLAY_BUFFER:
      holdPages();
      showBuffer();
      return true;

    case VSCP_TYPE_DISPLAY_SET_DISPLAY_BUFFER_PARAM: {
      // Byte 0 parameter index, byte 1 data coding, bytes 2- the value:
      // decoded as the data of a CLASS1.MEASUREMENT event
      if (size < 3) {
        return false;
      }
      vscpEvent ev;
      memset(&ev, 0, sizeof(ev));
      ev.vscp_class = VSCP_CLASS1_MEASUREMENT;
      ev.vscp_type  = VSCP_TYPE_MEASUREMENT_GENERAL;
      ev.sizeData   = size - 1;
      ev.pdata      = const_cast<uint8_t *>(pdata + 1);
      std::string value;
      double d = 0;
      if (vscp_getMeasurementAsDouble(&d, &ev)) {
        value = formatNumber(d, "");
      }
      else if (!vscp_getMeasurementAsString(value, &ev)) {
        value = "?";
      }
      m_params[pdata[0]] = value;
      if (m_bBufferShown) {
        showBuffer();
        return true;
      }
      return false;
    }

    case VSCP_TYPE_DISPLAY_SHOW_TEXT:
      if ((size >= 1) && (0 == pdata[0])) {
        m_text.clear();
      }
      m_text += chars;
      // A short (or empty) event ends the text
      if (size < 8) {
        holdPages();
        m_lcd.write(expandEscapes(m_text));
        m_text.clear();
        return true;
      }
      return false;

    case VSCP_TYPE_DISPLAY_SET_LED:
      if ((size < 4) || (pdata[0] != m_backlightIndex)) {
        return false;
      }
      m_bBlink = (2 == pdata[3]);
      if (m_bBlink) {
        m_blinkOnMs  = (size >= 6) ? ((pdata[4] << 8) | pdata[5]) : 500;
        m_blinkOffMs = (size >= 8) ? ((pdata[6] << 8) | pdata[7]) : 500;
        if (0 == m_blinkOnMs) {
          m_blinkOnMs = 500;
        }
        if (0 == m_blinkOffMs) {
          m_blinkOffMs = 500;
        }
        m_bBlinkOn  = true;
        m_blinkNext = std::chrono::steady_clock::now() + std::chrono::milliseconds(m_blinkOnMs);
        m_lcd.setBacklight(true);
      }
      else {
        m_lcd.setBacklight(1 == pdata[3]);
      }
      return true;
  }

  return false;
}

///////////////////////////////////////////////////////////////////////////////
// updateVariables
//

bool
CLcdDrv::updateVariables(const vscpEvent *pEvent)
{
  bool bChanged = false;
  for (variable_t &v : m_variables) {
    if (!matches(v.match, pEvent)) {
      continue;
    }
    if ("measurement" == v.kind) {
      double d = 0;
      if (!vscp_isMeasurement(pEvent) || !vscp_getMeasurementAsDouble(&d, pEvent)) {
        continue;
      }
      v.value   = d;
      v.bNumber = true;
      v.unit    = unitSymbol(pEvent);
    }
    else if ("data" == v.kind) {
      double d = 0;
      if (!readData(pEvent, v.offset, v.dataType, d)) {
        continue;
      }
      v.value   = d;
      v.bNumber = true;
    }
    else if ("text" == v.kind) {
      std::string s;
      for (int k = v.offset; (k >= 0) && (k < pEvent->sizeData) && pEvent->pdata[k]; k++) {
        s += static_cast<char>(pEvent->pdata[k]);
      }
      v.text    = s;
      v.bNumber = false;
    }
    else {
      continue;
    }
    v.bValid = true;
    bChanged = true;
    if (m_bDebug) {
      spdlog::debug("[vscpl2drv-rpilcd] Variable '{}' = {}", v.name, v.bNumber ? std::to_string(v.value) : v.text);
    }
  }
  return bChanged;
}

///////////////////////////////////////////////////////////////////////////////
// runActions
//

void
CLcdDrv::runActions(const vscpEvent *pEvent)
{
  for (const action_t &a : m_actions) {
    if (!matches(a.match, pEvent)) {
      continue;
    }
    switch (a.action) {
      case lcdAction::CLEAR:
        m_lcd.clear();
        holdPages();
        break;
      case lcdAction::TEXT: {
        std::string text = CHd44780::fromUtf8(expand(a.text, pEvent));
        if (a.row >= 0) {
          if (a.bClearRow && (a.column + (int) text.length() < m_columns)) {
            text.resize(m_columns - a.column, ' ');
          }
          m_lcd.writeAt(a.row, a.column, text);
        }
        else {
          m_lcd.write(text);
        }
        holdPages();
        break;
      }
      case lcdAction::BACKLIGHT_ON:
      case lcdAction::BACKLIGHT_OFF:
      case lcdAction::BACKLIGHT_TOGGLE:
        m_bBlink = false;
        m_lcd.setBacklight((lcdAction::BACKLIGHT_ON == a.action)    ? true
                           : (lcdAction::BACKLIGHT_OFF == a.action) ? false
                                                                    : !m_lcd.getBacklight());
        break;
      case lcdAction::DISPLAY_ON:
      case lcdAction::DISPLAY_OFF:
        m_lcd.setDisplayOn(lcdAction::DISPLAY_ON == a.action);
        break;
      case lcdAction::NEXT_PAGE:
      case lcdAction::PREVIOUS_PAGE:
      case lcdAction::PAGE:
        if (!m_pages.empty()) {
          if (lcdAction::NEXT_PAGE == a.action) {
            m_page = (m_page + 1) % m_pages.size();
          }
          else if (lcdAction::PREVIOUS_PAGE == a.action) {
            m_page = (m_page + m_pages.size() - 1) % m_pages.size();
          }
          else {
            m_page = static_cast<size_t>(a.param) % m_pages.size();
          }
          auto now     = std::chrono::steady_clock::now();
          m_holdEnd    = now;
          m_pageEnd    = now + std::chrono::milliseconds(static_cast<int64_t>(m_pages[m_page].time * 1000));
          m_bPageDirty = true;
        }
        break;
    }
  }
}

///////////////////////////////////////////////////////////////////////////////
// handleHostEvent
//

void
CLcdDrv::handleHostEvent(const vscpEvent *pEvent)
{
  if (m_bDisplayEvents && (NULL != pEvent->pdata || 0 == pEvent->sizeData)) {
    if (VSCP_CLASS1_DISPLAY == pEvent->vscp_class) {
      handleDisplay(pEvent->vscp_type, pEvent->pdata, pEvent->sizeData);
    }
    else if ((VSCP_CLASS2_LEVEL1_DISPLAY == pEvent->vscp_class) && (pEvent->sizeData >= 16) &&
             (0 == memcmp(pEvent->pdata, m_guid.getGUID(), 16))) {
      handleDisplay(pEvent->vscp_type, pEvent->pdata + 16, pEvent->sizeData - 16);
    }
  }

  if (updateVariables(pEvent)) {
    m_bPageDirty = true;
  }

  runActions(pEvent);
}

///////////////////////////////////////////////////////////////////////////////
// poll
//
// Turns the pages, draws them again every second (time, variables) and
// blinks the backlight
//

void
CLcdDrv::poll(void)
{
  auto now = std::chrono::steady_clock::now();

  if (m_bBlink && (now >= m_blinkNext)) {
    m_bBlinkOn = !m_bBlinkOn;
    m_lcd.setBacklight(m_bBlinkOn);
    m_blinkNext = now + std::chrono::milliseconds(m_bBlinkOn ? m_blinkOnMs : m_blinkOffMs);
  }

  if (!m_pages.empty()) {
    if (now < m_holdEnd) {
      // Something else is shown
      m_bHeld = true;
    }
    else {
      if (m_bHeld) {
        // The hold is over: the current page again, for its full time
        m_bHeld      = false;
        m_pageEnd    = now + std::chrono::milliseconds(static_cast<int64_t>(m_pages[m_page].time * 1000));
        m_bPageDirty = true;
      }
      else if ((now >= m_pageEnd) && (m_pages.size() > 1)) {
        m_page       = (m_page + 1) % m_pages.size();
        m_pageEnd    = now + std::chrono::milliseconds(static_cast<int64_t>(m_pages[m_page].time * 1000));
        m_bPageDirty = true;
      }
      if (m_bPageDirty || (now >= m_nextRefresh)) {
        showPage(m_page);
        m_bPageDirty  = false;
        m_nextRefresh = now + std::chrono::seconds(1);
      }
    }
  }

  m_lcd.flush();
}

///////////////////////////////////////////////////////////////////////////////
//                           Worker thread
///////////////////////////////////////////////////////////////////////////////

//
// The worker thread takes the events from the host (display events,
// variables and actions) and turns the pages and blinks the backlight
// (poll). All display output happens in this thread.
//

void *
workerThread(void *pData)
{
  CLcdDrv *pDrv = (CLcdDrv *) pData;
  if (NULL == pDrv) {
    spdlog::error("[vscpl2drv-rpilcd] workerThread: Invalid CLcdDrv pointer.");
    return NULL;
  }

  spdlog::info("[vscpl2drv-rpilcd] Worker thread started.");

  pDrv->workerStarted();

  while (!pDrv->m_bQuit) {

    //--------------------------------------------------------------------
    // Wait (max 100 ms) for an event from the host to send to the device
    //--------------------------------------------------------------------

    bool bEventAvailable = false;

    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) == -1) {
      continue;
    }
    ts.tv_nsec += 50 * 1000000L; // 50 ms
    if (ts.tv_nsec >= 1000000000) {
      ts.tv_sec++;
      ts.tv_nsec -= 1000000000;
    }
    if (sem_timedwait(&pDrv->m_semSendQueue, &ts) == 0) {
      bEventAvailable = true;
    }

    if (bEventAvailable && !pDrv->m_bQuit) {

      // Get the event from the send queue
      vscpEvent *pEvent = NULL;
      pthread_mutex_lock(&pDrv->m_mutexSendQueue);
      if (!pDrv->m_sendQueue.empty()) {
        pEvent = pDrv->m_sendQueue.front();
        pDrv->m_sendQueue.pop_front();
      }
      pthread_mutex_unlock(&pDrv->m_mutexSendQueue);

      if (NULL == pEvent) {
        continue;
      }

      if (pDrv->m_bDebug) {
        std::string str;
        vscp_convertEventToString(str, pEvent);
        spdlog::debug("[vscpl2drv-rpilcd] Event from host: {}", str);
      }

      if (vscp_doLevel2Filter(pEvent, &pDrv->m_rxfilter)) {
        pDrv->handleHostEvent(pEvent);
      }
      vscp_deleteEvent_v2(&pEvent);
    }

    // Periodic work (readings, timers, polling)
    pDrv->poll();
  }

  spdlog::info("[vscpl2drv-rpilcd] Worker thread terminated.");

  return NULL;
}

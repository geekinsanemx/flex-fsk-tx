/*
 * FLEX Paging Message Transmitter - ESP32 FSK Transceiver
 * Logging Module - Serial/SPIFFS log ring buffer, syslog forwarding
 */

#ifndef LOGGING_H
#define LOGGING_H

#include <Arduino.h>
#include <functional>

// =============================================================================
// SYSLOG
// =============================================================================
uint8_t detectSeverity(const String& message);
String formatSyslogMessage(const String& message, uint8_t severity);
void sendSyslog(const String& message);

// =============================================================================
// LOGGING
// =============================================================================
void logMessage(const char* message);
void logMessage(const String& message);
void logMessagef(const char* format, ...);

// =============================================================================
// SPIFFS LOG FILE
// =============================================================================
void flush_log_buffer_to_spiffs();
void flush_log_buffer_if_due();
void append_to_log_file(const char* message);
bool log_file_exists();
bool delete_log_files();
bool stream_log(int max_lines, const std::function<bool(const char*, size_t)>& write);
String read_log_tail(int max_lines);

#endif // LOGGING_H

#include "../core/logging.h"

#include <SPIFFS.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <stdarg.h>

#include "../core/config.h"
#include "../core/hardware.h"
#include "../core/storage.h"
#include "../core/tx_lock.h"
#include "../network/wifi.h"
#include "../network/ntp_time.h"

static char     log_buffer[LOG_BUFFER_SIZE];
static size_t   log_buffer_len    = 0;
static uint32_t log_last_flush_ms = 0;
static uint32_t log_lines_dropped = 0;
static volatile bool log_streaming = false;

// =============================================================================
// SYSLOG
// =============================================================================
uint8_t detectSeverity(const String& message) {
    if (message.startsWith("ERROR:") || message.startsWith("FATAL:")) return 3;
    if (message.startsWith("WARN:") || message.startsWith("WARNING:")) return 4;
    if (message.startsWith("SYSTEM:") || message.startsWith("CRITICAL:")) return 2;
    if (message.startsWith("IMAP:") || message.startsWith("MQTT:")) return 5;
    if (message.startsWith("DEBUG:")) return 7;
    return 6;
}

String formatSyslogMessage(const String& message, uint8_t severity) {
    uint8_t priority = (16 * 8) + severity;

    time_t now = time(nullptr);
    struct tm timeinfo;
    localtime_r(&now, &timeinfo);
    char timestamp[16];
    strftime(timestamp, sizeof(timestamp), "%b %d %H:%M:%S", &timeinfo);

    String hostname = String(settings.banner_message);
    if (hostname.length() == 0) hostname = "FLEX";

    return "<" + String(priority) + ">" + String(timestamp) + " " + hostname + " " + mac_suffix + ": " + message;
}

void sendSyslog(const String& message) {
    if (!settings.rsyslog_enabled) return;
    if (strlen(settings.rsyslog_server) == 0) return;
    if (!wifi_connected) return;

    uint8_t severity = detectSeverity(message);
    if (severity > settings.rsyslog_min_severity) return;

    String syslogMsg = formatSyslogMessage(message, severity);

    if (settings.rsyslog_use_tcp) {
        WiFiClient client;
        if (client.connect(settings.rsyslog_server, settings.rsyslog_port)) {
            client.print(syslogMsg);
            client.stop();
        }
    } else {
        WiFiUDP udp;
        udp.beginPacket(settings.rsyslog_server, settings.rsyslog_port);
        udp.print(syslogMsg);
        udp.endPacket();
    }
}

// =============================================================================
// LOG RING BUFFER
// =============================================================================
static size_t count_lines(const char* start, size_t len) {
    size_t lines = 0;
    for (size_t i = 0; i < len; i++) {
        if (start[i] == '\n') lines++;
    }
    return lines;
}

// Caller must hold log_guard. Returns true when a SPIFFS flush is due.
static bool buffer_log_line(const char* message) {
    char logLine[256];

    if (!system_time_initialized) {
        unsigned long uptime_seconds = millis() / 1000;
        unsigned long hours = (uptime_seconds / 3600) % 24;
        unsigned long minutes = (uptime_seconds / 60) % 60;
        unsigned long seconds = uptime_seconds % 60;
        snprintf(logLine, sizeof(logLine), "0000-00-00 %02lu:%02lu:%02lu %s\n",
                 hours, minutes, seconds, message);
    } else {
        time_t now = getLocalTimestamp();
        struct tm timeinfo;
        localtime_r(&now, &timeinfo);
        snprintf(logLine, sizeof(logLine), "%04d-%02d-%02d %02d:%02d:%02d %s\n",
                 timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
                 timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec, message);
    }

    size_t lineLen = strlen(logLine);
    if (lineLen == 0 || lineLen >= LOG_BUFFER_SIZE) {
        log_lines_dropped++;
        return false;
    }

    if (log_buffer_len + lineLen >= LOG_BUFFER_SIZE) {
        size_t drop = (log_buffer_len + lineLen) - LOG_BUFFER_SIZE + 1;
        while (drop < log_buffer_len && log_buffer[drop - 1] != '\n') drop++;

        if (drop >= log_buffer_len) {
            log_lines_dropped += count_lines(log_buffer, log_buffer_len);
            log_buffer_len = 0;
        } else {
            log_lines_dropped += count_lines(log_buffer, drop);
            memmove(log_buffer, log_buffer + drop, log_buffer_len - drop);
            log_buffer_len -= drop;
        }
    }

    memcpy(log_buffer + log_buffer_len, logLine, lineLen);
    log_buffer_len += lineLen;

    return log_buffer_len >= LOG_FLUSH_THRESHOLD;
}

// =============================================================================
// LOGGING
// =============================================================================
void logMessage(const char* message) {
    bool flush_due = false;

    if (log_guard_take(LOG_GUARD_TIMEOUT_MS)) {
        Serial.println(message);
        flush_due = buffer_log_line(message);
        log_guard_give();
    }

    if (flush_due) {
        flush_log_buffer_to_spiffs();
    }

    sendSyslog(String(message));
}

void logMessage(const String& message) {
    logMessage(message.c_str());
}

void logMessagef(const char* format, ...) {
    va_list args;
    va_start(args, format);

    char buffer[200];
    vsnprintf(buffer, sizeof(buffer), format, args);
    buffer[sizeof(buffer) - 1] = '\0';

    va_end(args);

    logMessage(buffer);
}

// =============================================================================
// SPIFFS LOG FILE
// =============================================================================
static void rotate_log_file() {
    unsigned long start = millis();
    SPIFFS.remove(LOG_OLD_FILE);
    SPIFFS.rename(LOG_FILE, LOG_OLD_FILE);
    Serial.printf("LOG: File rotated in %lu ms\n", millis() - start);
}

void flush_log_buffer_to_spiffs() {
    if (log_buffer_len == 0) return;

    if (!flash_guard_try()) return;

    if (!log_guard_take(LOG_GUARD_TIMEOUT_MS)) {
        flash_guard_give();
        return;
    }

    if (log_buffer_len > 0) {
        File file = SPIFFS.open(LOG_FILE, "a");
        if (file) {
            file.write((const uint8_t*)log_buffer, log_buffer_len);
            size_t file_size = file.size();
            file.close();
            if (!log_streaming && file_size >= min((size_t)MAX_LOG_FILE_SIZE, SPIFFS.totalBytes() / 4)) {
                rotate_log_file();
            }
        }

        log_buffer_len = 0;
    }

    log_last_flush_ms = millis();

    uint32_t dropped  = log_lines_dropped;
    log_lines_dropped = 0;

    log_guard_give();
    flash_guard_give();

    if (dropped > 0) {
        logMessagef("LOG: %lu line(s) dropped while the RF transmission guard was held",
                    (unsigned long)dropped);
    }
}

void flush_log_buffer_if_due() {
    if (log_buffer_len > 0 && (millis() - log_last_flush_ms) >= LOG_FLUSH_INTERVAL_MS) {
        flush_log_buffer_to_spiffs();
    }
}

void append_to_log_file(const char* message) {
    bool flush_due = false;

    if (log_guard_take(LOG_GUARD_TIMEOUT_MS)) {
        flush_due = buffer_log_line(message);
        log_guard_give();
    }

    if (flush_due) {
        flush_log_buffer_to_spiffs();
    }
}

bool log_file_exists() {
    return SPIFFS.exists(LOG_FILE) || SPIFFS.exists(LOG_OLD_FILE);
}

bool delete_log_files() {
    SPIFFS.remove(LOG_FILE);
    SPIFFS.remove(LOG_OLD_FILE);
    return !log_file_exists();
}

static size_t find_log_tail(const char* path, int* lines_left) {
    if (!flash_guard_take(FLASH_GUARD_TIMEOUT_MS)) return 0;

    File file = SPIFFS.open(path, "r");
    size_t position = file ? file.size() : 0;
    uint8_t block[256];

    while (position > 0 && *lines_left >= 0) {
        size_t length = min(position, sizeof(block));
        file.seek(position - length);
        file.read(block, length);
        while (length > 0) {
            if (block[length - 1] == '\n' && --*lines_left < 0) {
                break;
            }
            length--;
            position--;
        }
    }

    if (file) file.close();
    flash_guard_give();
    return position;
}

static bool stream_log_file(const char* path, size_t position, const std::function<bool(const char*, size_t)>& write) {
    File file;
    size_t remaining = 0;
    char block[1024];

    while (true) {
        if (!flash_guard_take(FLASH_GUARD_TIMEOUT_MS)) return false;
        if (!file) {
            file = SPIFFS.open(path, "r");
            if (file) {
                remaining = file.size() - position;
                file.seek(position);
            }
        }
        size_t length = file ? file.readBytes(block, min(remaining, sizeof(block))) : 0;
        remaining -= length;
        if (length == 0 && file) file.close();
        flash_guard_give();

        if (length == 0) return true;
        if (!write(block, length)) return false;
        feed_watchdog();
        delay(1);
    }
}

bool stream_log(int max_lines, const std::function<bool(const char*, size_t)>& write) {
    log_streaming = true;
    size_t position = 0;
    size_t old_position = 0;
    bool include_old = true;

    if (max_lines > 0) {
        int lines_left = max_lines;
        position = find_log_tail(LOG_FILE, &lines_left);
        include_old = position == 0 && lines_left > 0;
        if (include_old) {
            old_position = find_log_tail(LOG_OLD_FILE, &lines_left);
        }
    }

    bool complete = (!include_old || stream_log_file(LOG_OLD_FILE, old_position, write)) &&
                    stream_log_file(LOG_FILE, position, write);
    log_streaming = false;
    return complete;
}

String read_log_tail(int max_lines) {
    String content;
    stream_log(max_lines, [&content](const char* data, size_t length) { return content.concat(data, length); });
    return content;
}

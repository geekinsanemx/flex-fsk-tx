# Changelog

All notable changes to this firmware are recorded here. This file mirrors the
changelog embedded in [`version.h`](version.h), which remains the single
source of truth for `FIRMWARE_VERSION`.

## v3.8.87
IMAP reboot loop:
- **Out of memory during the unread search**: the scheduled IMAP check and the IMAP Test passed a data callback to ReadyMail's `search()`. In ReadyMail 0.4.2 that makes the library send `FETCH FULL` for every result and keep each message's headers and parts in memory. With several unread messages the allocation failed (`std::bad_alloc`, `abort()`) while the IMAP and MQTT TLS sessions were open, and because the messages stayed unread the device rebooted on every check. Both now search without a callback and take the message numbers from `searchResult()`; envelopes are still fetched one message at a time while processing.

## v3.8.86
GSM data connection retries:
- **No more retry flood**: when the modem registered on the network but the data session (GPRS) failed, the connection check retried on every loop iteration with no delay, so the log filled with hundreds of "GPRS connection failed" lines per second, and the 3-attempt limit only applied to multi-mode modems (SIM800L retried forever). Attempts now back off from 10 s up to 5 minutes, failures no longer reset the connection timeout, and every module gives up after the timeout expires three times; in AUTO mode the device then falls back to WiFi when available.
- **Diagnostics**: each failure logs voice and packet registration (`CREG`, `CGREG`), packet attach (`CGATT`) and the network's last error cause (`CEER`), using read-only AT queries, so an expired data plan, a wrong APN or a roaming restriction can be told apart.
- **Docs**: troubleshooting section for "registered but no data connection".

## v3.8.85
IMAP/ChatGPT and the GSM transport:
- **Boot on GSM**: the IMAP scheduler is now always initialized at boot. Before, booting on GSM skipped it, so IMAP never ran after WiFi came back until a reboot; the loop already pauses IMAP while GSM is active.
- **Transport changes**: an IMAP check that fails while the network is down or GSM is active is retried and no longer counted toward the 5-failure suspension, so WiFi drops can no longer suspend a working account.
- **Late ChatGPT retries**: a retry that became more than 5 minutes overdue while ChatGPT was paused (GSM or no network) is dropped instead of sending the prompt hours late.
- **ChatGPT Test Prompt**: answers `409` "ChatGPT needs a WiFi connection" on GSM, matching the IMAP Test.
- **UI**: the IMAP and ChatGPT pages show a "PAUSED ON GSM" notice while GSM is the active transport.
- **TLS memory in GSM builds**: IMAP against Gmail failed with `PK verify failed` (`MBEDTLS_ERR_MPI_ALLOC_FAILED`) in builds with GSM, because the two GSM TLS clients (A7670 and SIM800, 8.5 KB each) were always allocated and the MQTT TLS session stayed open. Only the TLS client for the detected modem is created now, when GSM initializes, so ~17 KB stay free on builds where GSM is disabled and ~8.5 KB where it is enabled.
- **MQTT has priority**: IMAP and ChatGPT jobs wait while MQTT is enabled but reconnecting, and start only with enough free heap for a verified TLS handshake (`TLS_MIN_FREE_HEAP`, `TLS_MIN_LARGEST_BLOCK`). An IMAP check that has to wait is rescheduled without counting toward the suspension; the worker logs free heap and the largest free block for each job.
- **TLS memory measured where mbedTLS allocates**: the check and the logs use internal byte-addressable RAM (`MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT`), which is what mbedTLS uses; `ESP.getFreeHeap()` also counts 32-bit-only IRAM, so the first threshold (90 KB) was too strict and IMAP never ran. Thresholds are 64 KB free / 20 KB largest block: a verified IMAP session with Gmail measured ~54.5 KB of TLS heap on a TTGO with MQTT connected, plus ~10 KB of margin for concurrent MQTT and web activity. Each job logs the lowest free heap reached and how much it used; a failure during which free heap fell below 8 KB (`TLS_LOW_MEMORY_FAILURE_BYTES`) is treated as memory exhaustion and not counted toward the suspension.
- **Quieter waiting**: when IMAP has to wait for MQTT or memory, the scheduler checks before queueing a job, logs one "checks paused" line and one "checks resumed" line, and backs off from 30 s up to 5 minutes instead of logging twice every 30 s. The heap monitor's "Min dropped" line also reports the TLS heap and largest free block.

## v3.8.84
TTGO partition scheme:
- **huge_app on TTGO**: `flex-build-upload.sh` (v1.5.2) and all `ttgo-*` PlatformIO environments build with the `huge_app` scheme (one 3 MB app partition, 896 KB SPIFFS) instead of `min_spiffs` (two 1.9 MB OTA app slots, 128 KB SPIFFS). The firmware does not use OTA, so the second slot was unused space; builds with all four optional modules now fit on the 4 MB TTGO.
- **Upgrade note**: SPIFFS moves to a new address, so the first flash with `huge_app` over a `min_spiffs` install starts with an empty SPIFFS. Download a backup from the Status page before flashing and restore it afterwards. Preferences in NVS are kept.
- **Docs**: firmware, troubleshooting and README build instructions updated; the Heltec V2 flash size is listed as 8 MB.

## v3.8.83
Non-blocking IMAP/ChatGPT services and fixes to the v3.8.82 hardening:
- **Background service worker**: IMAP mailbox checks, scheduled ChatGPT prompts, the ChatGPT Test Prompt and the OpenAI model list now run on a dedicated task (Core 1) instead of the main loop. A slow or unreachable mail/API server (TLS handshake or IMAP command waits of up to 120 s) no longer freezes the web interface, MQTT and AT commands, and no longer trips the 120 s loop watchdog into a reboot loop. Jobs wait while an RF transmission is in progress; schedules and configuration stay owned by the main loop.
- **Bounded TLS handshake**: outbound HTTPS/IMAPS handshakes time out after 15 s.
- **IMAP account test**: a 🧪 Test button on each IMAP account connects, logs in, opens INBOX read-only, counts unread messages (no message is marked as read) and transmits `IMAP OK <account>: N unread` to the account's capcode. Endpoints: `POST /imap_test/{index}`, `GET /imap_test_status/{index}`.
- **IMAP scheduler**: enabling/disabling IMAP or adding, editing or deleting an account now takes effect immediately (previously only after a reboot). Each account is checked at its own interval (previously a fixed 10 minutes) and its emails go to the account's capcode (previously the default capcode).
- **IMAP suspension**: after 5 consecutive failed checks an account is suspended, the suspension is saved and survives reboots, and the IMAP page banner shows it. It resumes when the account is edited, IMAP is toggled or a Test succeeds.
- **ChatGPT Test Prompt and model list**: answer immediately (`202`) and are polled for the result (`GET /chatgpt/test_status`, `GET /chatgpt/models?poll=1`).
- **Login lockout per client**: 5 wrong credentials lock out only the offending client IP for 5 minutes (`429` with `Retry-After`); requests without credentials (the normal browser challenge) no longer count, so other clients and the Grafana/API integrations keep working.
- **Same-origin check**: `Origin` is compared with the `Host` the request was sent to, so the web interface works through a hostname, a non-default port or a reverse proxy.
- **TLS trust**: ChatGPT and IMAP verify servers against the ESP-IDF Mozilla root CA bundle instead of a short embedded list.
- **Backup restore**: limit raised to 32 KB (backups with MQTT certificates and ChatGPT prompts exceeded 8 KB). Upload data and the restore/certificate result are handled in separate steps, and an unauthenticated upload is discarded without buffering.
- **401 responses**: `/api` and `/api/v1/alerts` return `{"error":"Authentication required"}` again; all routes use the `FLEX API` realm.
- **Log viewer**: the Lines field accepts 10-100, matching the `/logs` limit.
- **Build**: ReadyMail is pinned to 0.4.2 in PlatformIO and in `flex-build-upload.sh`.

## v3.8.82
Security hardening of the web interface and outbound TLS:
- **Web authentication**: every route, including pages, uploads, WiFi management and the 404 handler, requires HTTP Basic Auth with the API credentials. `/api` and `/api/v1/alerts` still honour the API enable switch.
- **CSRF**: state-changing requests that carry an `Origin` header must match the device address that received the request. Browser routes reject requests without `Origin`; `/api` and `/api/v1/alerts` accept non-browser clients without it.
- **TLS verification**: ChatGPT and IMAP connections verify server certificates against embedded public root CAs instead of `setInsecure()`. IMAP now honours the account `use_ssl` setting.
- **Output escaping**: SSIDs, WiFi passwords, IMAP account fields and log lines are escaped for HTML/JavaScript; `/logs` is serialized with ArduinoJson and the live log viewer renders text nodes.
- **Uploads**: backup restore (8 KB) and certificate (2 KB) uploads are rejected while receiving once they exceed the limit.
- **IMAP edits**: string fields are always NUL-terminated and fields are type-checked; `/imap_account_data` no longer returns the stored password.
- **Credential display**: curl examples on the API and Grafana pages show `YOUR_USER:YOUR_PASSWORD` placeholders.
- **Build**: ArduinoJson v7 API migration and volatile counter updates; all ten PlatformIO environments build without warnings.

## v3.8.81
ChatGPT API key and ASCII conversion fixes:
- **API key modal no longer disables ChatGPT**:
  - Before: the modal posted only `api_key` to `/chatgpt/config`. That handler sets `enabled` from whether an `enabled` field is present, so every key save also turned ChatGPT off, while the page still showed the toggle on.
  - Now: the modal uses `/chatgpt/api_key` (`handle_chatgpt_api_key()`), which validates and stores the key without touching `enabled`. `/chatgpt/config` only handles the enable toggle.
- **More characters converted to ASCII**: `convert_unicode_to_ascii()` now maps typographic quotes (‘ ’ “ ”) to `'` and `"`, em/en dashes (— –) to `-`, and the ellipsis (…) to `...`. This applies to every message path: web, REST API, MQTT, IMAP, Grafana and ChatGPT. Before, these characters reached the pager as raw UTF-8 bytes and each counted as 3 characters against the 248 limit.

## v3.8.80
ChatGPT model selection: the hardcoded `gpt-3.5-turbo` model was retired by OpenAI and every scheduled prompt failed with HTTP 404.
- **Model list filter**: only `gpt-6*` variants, `gpt-5.5-pro` and base versions (`gpt-N` / `gpt-N.N`, e.g. `gpt-5.5`, `gpt-5.4`, `gpt-4.1`) are listed. Dated snapshots, `codex`, `*-latest`, mini/nano/other pro variants, the o-series and non-chat models are hidden. Anything else can still be entered with `Custom…`.
- **Default model selector** in the ChatGPT settings card, below the OpenAI API key button. Populated from `GET /v1/models` in the background when the page opens, filtered to chat-capable models, newest first, cached in RAM (🔄 reloads). Disabled until an API key is stored. If the list cannot be loaded, a popup shows the reason (no WiFi, HTTP 401/429, connection error, download cut off).
- **Per-prompt model selector** next to Mail Drop: `Default (<model>)`, any listed model, or `Custom…` for a free-text model id.
- Prompt cards show the model next to "Next execution".
- **Test Prompt** button (next to Save/Update Prompt): queries OpenAI with the form's current text and model (unsaved values, same default-model fallback) and transmits the response to the form's capcode/frequency/mail drop. One attempt, no retries; errors are shown in a popup.
- The model list (~22 KB) is parsed in streaming mode through an ArduinoJson custom reader (`ChatGPTStreamReader`), so no buffer the size of the response is needed.
  - The reader waits on `available()` until the next byte arrives, with a 15 s timeout. The plain TLS stream failed with `IncompleteInput`: `NetworkClient::readBytes()` stops on the `-1` that `NetworkClientSecure::read()` returns while waiting for data.
  - Buffering the body did not work either. Reserving ~22.5 KB failed even though the reported largest free block was 32756 bytes. The exact allocator cause was not determined; streaming avoids the large allocation entirely.
  - The log reports bytes read vs Content-Length and the largest free `MALLOC_CAP_8BIT` block.
- **Fallback**: if an override model is unavailable (HTTP 404 / `model_not_found`) the prompt is retried once immediately with the default model. Model-unavailable errors skip the 1-minute retry cycle and send the failure notification directly.
- **Payload compatibility**: request now sends only `model` and `messages`; `max_tokens` and `temperature` were removed because newer/reasoning models reject them.
- **Pager-length replies**:
  - The system prompt explains the 248-character pager limit and asks for 1-2 sentences of at most 200 characters.
  - Replies are converted to ASCII before they are measured. Accented characters are 2 bytes in UTF-8, so Spanish replies that fit were being truncated, and the cut could split a character.
  - If a reply is still longer than 248 characters, the same model is asked once to rewrite it in at most 200 characters. If that fails or is still too long, the original is truncated with `...` as before.
- **Prompt routes**: `/chatgpt/{get_prompt,edit_prompt,toggle,delete}/{index}` now use `UriBraces`, so all `MAX_CHATGPT_PROMPTS` (10) prompts are reachable (previously only indexes 0-4 were registered).
- Activity log entries show the model used.

## v3.8.79
TRANSMIT PATH CORRECTIONS: closes the remaining ways Core 1 activity, an unbounded FIFO refill loop, a stale RF amplifier configuration or a mid-frame reboot could stall, truncate or extend a FLEX frame already on the air

## v3.8.78
RF TRANSMISSION TIMING ISOLATION: isolates the RF-active window from Core 1 so that no flash access, radio SPI access or background service can stall the SX1276 FIFO refill while a FLEX frame is on the air; also revives the AT data phase, which the previous guard had deadlocked

## v3.8.76
DOCUMENTATION ACCURACY PASS: validated every doc file (README.md, host/README.md, docs/FIRMWARE.md, docs/AT_COMMANDS.md, docs/REST_API.md, docs/QUICKSTART.md, docs/USER_GUIDE.md, docs/TROUBLESHOOTING.md) against the current src/ implementation and PlatformIO/arduino-cli build scripts, fixing accumulated drift: wrong AT+POWER range (-9 to 22 -> -9 to 20 dBm), stale RTC_ENABLED macro name (-> ENABLE_RTC), incorrect AT+MSG two-step example syntax, missing PlatformIO build instructions in FIRMWARE.md, incomplete Heltec/TTGO FQBN examples missing scripts/flex-build-upload.sh's actual build properties, docs/REST_API.md rewritten in full against web_handlers_api.cpp/grafana.cpp/web_handlers_device.cpp/web_server.cpp (wrong endpoint path, "maildrop"->"mail_drop" field rename, false required-field/capcode-validation claims on /api, fabricated response shapes and HTTP 202/404/500 cases, wrong Grafana payload/response format, wrong log file size spec, four previously-undocumented endpoints added: /api/wifi/scan, /api/wifi/add, /api/wifi/delete, /send), USER_GUIDE.md/TROUBLESHOOTING.md capcode max and Interface Comparison/config-page corrections, Heltec V3 (SX1262) unsupported-hardware notes added throughout; also fixed a real host/flex-fsk-tx.cpp bug where four spots (help text, CLI validation, config wizard) accepted/prompted up to 22 dBm despite firmware's AT+POWER capping at 20; incidentally discovered and documented (not fixed, since it's cosmetic-only) that /send's and two ChatGPT capcode error messages still print the pre-v3.8.71 stale upper bound 4291000000 instead of the actual 4297068542 ceiling validate_flex_capcode() already enforces; no functional firmware behavior changed by this pass except the host CLI power-range fix

## v3.8.75
Restructured PlatformIO envs from ttgo/heltec/ttgo-full/heltec-full into five feature tiers per board (-wifi: no optional modules, -wifi-all: RTC+IMAP+ChatGPT, -gsm: GSM only, -gsm-rtc: GSM+RTC, -full: everything), 10 envs total; IMAP/ChatGPT intentionally left out of the -gsm profiles since both are already auto-suspended at runtime while GSM is the active transport (network.cpp); no source files touched, all 10 envs verified compiling clean

## v3.8.74
Added platformio.ini for optional PlatformIO builds (ttgo/heltec/ttgo-full/heltec-full envs) alongside the existing arduino-cli path, with no source files touched; src_dir points at the repo root with build_src_filter compiling flex-fsk-tx-v2.ino + src/** while excluding host/, bkp/, scripts/, docs/, include/tinyflex/demos/; platform pinned to the pioarduino espressif32 fork since the official PlatformIO Registry platform only bundles arduino-esp32 2.0.17 (ESP-IDF 4.4), lacking the ESP-IDF 5.x watchdog API (esp_task_wdt_config_t) hardware.cpp already relies on; verified all 4 envs compile clean and the arduino-cli build path is unaffected (byte-identical flash/RAM usage to before this change)

## v3.8.73
Moved version.h out of src/core/ to src/version.h directly, since it's a project-wide constant rather than belonging to any one functional group; updated every #include referencing it (flex-fsk-tx-v2.ino, storage.cpp, at_commands.cpp, web_server.cpp, web_handlers_device.cpp, web_handlers_settings.cpp) and scripts/flex-build-upload.sh's version.h lookup path; behavior-preserving, no functional changes

## v3.8.72
SOURCE TREE REORGANIZATION: moved all 40 root-level .cpp/.h files into src/core/, src/protocol/, src/network/, src/services/, src/web/ grouped by function (flex-fsk-tx-v2.ino, include/, host/, scripts/, docs/ unchanged); rewrote every local #include to be directory-relative to the including file itself (e.g. "../core/config.h" from src/network/, "../../include/boards/boards.h" from any src/<group>/ file) since this toolchain does not add src/ itself to the include search path; updated scripts/flex-build-upload.sh's version.h lookup path; behavior-preserving, no functional changes

## v3.8.71
CAPCODE UPPER BOUND FIX: validate_flex_capcode() rejected valid long-address capcodes above 4291000000, but the FLEX protocol's actual long-address ceiling (tinyflex.h is_longaddr_valid(), Reference Document A 5.15.5) is 4297068542; raised the upper bound to 4297068542ULL to match tinyflex.h and stop rejecting valid capcodes in the 4291000001-4297068542 range

## v3.8.70
CAPCODE VALIDATION BYPASS FIX: validate_flex_capcode() took a uint32_t parameter while every caller held a uint64_t capcode, so out-of-range 64-bit values got silently truncated before the range check ran; validate_flex_capcode() was also only called from 3 of ~11 capcode entry points (REST API, MQTT, Grafana webhook, IMAP, AT+MSG had no validation at all). Widened every uint32_t capcode field/parameter to uint64_t across transmission.h/.cpp, imap.h/.cpp, chatgpt.h/.cpp, mqtt.h/.cpp, and the web/API JSON handlers; fixed two strtoul (32-bit) calls that should have been strtoull in web_handlers_api.cpp and grafana.cpp; consolidated capcode range validation into a single chokepoint inside queue_add_message() so every transmission path (web UI, REST API, MQTT, Grafana, IMAP, ChatGPT, AT+MSG, battery/power alerts) is now validated the same way

## v3.8.69
HARDENING PASS (imported from FlexDevice review): Serial.setTxBufferSize(1024) before Serial.begin() prevents truncation on large AT responses (AT+LOGS?, AT+DEVICE?), extracted rfamp_init/rfamp_enable/rfamp_disable helpers in hardware.cpp replacing 3x duplicated inline RF amplifier GPIO logic, flex_encode_and_store() now logs encoding failures instead of failing silently, EMR pattern bytes moved to named EMR_PATTERN/EMR_PATTERN_SIZE constants in config.h; behavior-preserving refactor, no functional changes

## v3.8.68
AP MODE LED HEARTBEAT: Status LED heartbeat now fires 4x more often while ap_mode_active is true (interval HEARTBEAT_INTERVAL/4, 15s instead of 60s), unchanged otherwise, makes AP mode visually distinguishable at a glance without checking the display

## v3.8.67
MQTT counter reset fix + display UX: fixed `mqtt_connection_attempt` counter resetting on failure instead of success (display stuck at "[1]"), counter now properly increments across retry attempts and resets only when connection succeeds; display shows "Ready (M)" when MQTT connected (otherwise just "Ready"), removed "*" asterisk from all transport indicators (GSM/WiFi/AP) for cleaner display.

## v3.8.66
Log retention improved: doubled log file limits (`MAX_LOG_FILE_SIZE` 32KB→64KB, `LOG_TRUNCATE_SIZE` 8KB→32KB), added rotation notification message to Serial output, retains 4x more history before truncation.

## v3.8.65
MQTT transport crash fix: added `!mqtt_suspended` guard to `mqttClient.disconnect()` in `on_network_changed()`, prevents LoadProhibited crash when switching transports with MQTT suspended (client never connected), separated disconnect logic from counter reset (counter reset always executes, disconnect only when client valid).

## v3.8.64
MQTT retry limits extended + transport reset fix: changed limits from 3×3 to 5×5 (25 total attempts before suspension), `mqtt_reboot_count` now resets on transport switch (GSM↔WiFi) and `AT+RESET` command, fixes permanent MQTT suspension after transport change due to stale counter from previous transport.

## v3.8.63
MQTT unified failure counter: single `mqtt_failed_cycles` counter for both transports, single decision point in `mqtt_loop()`, transport-aware threshold (WiFi/GSM: 3 attempts→reboot), persistent reboot loop guard (3 reboots→suspend), removed `mqtt_gsm_attempt_counter`/`mqtt_gsm_max_attempts`, `mqtt_connect()` now only performs diagnostics and transport-specific cleanup (`gsm_reset_ssl_client`), all counter/reboot/suspend logic centralized in `mqtt_loop()`.

## v3.8.62
SPIFFS write hardening: added `file.flush()` before `file.close()` in all config write functions (`saveCertificateToSPIFFS`, `save_imap_config`, `save_runtime_settings`, `chatgpt_save_config`, restore handler); restore handler now checks `print()` return value and logs error on 0-byte write.

## v3.8.61
SPIFFS log size fix + log write buffer: corrected `MAX_LOG_FILE_SIZE` (256000→32768) and `LOG_TRUNCATE_SIZE` (51200→8192) to fit within 128KB SPIFFS partition (min_spiffs scheme); replaced per-message open/write/flush/close with 2KB RAM buffer; flushes to SPIFFS as single write when full (>=1536B) or every 1s via `loop()`.

## v3.8.60
Status page UX fix: lines count input now refreshes log display immediately when changed, works even with live logs disabled (calls `pollLogs()` after updating `linesToShow` variable).

## v3.8.59
RTC time integration: log timestamps now use `system_time_initialized` flag instead of `ntp_synced`, enables immediate timestamped logging when RTC provides time at boot (eliminates 0000-00-00 timestamps for RTC-equipped devices), boot sequence skips NTP blocking when RTC time valid (faster boot), MQTT/ChatGPT use `system_time_initialized` for time validation (works with RTC or NTP), periodic NTP still runs to verify/update RTC when network available.

## v3.8.58
Persistent SPIFFS log system: implemented `/serial.log` file (250KB limit, 50KB keep on rotate), single `logMessage()` function handles all logging (Serial + file + syslog), deleted old log buffers (12KB freed), pre-NTP timestamps show uptime (0000-00-00 HH:MM:SS), post-NTP show datetime (YYYY-MM-DD HH:MM:SS), `file.flush()` ensures writes committed to flash, `AT+LOGS?N` (default 25) and `AT+RMLOG` commands, status page displays 100 lines with auto-scroll to bottom, chronological order (oldest→newest), live logs toggle with configurable refresh interval (1-60s, default 5s).

## v3.8.57
ChatGPT JSON escape fix: added `json_escape_string()` for proper JSON encoding, `sanitize_chatgpt_prompt()` for input normalization (whitespace/newlines), prevents HTTP 400 errors from malformed JSON with special characters.

## v3.8.56
MQTT auto-retry & failure notifications: added auto-retry mechanism (configurable retry interval: 5-1440 minutes) replacing indefinite suspension, added failure notifications toggle (sends pager alert on suspension), added Recent Activity card with detailed event logging including datetime/frequency/capcode, dynamic transmission status tracking in activity log, shortened UI labels ("Boot Delay" and "Retry Time"), added `MQTTActivity` struct with comprehensive event tracking. ChatGPT consistency: renamed `notify_on_failure` → `chatgpt_notify_failures` for consistency with MQTT, changed default to failure notifications enabled, updated UI label to "Failure notifications". UI: added transmission status icons (✅/❌) for MQTT events with conditional display (only for events that transmit RF), backup/restore JSON support for all new fields.

## v3.8.55
Critical service isolation fix: removed `transmission_guard_active()` blocking from `webServer.handleClient()` and `mqtt_loop()` only — these critical services now continue processing during TX since transmission runs isolated on Core 0 with thread-safe queue, fixes HTTP/MQTT request dropping during transmission; IMAP and ChatGPT remain protected (non-critical, heavy SSL/HTTP operations can wait).

## v3.8.54
MQTT counter reset consistency: moved `mqtt_failed_cycles` reset from `mqtt_loop()` to `mqtt_connect()` on successful connection, both GSM (`mqtt_gsm_attempt_counter`) and WiFi (`mqtt_failed_cycles`) counters now reset in same location for full architectural consistency, `mqtt_connect()` now fully self-contained for all connection state management.

## v3.8.53
MQTT failure handling architectural fix: moved WiFi failure counter logic from `mqtt_loop()` to `mqtt_connect()` for architectural consistency, both WiFi (3 attempts→suspend) and GSM (5 attempts→restart) failure handling now centralized in `mqtt_connect()` where connection attempt occurs, `mqtt_loop()` simplified to only coordinate reconnection timing with backoff, cleaner separation of responsibilities (connection logic vs scheduling logic), removed unused `mqtt_transmit_suppressed` variable.

## v3.8.52
Manual network mode control: added `AT+NETWORK` command to force specific transport mode (AUTO/WIFI/GSM/AP) until reboot or manual change, disables automatic transport fallback when mode is locked, locked modes retry connection indefinitely with appropriate intervals (WiFi 60s, GSM 300s, AP no retries), display shows asterisk indicator (WiFi*, GSM*, AP*) when mode is locked, enables dedicated transport testing and prevents unwanted switching in field deployments.

## v3.8.51
Web JavaScript load order fix: moved `static_ip_script` (containing `onSSIDChange` function) to be sent before `network_section` HTML, eliminates "onSSIDChange is not defined" ReferenceError on first page load.

## v3.8.50
Web WiFi scan async fix: changed `/api/wifi/scan` to use async `WiFi.scanNetworks(true)` with `webServer.handleClient()` calls during wait, prevents blocking `loop()` and allows web interface to remain responsive during scan, fixes dropdown never updating issue.

## v3.8.49
Web WiFi scan error handling: added WiFi scan failure validation and recovery in `/api/wifi/scan` endpoint, handles `WIFI_SCAN_FAILED` errors same as `wifi_ssid_scan()`, fixes network dropdown not updating when scan fails.

## v3.8.48
MQTT transport switch order fix: call `network_update_active_state()` BEFORE `gsm_disconnect`/`power_off` during GSM→WiFi switch, ensures `mqttClient.disconnect()` executes while GSM socket still active, eliminates SSL write errors and BR_WRITE_ERROR on transport switch.

## v3.8.47
WiFi scan error handling: added validation and recovery for WiFi scan failures (`WIFI_SCAN_FAILED`/-2), reinitializes WiFi and retries once on failure, prevents infinite loop of failed scans when GSM is active, clearer error messages.

## v3.8.46
MQTT transport switch fix (critical): force `mqttClient.disconnect()` without checking `connected()` state (underlying transport change causes false negative), added 100ms delay after disconnect for socket cleanup, eliminates "Socket dropped unexpectedly" SSL warning.

## v3.8.45
MQTT transport switch fix: added `mqttClient.disconnect()` before SSL client cleanup during transport switch (WiFi↔GSM), prevents SSL BR_WRITE_ERROR and stale connection state causing reconnection failures.

## v3.8.44
MQTT display counter fix: fixed `mqtt_connection_attempt` counter never incrementing, display now shows retry count "MQTT [1]...", "MQTT [2]..." during reconnection attempts.

## v3.8.43
Periodic WiFi reconnect fix: added periodic `network_reconnect()` timer in loop (60s when GSM active, 30s when no network) to restore WiFi availability scanning, fixes issue where device stayed on GSM indefinitely without checking for WiFi; added `STATE_WIFI_CONNECTING` guard to prevent scan interference during WiFi connection.

## v3.8.42
Network fallback fix: WiFi connection failure now attempts GSM before falling back to AP mode (was going directly to AP), fixes issue where device entered AP mode despite GSM being enabled and available, proper fallback sequence: WiFi → GSM (all network modes) → AP_MODE.

## v3.8.41
WiFi transport switch fix: added missing transport switch logic to `check_wifi_connection()`, WiFi reconnection now properly powers off GSM modem and updates active network state, fixes webserver inaccessibility and stale GSM IP display when switching from GSM to WiFi. Display boot fix: network status line now shows correct transport during boot (WiFi vs GSM), uses `device_state` to determine active connection attempt instead of generic fallback logic. Display UX: simplified state messages by removing transport prefixes (WiFi/GSM) from State line, network line already shows explicit transport type, eliminates redundant information.

## v3.8.40
TX power validation fix: enforce 2 dBm minimum power (was 0), add radio init fallback to prevent halt on invalid power settings, fixes device halt on reboot when TX power set below hardware minimum.

## v3.8.39
FLEX capcode validation: implemented proper FLEX protocol capcode validation with gap detection, valid ranges: 1-1933312, 1998849-2031614, 2101249-4291000000, updated max from 4294967295 to 4291000000.

## v3.8.38
Boot initialization fix: disabled default watchdog before SPIFFS format, early display initialization shows "Initializing Device..." message during first boot, eliminates 60s watchdog errors and black screen.

## v3.8.37
Timezone dropdown improvement: replaced 41 generic options with 31 common timezones with descriptive names (cities/regions), removed rarely-used intermediate offsets, changed label to "Local Timezone".

## v3.8.36
WiFi config UX improvements: removed page refresh after adding network (dynamic dropdown update), added `onSSIDChange()` after WiFi scan completion/error to properly reset form fields.

## v3.8.35
Boot state machine refactor: renamed `BOOT_WIFI_*` to `BOOT_NETWORK_*` for transport-agnostic naming, added `BOOT_AP_COMPLETE` state to prevent NTP sync attempts in AP-only mode (no WiFi, no GSM, avoiding RTC corruption), restored WiFi health check with conditional `network_reconnect()` calls (fixes webserver slowness regression).

## v3.8.34
WiFi network UI fix: removed STORED:/SCANNED: prefixes causing networks not to connect after save, added blue Add button with validation (SSID, password, static IP fields), new `/api/wifi/add` endpoint for adding networks without restart, Save Configuration now triggers device restart.

## v3.8.33
External RF amplifier: complete implementation of configurable external RF amplifier control — configurable GPIO pin (default: TTGO GPIO32, Heltec GPIO22), stabilization delay (20-5000ms, default 200ms), polarity selection toggle (Active-High for NPN driver+P-MOSFET like 2N2222+IRF4905, Active-Low for direct P-MOSFET), enable/disable toggle in FLEX settings page with visual feedback (fields disabled/grayed when off), reserved pin validation (prevents selection of GPIO 0, LoRa pins CS/IRQ/RST/GPIO/SCK/MOSI/MISO, OLED pins SDA/SCL/RST, Battery ADC, LED, VEXT) with real-time UI error display and backend validation, GPIO activated before transmission with configurable delay for bias stabilization, deactivated after transmission complete, fully integrated in settings persistence (`save_settings`/`load_settings`/`config_to_json`/`json_to_config`) and factory defaults, board-specific pin assignments adapt at compile-time.

## v3.8.32
RF chip shutdown fix: added `radio.standby()` after transmission completes in Core 0 task, fixes RF chip staying in TX mode and transmitting continuous noise after first message, regression from commit ceffdb4 when transmission logic moved to Core 0 without migrating hardware state management.

## v3.8.31
Live clock display: added side-by-side clock cards showing Hardware Clock (UTC) and Local Time with live updates, client-side increment from device timestamp, updates on timezone change.

## v3.8.30
Timezone dropdown: replaced numeric input with dropdown menu covering UTC-12:00 to UTC+14:00 in 30-minute increments (41 options), supports half-hour timezones like India and Afghanistan.

## v3.8.29
Password visibility toggle: added eye icon button to password field for toggling between hidden and plaintext display, improves UX when entering WiFi passwords.

## v3.8.28
IP settings visibility optimization: hide IP/Netmask/Gateway/DNS fields when DHCP is enabled and network is not currently connected, show current DHCP values when connected, show editable fields only for static IP, eliminates confusing default/fake values (0.0.0.0, 192.168.1.100), cleaner form with less visual noise.

## v3.8.27
Network settings UX improvement: replaced input+datalist with traditional dropdown for SSID selection, integrated WiFi scan into dropdown ("Scan for networks..." option), added custom SSID input option, fixes issue where stored networks weren't visible when one was already selected.

## v3.8.26
Multiple WiFi network support: device now stores and scans for up to 10 WiFi networks, automatically connects to best available stored network, eliminates blind connection attempts, backup/restore format updated to support multiple networks, web UI manages first network.

## v3.8.25
GSM config validation: use hardware defaults when config contains 0 for GPIO pins (power/RX/TX), baudrate, or connection timeout — applies during both GSM initialization and web page display, ensures consistent fallback behavior across UI and runtime.

## v3.8.24
GSM web interface simplification: removed Runtime Status and GSM Modem Detection sections from GSM page, removed modem detection endpoint and related functions, Enable GSM toggle now works freely without detection requirement, cleaner user experience.

## v3.8.23
Display timeout fix (silent states): added silent states (IDLE, NTP_SYNC, IMAP_PROCESSING) to prevent background operations from waking display, only visible state changes (TX, MQTT, GSM, WiFi operations) wake display, improved state logging to show state names instead of numbers (e.g., "STATE: IDLE -> TRANSMITTING").

## v3.8.22
Display timeout fix (final): removed `reset_oled_timeout()` from battery monitoring (battery state is environmental not user activity), fixes display staying on due to noisy battery readings crossing power detection threshold every 60s, display now properly times out after 5min of actual user inactivity.

## v3.8.21
Display timeout fix: separated display content updates from timeout resets, removed `reset_oled_timeout()` from `display_status()` (architectural fix), display now properly turns off after 5min of no visible state changes, battery checks and periodic updates no longer prevent timeout.

## v3.8.20
GSM stability: fixed module name (SIM800L→A7670SA in logs), added 3s stabilization delay after GPRS connection before internet test (fixes first test failure), internet test now succeeds on first attempt.

## v3.8.19
GSM network mode fix (critical): corrected `AT+CNMP` values (38=LTE, 14=3G, 13=2G — was backwards!), moved network mode setting BEFORE GPRS connection (was after, completely ineffective), proper fallback sequence now works: LTE first → 3G → 2G.

## v3.8.18
GSM improvements: fixed IP parsing to remove trailing OK/newlines (clean display), added 1s delay between internet test attempts, implemented network mode fallback (LTE→3G→2G with 3 attempts each for maximum compatibility).

## v3.8.17
GSM power simplification: reverted to simple transistor-based power control (HIGH=ON, LOW=OFF) for N2222 hardware modification, removed all POWERKEY pulse logic, removed smart detection/auto-power-off, clean straightforward power management.

## v3.8.16
GSM A7670SA power management fix: WiFi boot now explicitly powers OFF modem if detected ON (fixes modem staying on when WiFi available), improved IP parsing to strip CID prefix (fixes "1,<ip>" display issue, now shows clean "<ip>").

## v3.8.15
GSM A7670SA power management: modem stays OFF until needed (power saving), smart initialization checks if modem already on and powers it OFF first, manual `AT+CGPADDR=1` IP parsing replaces broken `getLocalIP()` (fixes display showing raw AT commands), clean IP display format.

## v3.8.14
GSM A7670SA driver fix: changed from SIM800 to SIM7600 TinyGSM driver for proper AT command compatibility, implemented correct POWERKEY pulse-based power management (1s ON pulse, 1.5s OFF pulse), fixes GPRS connection failures and power control issues.

## v3.8.13
Network connection redesign: complete architectural rewrite of network connection logic with WiFi scanning before connection attempts, clean separation between boot and runtime reconnection, smart scan intervals (5min with GSM, 1min without), eliminates blind connection attempts and display wake-ups from reconnection spam, replaces convoluted `network_execute_connect()` with `network_boot()` + `network_reconnect()` functions.

## v3.8.12
Display auto-on: added `reset_oled_timeout()` to `display_status()` so display turns on automatically when status updates occur (state changes, MQTT events, GSM registration), display auto-off after 5min idle, improves visibility of system activity.

## v3.8.11
GSM operator name: added readable network name to operator log (queries `AT+COPS?` for alphanumeric name), displays as "Carrier Name (334020)" instead of just numeric code, improves GSM connection visibility.

## v3.8.10
Code cleanup: removed unused ESPping library include, removed misleading ChatGPT ping log message (no actual ping performed), renamed `last_ping_test` to `last_ip_check` (checks WiFi IP validity every 5min, not ping).

## v3.8.9
Transport switch optimization: removed 2s transport switch grace period and 5s post-NTP delay before GSM TLS handshake, eliminates unnecessary blocking delays during WiFi/GSM failover, allows immediate MQTT reconnection after transport switch completes.

## v3.8.7
GSM transport service control: disabled IMAP/ChatGPT services during GSM transport, services automatically suspended when GSM becomes active transport and re-enabled when WiFi restored, boot phase skips service initialization if GSM active.

## v3.8.6
Transport switch fix: removed unnecessary `ntp_synced=false` reset during transport switch (time doesn't break during 2s switch), added explicit SSL client cleanup (`gsm_reset_ssl_client`/`wifiClientSecure.stop`) to prevent SSL errors when switching transports, fixes infinite "MQTT: NTP sync required" loop and SSL connection drops during WiFi↔GSM failover.

## v3.8.5
MQTT GSM buffer size fix: reduced PubSubClient buffer from 2048 to 1024 bytes to prevent BR_WRITE_ERROR SSL handshake timeouts over GSM, empirical testing shows 1024 works reliably while 2048 causes heap fragmentation issues during BearSSL buffer allocation (v4 uses 2048 successfully suggesting different memory management pattern).

## v3.8.4
MQTT GSM critical ordering fix: moved 5s post-NTP delay and GPRS reconnection check to BEFORE certificate loading (was after), GSM modem needs time to stabilize before SSL initialization begins.

## v3.8.3
MQTT GSM architectural fix: replaced `use_gsm_transport` local variable (`active_network && gsm_connected`) with direct `active_network==NETWORK_GSM_ACTIVE` checks matching v4, eliminates double condition causing wrong code path.

## v3.8.2
MQTT GSM SSL sequence fix: moved `setTimeout()` call to after `setMutualAuthParams()` (was before `gsm_reset_ssl_client()`), fixes BR_WRITE_ERROR by preventing timeout reset during SSL client initialization.

## v3.8.1
MQTT GSM fix: reset MQTT client state on transport switch (disconnect client, reset NTP/MQTT flags, 2s grace period), prevents stale WiFi SSL context interfering with GSM TLS handshake.

## v3.8.0
v3.6.91 baseline with integrated GSM transport (SIM800L) and WiFi/GSM failover.

---

## flex-fsk-tx project restructuring

This project (`flex-fsk-tx`) is a structural port of `flex-fsk-tx-v3.8_GSM`
(v3.8.67) from a single 13,911-line `.ino` sketch into one `.cpp`/`.h` pair
per subsystem. No behavior was changed — every function, global, and struct
was relocated as-is, with cross-module globals promoted to `extern` only
where genuinely used across translation units. See [README.md](README.md)
for the resulting file layout.

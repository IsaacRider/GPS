// at_modem.h - minimal AT command channel to the A7670.
//
// Written against the AT dialect the A7670 uses (SIMCom-compatible), which is
// what LILYGO's own T-A7670X examples speak. No modem library is used, so
// updating libraries in the Arduino IDE cannot change the modem behaviour.
#pragma once

#include <Arduino.h>

class AtModem {
 public:
  void begin(Stream *serial) { serial_ = serial; }

  void sendCommand(const char *cmd) {
    serial_->print(cmd);
    serial_->print("\r\n");
  }

  void writeRaw(const char *data, size_t len) {
    serial_->write(reinterpret_cast<const uint8_t *>(data), len);
    serial_->flush();
  }

  // Discards anything already received. Used before starting a new command so
  // stale lines from an earlier attempt cannot be mistaken for a reply.
  void drain(uint32_t quietMs = 40) {
    const uint32_t deadline = millis() + quietMs;
    while (static_cast<int32_t>(millis() - deadline) < 0) {
      while (serial_->available()) serial_->read();
      delay(1);
    }
  }

  // Reads one line without CR/LF. Returns its length, or -1 when the timeout
  // expires before a full line arrives.
  int readLine(char *out, size_t outSize, uint32_t timeoutMs) {
    if (out == nullptr || outSize == 0) return -1;
    out[0] = '\0';

    const uint32_t deadline = millis() + timeoutMs;
    size_t len = 0;
    for (;;) {
      while (serial_->available()) {
        const int c = serial_->read();
        if (c < 0) break;
        if (c == '\n') {
          if (len > 0 && out[len - 1] == '\r') --len;
          out[len] = '\0';
          return static_cast<int>(len);
        }
        if (len + 1 < outSize) {
          out[len++] = static_cast<char>(c);
        } else {
          len = 0;  // overlong line: drop what we have and resynchronise
        }
      }
      if (static_cast<int32_t>(millis() - deadline) >= 0) {
        out[0] = '\0';
        return -1;
      }
      delay(1);
    }
  }

  // Waits for a line that starts with `prefix`. With failOnError set, an AT
  // error line ends the wait immediately with false.
  bool waitForLine(const char *prefix, char *out, size_t outSize, uint32_t timeoutMs,
                   bool failOnError = false) {
    if (prefix == nullptr) return false;
    const size_t prefixLen = strlen(prefix);
    const uint32_t deadline = millis() + timeoutMs;
    char line[192];

    while (static_cast<int32_t>(millis() - deadline) < 0) {
      const uint32_t remaining = deadline - millis();
      const int len = readLine(line, sizeof(line), remaining < 1000 ? remaining : 1000);
      if (len < 0) continue;

      if (strncmp(line, prefix, prefixLen) == 0) {
        if (out != nullptr && outSize > 0) {
          strncpy(out, line, outSize - 1);
          out[outSize - 1] = '\0';
        }
        return true;
      }
      if (failOnError && (strcmp(line, "ERROR") == 0 || strncmp(line, "+CME ERROR", 10) == 0 ||
                          strncmp(line, "+CMS ERROR", 10) == 0)) {
        return false;
      }
    }
    return false;
  }

  // Sends a command and waits for its reply line.
  bool command(const char *cmd, const char *expected, uint32_t timeoutMs) {
    drain();
    sendCommand(cmd);
    return waitForLine(expected, nullptr, 0, timeoutMs, true);
  }

  // Reads exactly `len` bytes of a data block (HTTP body) with a deadline.
  size_t readRaw(char *dst, size_t len, uint32_t timeoutMs) {
    const uint32_t deadline = millis() + timeoutMs;
    size_t got = 0;
    while (got < len && static_cast<int32_t>(millis() - deadline) < 0) {
      const int available = serial_->available();
      if (available <= 0) {
        delay(1);
        continue;
      }
      size_t want = len - got;
      if (static_cast<size_t>(available) < want) want = static_cast<size_t>(available);
      got += serial_->readBytes(dst + got, want);
    }
    return got;
  }

 private:
  Stream *serial_ = nullptr;
};

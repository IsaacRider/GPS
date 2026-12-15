// gnss.h - reads NMEA sentences from the L76K and keeps the newest fix.
#pragma once

#include <Arduino.h>

#include "nmea.h"

class GnssReceiver {
 public:
  void begin(HardwareSerial *serial) { serial_ = serial; }

  // Copies every received character to `out` (used by the GPS test sketch to
  // show the raw NMEA stream).
  void setEcho(Print *out) { echo_ = out; }

  // Consumes whatever the GPS has sent. Returns true when at least one sentence
  // was parsed (not necessarily a fix).
  bool poll() {
    bool parsed = false;
    while (serial_ != nullptr && serial_->available()) {
      const int c = serial_->read();
      if (c < 0) break;
      if (echo_ != nullptr) echo_->write(static_cast<uint8_t>(c));

      if (c == '\n') {
        line_[lineLen_] = '\0';
        if (nmeaParseSentence(line_, fix_)) {
          ++sentenceCount_;
          parsed = true;
        }
        lineLen_ = 0;
      } else if (c != '\r') {
        if (lineLen_ + 1 < sizeof(line_)) {
          line_[lineLen_++] = static_cast<char>(c);
        } else {
          lineLen_ = 0;  // overlong/garbled line: resynchronise at the next one
        }
      }
    }
    return parsed;
  }

  bool hasFix() const { return fix_.locationValid; }
  const GnssFix &fix() const { return fix_; }
  uint32_t sentenceCount() const { return sentenceCount_; }

 private:
  HardwareSerial *serial_ = nullptr;
  Print *echo_ = nullptr;
  GnssFix fix_;
  char line_[100] = {0};
  size_t lineLen_ = 0;
  uint32_t sentenceCount_ = 0;
};

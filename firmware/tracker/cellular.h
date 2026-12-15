// cellular.h - everything the sketch needs to get the A7670 on the network:
// power sequencing, SIM and APN, registration, packet attach and signal level.
//
// The AT transport lives in at_modem.h; the GPS is polled from the wait loops so
// its NMEA stream is not lost while the modem boots.
#pragma once

#include <Arduino.h>

#include "at_modem.h"
#include "board.h"
#include "config.h"
#include "gnss.h"
#include "log.h"

namespace cellular {

inline bool probe(AtModem &modem, GnssReceiver &gnss, uint32_t timeoutMs) {
  const uint32_t deadline = millis() + timeoutMs;
  while (static_cast<int32_t>(millis() - deadline) < 0) {
    gnss.poll();
    if (modem.command("AT", "OK", 1000)) return true;
  }
  return false;
}

// Powers the modem on if needed and waits until it answers AT. On a silent modem
// it tries a power cycle once and a hardware reset once before giving up.
inline bool bringUp(AtModem &modem, GnssReceiver &gnss, HardwareSerial &serial, bool &modemIsOff,
                    uint32_t readyTimeoutMs) {
  serial.begin(board::kModemBaud, SERIAL_8N1, board::kModemRxPin, board::kModemTxPin);
  modem.begin(&serial);
  board::modemPreparePins();

  const uint32_t startedAt = millis();

  if (modemIsOff) {
    board::modemPowerOn();
    delay(1500);
  }

  if (probe(modem, gnss, readyTimeoutMs)) {
    modemIsOff = false;  // only claim it is on once it answered
    LOGF("[modem] ready in %.1f s\n", (millis() - startedAt) / 1000.0f);
    return true;
  }

  for (int attempt = 0; attempt < 2; ++attempt) {
    if (attempt == 0) {
      // A 3 s PWRKEY pulse switches the modem off from any state, so this also
      // recovers a board that was reset while the modem was still running.
      LOGF("[modem] no answer, power cycling\n");
      board::modemPowerOff();
      delay(1500);
      board::modemPowerOn();
      delay(1500);
    } else {
      LOGF("[modem] still silent, hardware reset\n");
      board::modemHardReset();
    }

    if (probe(modem, gnss, readyTimeoutMs)) {
      modemIsOff = false;
      LOGF("[modem] ready after recovery\n");
      return true;
    }
  }

  // Keep the previous flag on failure: goToSleep must not send the 3 s off pulse
  // to a modem that may never have powered up, because that pulse would switch
  // it on and leave the radio running for the whole interval.
  return false;
}

inline void configure(AtModem &modem) {
  modem.command("ATE0", "OK", 2000);  // no command echo

  if (modem.command("AT+CPIN?", "+CPIN: READY", 3000)) {
    LOGF("[modem] SIM ready\n");
  } else {
    LOGF("[modem] SIM not ready - check it is seated and activated\n");
  }

  if (CELLULAR_APN[0] != '\0') {
    char cmd[96];
    snprintf(cmd, sizeof(cmd), "AT+CGDCONT=1,\"IP\",\"%s\"", CELLULAR_APN);
    if (!modem.command(cmd, "OK", 3000)) LOGF("[modem] APN setting rejected\n");
  }
}

// Parses <stat> from "+CEREG: <n>,<stat>" without being confused by the longer
// form that also carries the cell identity.
inline int registrationStat(const char *line) {
  const char *p = strchr(line, ':');
  if (p == nullptr) return -1;
  ++p;
  while (*p == ' ') ++p;

  char *end = nullptr;
  (void)strtol(p, &end, 10);  // <n>
  if (end == p) return -1;

  p = end;
  if (*p != ',') return -1;
  ++p;
  while (*p == ' ') ++p;
  return static_cast<int>(strtol(p, nullptr, 10));
}

inline int queryRegistration(AtModem &modem, const char *command, const char *prefix,
                             uint32_t timeoutMs) {
  modem.drain();
  modem.sendCommand(command);
  char line[128];
  const uint32_t deadline = millis() + timeoutMs;
  while (static_cast<int32_t>(millis() - deadline) < 0) {
    if (modem.readLine(line, sizeof(line), 1000) < 0) break;
    if (strncmp(line, prefix, strlen(prefix)) == 0) return registrationStat(line);
  }
  return -1;
}

inline bool waitForRegistration(AtModem &modem, GnssReceiver &gnss, uint32_t timeoutMs) {
  const uint32_t deadline = millis() + timeoutMs;
  while (static_cast<int32_t>(millis() - deadline) < 0) {
    gnss.poll();
    const int lte = queryRegistration(modem, "AT+CEREG?", "+CEREG:", 3000);
    if (lte == 1 || lte == 5) return true;  // home or roaming
    if (lte < 0) {
      const int gsm = queryRegistration(modem, "AT+CREG?", "+CREG:", 3000);
      if (gsm == 1 || gsm == 5) return true;
    }
    delay(2000);
  }
  return false;
}

inline bool waitForPacketAttach(AtModem &modem, GnssReceiver &gnss, uint32_t timeoutMs) {
  const uint32_t deadline = millis() + timeoutMs;
  while (static_cast<int32_t>(millis() - deadline) < 0) {
    gnss.poll();
    if (modem.command("AT+CGATT?", "+CGATT: 1", 3000)) return true;
    delay(1500);
  }
  return false;
}

// +CSQ reports 0-31; convert to dBm for the database.
inline int readRssi(AtModem &modem) {
  modem.drain();
  modem.sendCommand("AT+CSQ");
  char line[64];
  for (int i = 0; i < 6; ++i) {
    if (modem.readLine(line, sizeof(line), 1000) < 0) break;
    if (strncmp(line, "+CSQ:", 5) != 0) continue;
    int rssi = 99;
    int ber = 99;
    if (sscanf(line, "+CSQ: %d,%d", &rssi, &ber) == 2 && rssi >= 0 && rssi <= 31) {
      return -113 + 2 * rssi;
    }
  }
  return -127;
}

}  // namespace cellular

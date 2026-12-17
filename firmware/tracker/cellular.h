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

// Sends AT+CPIN? once and copies the modem's answer line ("+CPIN: READY",
// "+CPIN: SIM PIN", "+CME ERROR: 10", ...) into `out`. Returns true when the
// SIM is ready.
inline bool querySim(AtModem &modem, char *out, size_t outSize, uint32_t timeoutMs) {
  if (out != nullptr && outSize > 0) out[0] = '\0';
  modem.drain();
  modem.sendCommand("AT+CPIN?");
  char line[96];
  const uint32_t deadline = millis() + timeoutMs;
  while (static_cast<int32_t>(millis() - deadline) < 0) {
    const uint32_t remaining = deadline - millis();
    const int len = modem.readLine(line, sizeof(line), remaining < 1000 ? remaining : 1000);
    if (len < 0) continue;
    const bool cpin = strncmp(line, "+CPIN:", 6) == 0;
    const bool error = strncmp(line, "+CME ERROR", 10) == 0 || strncmp(line, "+CMS ERROR", 10) == 0;
    if (!cpin && !error) continue;
    if (out != nullptr && outSize > 0) {
      strncpy(out, line, outSize - 1);
      out[outSize - 1] = '\0';
    }
    return strstr(line, "READY") != nullptr;
  }
  return false;
}

inline void configure(AtModem &modem) {
  modem.command("ATE0", "OK", 2000);  // no command echo

  // The modem answers AT before the SIM has always finished starting, so poll
  // for a few seconds. Print the modem's real answer so a missing SIM (+CME
  // ERROR: 10), a busy one (+CME ERROR: 14) or a PIN lock (+CPIN: SIM PIN) can
  // be told apart.
  char cpin[96] = {0};
  bool simReady = false;
  const uint32_t simDeadline = millis() + 10000;
  do {
    if (querySim(modem, cpin, sizeof(cpin), 2500)) {
      simReady = true;
      break;
    }
    if (strstr(cpin, "SIM PIN") != nullptr || strstr(cpin, "SIM PUK") != nullptr) break;
    delay(800);
  } while (static_cast<int32_t>(millis() - simDeadline) < 0);

  if (simReady) {
    LOGF("[modem] SIM ready\n");
  } else if (cpin[0] != '\0') {
    LOGF("[modem] SIM not ready: %s - check it is seated and activated\n", cpin);
  } else {
    LOGF("[modem] SIM not ready: no answer to AT+CPIN? - check it is seated\n");
  }

  // LTE only. Automatic radio mode can spend the registration window scanning
  // 2G/3G bands that this SIM cannot use.
  if (!modem.command("AT+CNMP=38", "OK", 5000)) {
    LOGF("[modem] LTE-only mode rejected\n");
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

// Polls the registration registers until the modem reports home (1) or roaming
// (5) registration, or until timeoutMs runs out.
inline bool pollRegistration(AtModem &modem, GnssReceiver &gnss, uint32_t timeoutMs) {
  const uint32_t deadline = millis() + timeoutMs;
  for (;;) {
    gnss.poll();
    const int lte = queryRegistration(modem, "AT+CEREG?", "+CEREG:", 3000);
    if (lte == 1 || lte == 5) return true;  // home or roaming
    if (lte < 0) {
      const int gsm = queryRegistration(modem, "AT+CREG?", "+CREG:", 3000);
      if (gsm == 1 || gsm == 5) return true;
    }
    if (static_cast<int32_t>(millis() - deadline) >= 0) return false;
    delay(1500);
  }
}

inline uint32_t timeLeft(uint32_t deadline) {
  const int32_t left = static_cast<int32_t>(deadline - millis());
  return left > 0 ? static_cast<uint32_t>(left) : 0;
}

inline uint32_t capped(uint32_t value, uint32_t limit) {
  return value < limit ? value : limit;
}

// Gets the modem registered on LTE. Automatic selection does not work on every
// SIM, so after a short automatic try it names the operator directly: T-Mobile
// US first, then AT&T US. The GPS is polled throughout so a slow registration
// does not lose NMEA sentences.
inline bool waitForRegistration(AtModem &modem, GnssReceiver &gnss, uint32_t timeoutMs) {
  const uint32_t deadline = millis() + timeoutMs;

  modem.command("AT+COPS=0", "OK", 5000);  // start from automatic selection
  if (pollRegistration(modem, gnss, capped(AUTO_REGISTRATION_WAIT_MS, timeLeft(deadline)))) {
    LOGF("[modem] registered automatically\n");
    return true;
  }

  const char *plmns[] = {LTE_FALLBACK_PLMN_1, LTE_FALLBACK_PLMN_2};
  const char *names[] = {LTE_FALLBACK_NAME_1, LTE_FALLBACK_NAME_2};
  for (size_t i = 0; i < sizeof(plmns) / sizeof(plmns[0]); ++i) {
    if (timeLeft(deadline) < 5000) break;
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "AT+COPS=1,2,\"%s\",7", plmns[i]);
    LOGF("[modem] auto selection failed; trying %s LTE (%s)\n", names[i], plmns[i]);
    if (!modem.command(cmd, "OK", capped(MANUAL_REGISTRATION_CMD_MS, timeLeft(deadline)))) {
      LOGF("[modem] %s selection not accepted\n", names[i]);
      continue;
    }
    if (pollRegistration(modem, gnss, capped(MANUAL_REGISTRATION_WAIT_MS, timeLeft(deadline)))) {
      LOGF("[modem] registered on %s LTE\n", names[i]);
      return true;
    }
  }
  return false;
}

// Attaches to packet data and makes sure the HTTP client's PDP context (CID 1)
// is active. Networks that activate the context on their own make AT+CGACT
// answer ERROR, so the state is checked with AT+CGACT? as well.
inline bool waitForPacketAttach(AtModem &modem, GnssReceiver &gnss, uint32_t timeoutMs) {
  const uint32_t deadline = millis() + timeoutMs;

  // An ERROR here usually means "already attached"; the poll below decides.
  modem.command("AT+CGATT=1", "OK", capped(20000, timeLeft(deadline)));

  bool attached = false;
  while (timeLeft(deadline) > 0) {
    gnss.poll();
    if (modem.command("AT+CGATT?", "+CGATT: 1", 3000)) {
      attached = true;
      break;
    }
    if (timeLeft(deadline) < 4000) break;
    delay(1000);
  }
  if (!attached) return false;

  uint32_t pdpMs = timeLeft(deadline);
  if (pdpMs < 8000) pdpMs = 8000;
  if (modem.command("AT+CGACT=1,1", "OK", capped(20000, pdpMs))) return true;
  if (modem.command("AT+CGACT?", "+CGACT: 1,1", 3000)) return true;

  LOGF("[modem] PDP context 1 is not active\n");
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

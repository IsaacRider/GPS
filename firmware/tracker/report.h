// report.h - sends the JSON report with the modem's HTTP client.
//
// The upload goes to a Postgres function that inserts the row and returns the
// current settings, so one request per wake does both jobs. The body itself is
// built in report_json.h, which has no Arduino dependency and is unit tested.
#pragma once

#include <Arduino.h>
#include <cstdio>
#include <cstring>

#include "at_modem.h"
#include "report_json.h"

struct HttpResult {
  bool ok = false;
  int status = 0;
  char error[48] = {0};
};

// POSTs `json` to `url` with the modem's own HTTP(S) client.
inline HttpResult modemHttpPostJson(AtModem &modem, const char *url, const char *json,
                                    char *response, size_t responseSize,
                                    uint32_t responseTimeoutMs) {
  HttpResult result;
  if (response != nullptr && responseSize > 0) response[0] = '\0';

  const bool https = (strncmp(url, "https://", 8) == 0);
  char cmd[512];

  // A session left over from an earlier attempt (or from before a reset) makes
  // HTTPINIT fail, so always start by closing it.
  modem.command("AT+HTTPTERM", "OK", 3000);

  // The manual allows up to 120 s while the PDP context activates, so a slow
  // attach must not be mistaken for a failure; one retry covers a stale session.
  if (!modem.command("AT+HTTPINIT", "OK", 60000) &&
      !modem.command("AT+HTTPINIT", "OK", 20000)) {
    snprintf(result.error, sizeof(result.error), "no HTTP service");
    return result;
  }

  if (https) {
    // The A76XX SSL context parameters are sslversion / authmode / enableSNI.
    // sslversion: 0 = SSL3.0, 1 = TLS1.0, 2 = TLS1.1, 3 = TLS1.2.
    modem.command("AT+CSSLCFG=\"sslversion\",0,3", "OK", 3000);
    modem.command("AT+CSSLCFG=\"enableSNI\",0,1", "OK", 3000);
    // Some firmware builds do not accept SSLCFG on the HTTP session; if that
    // happens the default context is used and the POST can still succeed.
    modem.command("AT+HTTPPARA=\"SSLCFG\",0", "OK", 3000);
  }

  modem.command("AT+HTTPPARA=\"CID\",1", "OK", 3000);
  modem.command("AT+HTTPPARA=\"CONTENT\",\"application/json\"", "OK", 3000);
  modem.command("AT+HTTPPARA=\"ACCEPT\",\"application/json\"", "OK", 3000);
  modem.command("AT+HTTPPARA=\"RECVTO\",60", "OK", 3000);
  modem.command("AT+HTTPPARA=\"CONNECTTO\",60", "OK", 3000);

  snprintf(cmd, sizeof(cmd), "AT+HTTPPARA=\"URL\",\"%s\"", url);
  if (!modem.command(cmd, "OK", 5000)) {
    snprintf(result.error, sizeof(result.error), "URL rejected");
    return result;
  }

  const size_t bodyLen = strlen(json);
  snprintf(cmd, sizeof(cmd), "AT+HTTPDATA=%u,20000", static_cast<unsigned>(bodyLen));
  if (!modem.command(cmd, "DOWNLOAD", 10000)) {
    snprintf(result.error, sizeof(result.error), "no data prompt");
    return result;
  }
  modem.writeRaw(json, bodyLen);
  if (!modem.waitForLine("OK", nullptr, 0, 15000, true)) {
    snprintf(result.error, sizeof(result.error), "body rejected");
    return result;
  }

  if (!modem.command("AT+HTTPACTION=1", "OK", 10000)) {
    snprintf(result.error, sizeof(result.error), "POST not accepted");
    return result;
  }

  char line[192];
  if (!modem.waitForLine("+HTTPACTION:", line, sizeof(line), responseTimeoutMs)) {
    snprintf(result.error, sizeof(result.error), "no response");
    return result;
  }

  int status = 0;
  int length = 0;
  if (sscanf(line, "+HTTPACTION: %*d,%d,%d", &status, &length) != 2) {
    snprintf(result.error, sizeof(result.error), "bad status line");
    return result;
  }
  result.status = status;

  if (status >= 200 && status < 300 && length > 0) {
    snprintf(cmd, sizeof(cmd), "AT+HTTPREAD=0,%d", length);
    if (modem.command(cmd, "+HTTPREAD:", 15000) && response != nullptr && responseSize > 1) {
      size_t want = static_cast<size_t>(length);
      if (want > responseSize - 1) want = responseSize - 1;
      const size_t got = modem.readRaw(response, want, 15000);
      response[got] = '\0';
    }
  }

  modem.command("AT+HTTPTERM", "OK", 3000);

  result.ok = (status >= 200 && status < 300);
  if (!result.ok) snprintf(result.error, sizeof(result.error), "HTTP %d", status);
  return result;
}

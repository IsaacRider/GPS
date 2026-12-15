// log.h - one place for the serial debug macro.
#pragma once

#include <Arduino.h>

#include "config.h"

#if DEBUG_SERIAL
#define LOGF(...) Serial.printf(__VA_ARGS__)
#else
#define LOGF(...) \
  do {            \
  } while (0)
#endif

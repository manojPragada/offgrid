#include "gps.h"
#include <Arduino.h>
#include <TinyGPSPlus.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"

static Uart gpsPort(PIN_GPS_RX);  // USART3, single-wire mode
static TinyGPSPlus parser;
static uint32_t byteCount = 0, goodCount = 0;
static uint32_t lastByteAt = 0, lastGoodAt = 0;

// ---------------- satellite signals ----------------
//
// "GPGSV" sentences list the satellites, four per sentence:
//   $GPGSV, sentences, this one, satellites, {id, height, direction, SIGNAL}x4
// An empty SIGNAL means that satellite is listed but not being received.

static TinyGPSCustom gsvTotal(parser, "GPGSV", 1);
static TinyGPSCustom gsvNumber(parser, "GPGSV", 2);
static TinyGPSCustom gsvInView(parser, "GPGSV", 3);
static TinyGPSCustom gsvSignal[4] = {
  {parser, "GPGSV", 7}, {parser, "GPGSV", 11}, {parser, "GPGSV", 15}, {parser, "GPGSV", 19}
};

struct Sky {
  int inView = 0, heard = 0;
  uint8_t signal[SKY_BARS] = {};
};
static Sky sky, building;   // finished report, and the one being collected
static uint32_t skyAt = 0;
static bool skySeen = false;

static void keepIfStrong(uint8_t* list, uint8_t value) {  // sorted, strongest first
  for (int i = 0; i < SKY_BARS; i++) {
    if (value > list[i]) {
      uint8_t pushed = list[i];
      list[i] = value;
      value = pushed;
    }
  }
}

// call after each complete sentence
static void readSky() {
  if (!gsvNumber.isUpdated()) return;  // it was some other sentence
  int number = atoi(gsvNumber.value());
  int total = atoi(gsvTotal.value());
  int inView = atoi(gsvInView.value());

  if (number == 1) building = Sky();
  building.inView = inView;

  // the last sentence may hold fewer than four satellites
  int here = inView - 4 * (number - 1);
  for (int i = 0; i < 4 && i < here; i++) {
    int value = atoi(gsvSignal[i].value());
    if (value > 0 && value < 100) {
      building.heard++;
      keepIfStrong(building.signal, (uint8_t)value);
    }
  }
  if (number == total) {
    sky = building;
    skyAt = millis();
    skySeen = true;
  }
}

// ---------------- receiving ----------------

void gpsBegin() {
  gpsPort.begin(GPS_BAUD);
  // Make the pin a plain input. The serial port can still read it, and the
  // STM32 can never push against the GPS output.
  pinMode(PIN_GPS_RX, INPUT_PULLUP);
}

void gpsPoll() {
  while (gpsPort.available()) {
    uint8_t c = (uint8_t)gpsPort.read();
    if (parser.encode((char)c)) readSky();
    byteCount++;
    lastByteAt = millis();
  }
  if (parser.passedChecksum() != goodCount) {
    goodCount = parser.passedChecksum();
    lastGoodAt = millis();
  }
}

// Whole-number formatting: the small printf on this chip cannot print floats.
static void formatDegrees(const RawDegrees& r, char* out, size_t size) {
  snprintf(out, size, "%s%u.%05lu", r.negative ? "-" : "", (unsigned)r.deg,
           (unsigned long)(r.billionths / 10000));
}

GpsInfo gpsInfo() {
  GpsInfo info = {};
  uint32_t now = millis();
  info.messages = goodCount;
  info.skyKnown = skySeen && now - skyAt < 5000;
  if (info.skyKnown) {
    info.inView = sky.inView;
    info.heard = sky.heard;
    memcpy(info.signal, sky.signal, sizeof(info.signal));
  }

  if (byteCount == 0 || now - lastByteAt > 3000) {
    info.state = GpsState::NoData;
  } else if (goodCount == 0 || now - lastGoodAt > 5000) {
    info.state = GpsState::BadData;
  } else {
    info.satellites = parser.satellites.isValid() ? (int)parser.satellites.value() : 0;
    // an old position is not a position: require one from the last 5 seconds
    if (parser.location.isValid() && parser.location.age() < 5000) {
      info.state = GpsState::Fix;
      formatDegrees(parser.location.rawLat(), info.lat, sizeof(info.lat));
      formatDegrees(parser.location.rawLng(), info.lon, sizeof(info.lon));
    } else {
      info.state = GpsState::Searching;
    }
  }
  return info;
}

uint32_t gpsBytes() { return byteCount; }
uint32_t gpsGoodSentences() { return goodCount; }

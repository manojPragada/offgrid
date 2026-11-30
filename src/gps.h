// NEO-6M GPS receiver. We only LISTEN to it: it sends text ("NMEA sentences")
// about once a second, and TinyGPSPlus turns that into numbers.
#pragma once
#include <stdint.h>

enum class GpsState : uint8_t {
  NoData,     // nothing arriving: wiring or power
  BadData,    // bytes arriving but unreadable: loose wire or wrong baud rate
  Searching,  // GPS is talking but has no position yet
  Fix         // position known
};

constexpr int SKY_BARS = 6;

struct GpsInfo {
  GpsState state;
  int satellites;
  char lat[12];  // text such as "43.65320", only valid when state == Fix
  char lon[12];
  uint32_t messages;  // good sentences received; keeps rising while connected
  // what the antenna hears, even before there is a position
  bool skyKnown;            // a recent satellite report exists
  int inView;               // satellites the module lists
  int heard;                // of those, how many it receives a signal from
  uint8_t signal[SKY_BARS];  // strongest signals first, 0-99 (dB-Hz)
};

void gpsBegin();
void gpsPoll();  // call every loop
GpsInfo gpsInfo();
uint32_t gpsBytes();          // for the serial diagnostics
uint32_t gpsGoodSentences();

// Everything that draws on the OLED.
// Rows 0-15 are the YELLOW strip (titles). Rows 16-63 are BLUE (content).
// Each function draws one whole screen and sends it.
#pragma once
#include <U8g2lib.h>
#include "inbox.h"
#include "gps.h"

enum Card : uint8_t {
  CARD_MESSAGES, CARD_INBOX, CARD_GPS, CARD_SIGNAL, CARD_BATTERY, CARD_SOUND, CARD_DEVICE,
  CARD_RESTART,
  CARD_COUNT
};
constexpr int CARD_SPACING = 44;  // pixels between card centres

constexpr int SPLASH_FRAMES = 50;
void uiSplash(U8G2& d, int frame);  // frame 0 .. SPLASH_FRAMES-1
void uiNotice(U8G2& d, const char* title, const char* line1, const char* line2);

// offset: how far the cards still have to slide (0 = settled)
void uiHome(U8G2& d, int selected, int offset);
void uiList(U8G2& d, const char* title, const char* const* items, int count, int selected);
void uiKeypad(U8G2& d, const char* text, int maxLen, const char* keyLabel,
              const char* keyGroup, bool cursor);
void uiSendStatus(U8G2& d, const Link& link);

// scroll is clamped here to the real number of lines
void uiIncoming(U8G2& d, const Message& m, int more, int& scroll);
void uiInbox(U8G2& d, const Inbox& inbox, int selectedRow);
void uiMessage(U8G2& d, const Message& m, int position, int total, int& scroll);

void uiSignal(U8G2& d, bool heard, uint16_t from, int rssi, int snr10, uint32_t ageSec);
void uiBattery(U8G2& d, bool wired, int millivolts);
void uiSound(U8G2& d, bool on, bool wired);
void uiRestart(U8G2& d);
void uiGps(U8G2& d, const GpsInfo& gps);
void uiDevice(U8G2& d, uint16_t myId, int radioCode, uint32_t sent, uint32_t received,
              bool saveOk);

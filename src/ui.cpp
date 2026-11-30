#include "ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"

static const char* const CARD_NAMES[CARD_COUNT] = {
  "Messages", "Inbox", "GPS", "Signal", "Battery", "Sound", "Device", "Restart"
};

constexpr int WRAP_COLS = 20;    // 6 px font, leaving room for scroll arrows
constexpr int WRAP_LINES = 20;
constexpr int BODY_ROWS = 3;     // message lines visible at once

// ---------------- shared helpers ----------------

static void header(U8G2& d, const char* title, const char* right = nullptr) {
  d.setFont(u8g2_font_7x14B_tr);
  d.drawStr(1, 12, title);
  if (right) {
    d.setFont(u8g2_font_6x10_tr);
    d.drawStr(127 - d.getStrWidth(right), 11, right);
  }
  d.setFont(u8g2_font_6x10_tr);  // body font for whatever follows
}

static void centred(U8G2& d, int y, const char* s) {
  d.drawStr((128 - d.getStrWidth(s)) / 2, y, s);
}

static void arrowUp(U8G2& d, int y) { d.drawTriangle(121, y + 4, 127, y + 4, 124, y); }
static void arrowDown(U8G2& d, int y) { d.drawTriangle(121, y, 127, y, 124, y + 4); }

// Split text into screen lines, breaking at spaces where possible.
struct Wrapped {
  int count;
  int start[WRAP_LINES];
  int len[WRAP_LINES];
};

static Wrapped wrap(const char* text) {
  Wrapped w{};
  int total = (int)strlen(text);
  int pos = 0;
  while (pos < total && w.count < WRAP_LINES) {
    int len = total - pos;
    int skip = 0;
    if (len > WRAP_COLS) {
      len = WRAP_COLS;
      for (int i = WRAP_COLS; i > 0; i--) {
        if (text[pos + i] == ' ') {
          len = i;
          skip = 1;
          break;
        }
      }
    }
    w.start[w.count] = pos;
    w.len[w.count] = len;
    w.count++;
    pos += len + skip;
  }
  return w;
}

static void drawLine(U8G2& d, const char* text, const Wrapped& w, int line, int y) {
  char buf[WRAP_COLS + 1];
  memcpy(buf, text + w.start[line], w.len[line]);
  buf[w.len[line]] = '\0';
  d.drawStr(0, y, buf);
}

// ---------------- splash and notices ----------------
//
// Boot screen in the style of an old Nokia game: the name drops in, a snake
// eats its way to a message envelope, and a block loading bar fills up.

constexpr int CELL = 4;          // the snake moves on a grid of 4x4 pixel cells
constexpr int FIELD_X = 2;
constexpr int FIELD_Y = 19;

// The snake's route as corner points (column, row). Segments are straight.
static const int8_t ROUTE[][2] = {
  {0, 1}, {8, 1}, {8, 5}, {18, 5}, {18, 1}, {28, 1}, {28, 3}
};
constexpr int ROUTE_POINTS = sizeof(ROUTE) / sizeof(ROUTE[0]);
constexpr int ROUTE_END = 38;    // number of steps from first point to last
static const int FOOD[] = {6, 17, 28};  // steps along the route with a pellet

// Screen position of the cell that is `step` moves along the route.
static void routeCell(int step, int& x, int& y) {
  int col = ROUTE[0][0], row = ROUTE[0][1];
  for (int i = 1; i < ROUTE_POINTS && step > 0; i++) {
    int dc = ROUTE[i][0] - col, dr = ROUTE[i][1] - row;
    int length = abs(dc) + abs(dr);
    int move = step < length ? step : length;
    col += (dc > 0 ? 1 : dc < 0 ? -1 : 0) * move;
    row += (dr > 0 ? 1 : dr < 0 ? -1 : 0) * move;
    step -= move;
  }
  x = FIELD_X + col * CELL;
  y = FIELD_Y + row * CELL;
}

// Name in the yellow strip, one letter falling into place after another.
static void splashTitle(U8G2& d, int frame) {
  d.setFont(u8g2_font_9x15B_tr);
  int n = (int)strlen(DEVICE_NAME);
  int x = (128 - (n * 12 - 3)) / 2;
  for (int i = 0; i < n; i++) {
    int age = frame - i * 2;
    if (age < 0) continue;
    int y = age * 5 + 3;
    if (y > 13) y = 13;
    char letter[2] = {DEVICE_NAME[i], '\0'};
    d.drawStr(x + i * 12, y, letter);
  }
}

void uiSplash(U8G2& d, int frame) {
  d.clearBuffer();
  splashTitle(d, frame);

  int head = frame < ROUTE_END ? frame : ROUTE_END;
  d.drawFrame(0, 17, 128, 32);  // the game field

  // pellets not eaten yet, and the snake grows for each one eaten
  int length = 4;
  for (int food : FOOD) {
    if (head >= food) {
      length += 3;
      continue;
    }
    int x, y;
    routeCell(food, x, y);
    d.drawHLine(x, y + 1, 3);
    d.drawVLine(x + 1, y, 3);
  }

  // the goal: an envelope, which disappears when the snake reaches it
  if (head < ROUTE_END) {
    int x, y;
    routeCell(ROUTE_END, x, y);
    d.drawFrame(x - 4, y - 2, 11, 8);
    d.drawLine(x - 4, y - 2, x + 1, y + 2);
    d.drawLine(x + 1, y + 2, x + 6, y - 2);
  }

  // body: 3x3 blocks with a 1 pixel gap; the head is a full 4x4
  for (int i = 0; i < length && head - i >= 0; i++) {
    int x, y;
    routeCell(head - i, x, y);
    int size = (i == 0) ? CELL : CELL - 1;
    d.drawBox(x, y, size, size);
  }

  d.setFont(u8g2_font_6x10_tr);
  if (frame < ROUTE_END) {
    d.drawStr(3, 61, "LOADING");
    d.drawFrame(49, 52, 73, 11);
    int blocks = (head + 1) * 10 / ROUTE_END;
    for (int i = 0; i < blocks && i < 10; i++) d.drawBox(51 + i * 7, 54, 6, 7);
  } else if ((frame / 3) % 2 == 0) {  // blink
    centred(d, 61, "> READY! <");
  }
  d.sendBuffer();
}

void uiNotice(U8G2& d, const char* title, const char* line1, const char* line2) {
  d.clearBuffer();
  header(d, title);
  centred(d, 34, line1);
  centred(d, 48, line2);
  d.sendBuffer();
}

// ---------------- home cards ----------------

// Each icon fits a 24x24 area centred on (x, y).
static void icon(U8G2& d, int card, int x, int y) {
  switch (card) {
    case CARD_MESSAGES:  // envelope
      d.drawFrame(x - 11, y - 7, 23, 15);
      d.drawLine(x - 11, y - 7, x, y + 2);
      d.drawLine(x, y + 2, x + 11, y - 7);
      break;

    case CARD_INBOX:  // arrow into a tray
      d.drawBox(x - 1, y - 11, 3, 8);
      d.drawTriangle(x - 5, y - 4, x + 6, y - 4, x, y + 2);
      d.drawVLine(x - 11, y, 11);
      d.drawVLine(x + 11, y, 11);
      d.drawHLine(x - 11, y + 10, 23);
      d.drawHLine(x - 11, y + 4, 6);
      d.drawHLine(x + 6, y + 4, 6);
      break;

    case CARD_GPS: {  // map pin
      uint8_t ink = d.getDrawColor();
      d.drawDisc(x, y - 3, 8);
      d.drawTriangle(x - 7, y, x + 8, y, x, y + 12);
      d.setDrawColor(!ink);  // the hole in the pin
      d.drawDisc(x, y - 3, 3);
      d.setDrawColor(ink);
      break;
    }

    case CARD_SIGNAL:  // rising bars
      for (int i = 0; i < 4; i++) {
        int h = 5 + i * 5;
        d.drawBox(x - 11 + i * 6, y + 10 - h, 4, h);
      }
      break;

    case CARD_BATTERY:
      d.drawFrame(x - 12, y - 7, 22, 15);
      d.drawBox(x + 10, y - 3, 3, 7);
      for (int i = 0; i < 3; i++) d.drawBox(x - 9 + i * 6, y - 4, 4, 9);
      break;

    case CARD_SOUND:  // bell
      d.drawVLine(x, y - 11, 3);
      d.drawDisc(x, y - 3, 6);
      d.drawBox(x - 6, y - 3, 13, 8);
      d.drawBox(x - 9, y + 5, 19, 2);
      d.drawDisc(x, y + 9, 2);
      break;

    case CARD_DEVICE:  // chip
      d.drawFrame(x - 7, y - 7, 15, 15);
      d.drawBox(x - 2, y - 2, 5, 5);
      for (int i = -4; i <= 4; i += 4) {
        d.drawHLine(x - 11, y + i, 4);
        d.drawHLine(x + 8, y + i, 4);
        d.drawVLine(x + i, y - 11, 4);
        d.drawVLine(x + i, y + 8, 4);
      }
      break;

    case CARD_RESTART: {  // ring with a gap at the top right, ending in an arrow
      uint8_t ink = d.getDrawColor();  // 0 when the card is highlighted
      d.drawDisc(x, y + 1, 10, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_LOWER_LEFT |
                               U8G2_DRAW_LOWER_RIGHT);
      d.setDrawColor(!ink);  // hollow out the middle
      d.drawDisc(x, y + 1, 7);
      d.setDrawColor(ink);
      d.drawTriangle(x, y - 13, x + 8, y - 8, x, y - 3);
    }
      break;
  }
}

void uiHome(U8G2& d, int selected, int offset) {
  d.clearBuffer();

  // yellow strip: name of the highlighted card
  d.setFont(u8g2_font_7x14B_tr);
  centred(d, 12, CARD_NAMES[selected]);

  // blue area: the highlighted card in the middle, neighbours at the sides
  for (int k = -2; k <= 2; k++) {
    int card = (selected + k + CARD_COUNT) % CARD_COUNT;
    int x = 64 + k * CARD_SPACING + offset;
    if (x < -18 || x > 146) continue;

    bool highlight = (k == 0);
    if (highlight) {
      d.drawRBox(x - 18, 18, 37, 37, 5);
      d.setDrawColor(0);  // draw the icon "cut out" of the filled card
      icon(d, card, x, 36);
      d.setDrawColor(1);
    } else {
      d.drawRFrame(x - 18, 18, 37, 37, 5);
      icon(d, card, x, 36);
    }
  }

  // position dots
  int x0 = 64 - (CARD_COUNT - 1) * 4;
  for (int i = 0; i < CARD_COUNT; i++) {
    if (i == selected) d.drawBox(x0 + i * 8 - 2, 59, 5, 5);
    else d.drawBox(x0 + i * 8, 61, 2, 2);
  }
  d.sendBuffer();
}

// ---------------- sending ----------------

void uiList(U8G2& d, const char* title, const char* const* items, int count, int selected) {
  d.clearBuffer();
  header(d, title);
  constexpr int ROWS = 5;
  int top = selected >= ROWS ? selected - ROWS + 1 : 0;
  for (int i = top; i < count && i < top + ROWS; i++) {
    int y = 25 + (i - top) * 9;
    if (i == selected) d.drawStr(0, y, ">");
    d.drawStr(10, y, items[i]);
  }
  if (top > 0) arrowUp(d, 19);
  if (top + ROWS < count) arrowDown(d, 57);
  d.sendBuffer();
}

void uiKeypad(U8G2& d, const char* text, int maxLen, const char* keyLabel,
              const char* keyGroup, bool cursor) {
  d.clearBuffer();
  char counter[12];
  snprintf(counter, sizeof(counter), "%d/%d", (int)strlen(text), maxLen);
  header(d, "Custom Msg", counter);

  Wrapped w = wrap(text);
  int first = w.count > BODY_ROWS ? w.count - BODY_ROWS : 0;  // follow the cursor
  for (int i = first; i < w.count; i++) drawLine(d, text, w, i, 27 + (i - first) * 10);
  if (first > 0) arrowUp(d, 19);

  if (cursor) {
    int row = 0, col = 0;
    if (w.count > 0) {
      row = w.count - 1 - first;
      col = (int)strlen(text) - w.start[w.count - 1];
    }
    d.drawVLine(col * 6 + 1, 19 + row * 10, 9);
  }

  char info[24];
  snprintf(info, sizeof(info), "Key %s: %s", keyLabel, keyGroup);
  d.drawHLine(0, 52, 128);
  d.drawStr(0, 63, info);
  d.sendBuffer();
}

void uiSendStatus(U8G2& d, const Link& link) {
  d.clearBuffer();
  SendState s = link.state();
  header(d, s == SendState::Delivered ? "Delivered"
            : s == SendState::Failed  ? (link.radioError() ? "TX failed" : "No reply")
                                      : "Sending");

  const char* text = link.outgoing();
  Wrapped w = wrap(text);
  for (int i = 0; i < w.count && i < 2; i++) drawLine(d, text, w, i, 26 + i * 9);
  if (w.count > 2) arrowDown(d, 30);  // more text than shown

  char info[28];
  if (s == SendState::Sending) {
    snprintf(info, sizeof(info), "Part %d/%d  Try %d/%d", link.fragment() + 1,
             link.fragmentCount(), link.attempt() ? link.attempt() : 1, MAX_ATTEMPTS);
    d.drawStr(0, 50, info);
    int parts = link.fragmentCount() ? link.fragmentCount() : 1;
    d.drawFrame(0, 53, 70, 8);
    d.drawBox(0, 53, 70 * link.fragment() / parts, 8);
    d.drawStr(80, 62, "* stop");
  } else if (s == SendState::Delivered) {
    d.drawStr(0, 62, "Receiver confirmed");
  } else {
    d.drawStr(0, 62, "# retry     * back");
  }
  d.sendBuffer();
}

// ---------------- reading ----------------

// "From 1A2B  -62dBm", then BODY_ROWS lines of text with scroll arrows
static void messageBody(U8G2& d, const Message& m, int& scroll) {
  char from[28];
  snprintf(from, sizeof(from), "From %04X  %ddBm", m.from, m.rssi);
  d.drawStr(0, 25, from);

  Wrapped w = wrap(m.text);
  int maxScroll = w.count > BODY_ROWS ? w.count - BODY_ROWS : 0;
  if (scroll > maxScroll) scroll = maxScroll;
  if (scroll < 0) scroll = 0;

  for (int i = 0; i < BODY_ROWS && scroll + i < w.count; i++) {
    drawLine(d, m.text, w, scroll + i, 35 + i * 9);
  }
  if (scroll > 0) arrowUp(d, 29);
  if (scroll < maxScroll) arrowDown(d, 49);
}

void uiIncoming(U8G2& d, const Message& m, int more, int& scroll) {
  d.clearBuffer();
  header(d, "New Message");
  messageBody(d, m, scroll);
  char info[28];
  snprintf(info, sizeof(info), "%d more | * close", more);
  d.drawStr(0, 63, info);
  d.sendBuffer();
}

void uiMessage(U8G2& d, const Message& m, int position, int total, int& scroll) {
  d.clearBuffer();
  char right[10];
  snprintf(right, sizeof(right), "%d/%d", position, total);
  header(d, "Message", right);
  messageBody(d, m, scroll);
  d.drawStr(0, 63, "*back  hold # delete");
  d.sendBuffer();
}

void uiInbox(U8G2& d, const Inbox& inbox, int selectedRow) {
  d.clearBuffer();
  char right[10];
  snprintf(right, sizeof(right), "%d/%d", inbox.count(), INBOX_CAP);
  header(d, "Inbox", right);

  int n = inbox.count();
  if (n == 0) {
    centred(d, 40, "No messages");
    d.drawStr(0, 63, "* back");
  } else {
    constexpr int ROWS = 5;
    int top = selectedRow >= ROWS ? selectedRow - ROWS + 1 : 0;
    for (int r = top; r < n && r < top + ROWS; r++) {
      const Message& m = inbox.at(n - 1 - r);  // newest first
      char line[24];
      snprintf(line, sizeof(line), "%04X %.13s", m.from, m.text);
      int y = 25 + (r - top) * 9;
      if (r == selectedRow) d.drawStr(0, y, ">");
      d.drawStr(8, y, line);
    }
    if (top > 0) arrowUp(d, 19);
    if (top + ROWS < n) arrowDown(d, 57);
  }
  d.sendBuffer();
}

// ---------------- status screens ----------------

void uiSignal(U8G2& d, bool heard, uint16_t from, int rssi, int snr10, uint32_t ageSec) {
  d.clearBuffer();
  header(d, "Signal");
  if (!heard) {
    centred(d, 36, "Nothing heard yet");
  } else {
    char line[28];
    snprintf(line, sizeof(line), "From %04X", from);
    d.drawStr(0, 26, line);
    snprintf(line, sizeof(line), "RSSI %d dBm", rssi);
    d.drawStr(0, 36, line);
    int a = snr10 < 0 ? -snr10 : snr10;
    snprintf(line, sizeof(line), "SNR %s%d.%d dB", snr10 < 0 ? "-" : "", a / 10, a % 10);
    d.drawStr(0, 46, line);
    snprintf(line, sizeof(line), "%lu s ago", (unsigned long)ageSec);
    d.drawStr(0, 56, line);

    // rough strength bars: closer to zero is stronger
    int bars = rssi > -60 ? 4 : rssi > -80 ? 3 : rssi > -100 ? 2 : 1;
    for (int i = 0; i < 4; i++) {
      int h = 8 + i * 8;
      if (i < bars) d.drawBox(96 + i * 8, 56 - h, 6, h);
      else d.drawFrame(96 + i * 8, 56 - h, 6, h);
    }
  }
  d.drawStr(104, 63, "* <");
  d.sendBuffer();
}

void uiBattery(U8G2& d, bool wired, int millivolts) {
  d.clearBuffer();
  header(d, "Battery");
  if (!wired) {
    centred(d, 28, "Not wired");
    centred(d, 41, "See config.h:");
    centred(d, 51, "BATTERY_ENABLED");
  } else {
    char line[16];
    snprintf(line, sizeof(line), "%d.%02d V", millivolts / 1000, (millivolts % 1000) / 10);
    d.setFont(u8g2_font_7x14B_tr);
    centred(d, 34, line);
    d.setFont(u8g2_font_6x10_tr);
    // single LiPo cell: about 3.3 V empty, 4.2 V full (a rough guide only)
    int pct = (millivolts - 3300) * 100 / 900;
    pct = pct < 0 ? 0 : pct > 100 ? 100 : pct;
    d.drawFrame(14, 41, 100, 10);
    d.drawBox(14, 41, pct, 10);
  }
  d.drawStr(104, 63, "* <");
  d.sendBuffer();
}

void uiSound(U8G2& d, bool on, bool wired) {
  d.clearBuffer();
  header(d, "Sound");
  d.setFont(u8g2_font_7x14B_tr);
  centred(d, 34, on ? "Beep: ON" : "Beep: OFF");
  d.setFont(u8g2_font_6x10_tr);
  if (!wired) centred(d, 48, "(no buzzer wired)");
  d.drawStr(0, 63, "# toggle      * back");
  d.sendBuffer();
}

void uiGps(U8G2& d, const GpsInfo& gps) {
  d.clearBuffer();
  char right[12] = "";
  if (gps.state == GpsState::Searching || gps.state == GpsState::Fix) {
    snprintf(right, sizeof(right), "%d sats", gps.satellites);
  }
  header(d, "GPS", right);

  switch (gps.state) {
    case GpsState::NoData:
      centred(d, 28, "No data");
      centred(d, 41, "Connect GPS TX");
      centred(d, 51, "to pin B10");
      break;
    case GpsState::BadData:
      centred(d, 28, "Garbled data");
      centred(d, 41, "Check the wire");
      centred(d, 51, "and baud rate");
      break;
    case GpsState::Searching: {
      if (!gps.skyKnown) {
        centred(d, 28, "Searching...");
        centred(d, 43, "No signal report");
        break;
      }
      char line[24];
      snprintf(line, sizeof(line), "In view %2d", gps.inView);
      d.drawStr(0, 25, line);
      snprintf(line, sizeof(line), "Heard   %2d", gps.heard);
      d.drawStr(0, 34, line);
      snprintf(line, sizeof(line), "Best    %2d", gps.signal[0]);
      d.drawStr(0, 43, line);

      // one bar per satellite heard, taller = stronger
      for (int i = 0; i < SKY_BARS; i++) {
        int h = gps.signal[i] >= 48 ? 24 : gps.signal[i] / 2;
        if (h > 0) d.drawBox(74 + i * 9, 44 - h, 6, h);
        d.drawHLine(74 + i * 9, 44, 6);
      }

      int strong = 0;
      for (int i = 0; i < SKY_BARS; i++) strong += gps.signal[i] >= 30 ? 1 : 0;
      const char* advice = gps.heard == 0 ? "No satellites heard"
                           : gps.heard < 4 ? "Too few: open sky"
                           : strong < 4    ? "Weak: open sky"
                                           : "Good: keep still";
      d.drawStr(0, 54, advice);
      break;
    }
    case GpsState::Fix: {
      char line[24];
      snprintf(line, sizeof(line), "Lat %10s", gps.lat);
      d.drawStr(0, 30, line);
      snprintf(line, sizeof(line), "Lon %10s", gps.lon);
      d.drawStr(0, 43, line);
      d.drawStr(0, 63, "# send");
      break;
    }
  }
  // proof of life: the message count rises while the GPS is talking
  if (gps.state == GpsState::Searching || gps.state == GpsState::Fix) {
    char line[24];
    snprintf(line, sizeof(line), "rx %lu", (unsigned long)gps.messages);
    d.drawStr(0, gps.state == GpsState::Fix ? 53 : 63, line);
  }
  d.drawStr(104, 63, "* <");
  d.sendBuffer();
}

void uiRestart(U8G2& d) {
  d.clearBuffer();
  header(d, "Restart");
  centred(d, 31, "Restart device?");
  centred(d, 45, "Inbox is kept");
  d.drawStr(0, 63, "# yes         * back");
  d.sendBuffer();
}

void uiDevice(U8G2& d, uint16_t myId, int radioCode, uint32_t sent, uint32_t received,
              bool saveOk) {
  d.clearBuffer();
  header(d, "Device");
  char line[28];
  snprintf(line, sizeof(line), "My ID   %04X", myId);
  d.drawStr(0, 26, line);
  if (radioCode == 0) snprintf(line, sizeof(line), "Radio   OK");
  else snprintf(line, sizeof(line), "Radio   ERR %d", radioCode);
  d.drawStr(0, 36, line);
  snprintf(line, sizeof(line), "Sent %lu  Got %lu", (unsigned long)sent,
           (unsigned long)received);
  d.drawStr(0, 46, line);
  d.drawStr(0, 56, saveOk ? "Storage OK" : "Storage SAVE ERROR");
  d.drawStr(104, 63, "* <");
  d.sendBuffer();
}

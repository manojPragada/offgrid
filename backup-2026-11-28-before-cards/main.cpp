#include <Arduino.h>
#include <SPI.h>
#include <RadioLib.h>
#include <U8g2lib.h>
#include <math.h>

#define PIN_NSS   PA4
#define PIN_RST   PA3
#define PIN_BUSY  PA2
#define PIN_DIO1  PC15
#define PIN_TXEN  PA0
#define PIN_RXEN  PA1
#define PIN_LED   PB11

#define PIN_STAR  PB12  // *
#define PIN_HASH  PB13  // #
#define PIN_DOWN  PB14
#define PIN_UP    PB15

#define MAX_QUEUE 10
#define MSG_MAXLEN 64
#define LONG_PRESS_MS 600

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE, PB6, PB7);
SX1262 radio = new Module(PIN_NSS, PIN_DIO1, PIN_RST, PIN_BUSY);

const unsigned long TAP_TIMEOUT = 1000;
const char* MESSAGES[] = {"OK", "Need help", "On my way", "Call me"};
const int NUM_MESSAGES = sizeof(MESSAGES) / sizeof(MESSAGES[0]);
int selected = 0;

bool lastUp = HIGH, lastDown = HIGH, lastHash = HIGH, lastStar = HIGH;

char msgQueue[MAX_QUEUE][MSG_MAXLEN];
int queueHead = 0;
int queueTail = 0;
int queueCount = 0;

volatile bool packetArrived = false;
bool showingReceived = false;

bool cursorVisible = true;
unsigned long lastBlinkToggle = 0;
const unsigned long BLINK_INTERVAL = 500;
#define DEL_INDEX 10

bool customMode = false;
char customMsg[100] = "";
int customLen = 0;
int currentKey = 0;
int lastKeyPressed = -1;
int tapIndex = 0;
unsigned long lastTapTime = 0;
unsigned long starPressStart = 0;

const char* KEY_GROUPS[11] = {
  "1", "ABC2", "DEF3", "GHI4", "JKL5", "MNO6", "PQRS7", "TUV8", "WXYZ9", " 0", ""
};
const char* KEY_LABELS[11] = {
  "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "DEL"
};

void onPacket() {
  packetArrived = true;
}

void drawOctopus(int frame) {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_7x14B_tr);
  int textWidth = u8g2.getStrWidth("F-You");
  u8g2.drawStr((128 - textWidth) / 2, 11, "F-You");

  int cx = 64, cy = 34, headR = 10;
  u8g2.drawDisc(cx, cy, headR);

  bool blink = (frame % 16) < 2;
  if (blink) {
    u8g2.drawHLine(cx - 6, cy - 2, 4);
    u8g2.drawHLine(cx + 2, cy - 2, 4);
  } else {
    u8g2.setDrawColor(0);
    u8g2.drawDisc(cx - 4, cy - 2, 2);
    u8g2.drawDisc(cx + 4, cy - 2, 2);
    u8g2.setDrawColor(1);
  }

  for (int i = 0; i < 6; i++) {
    int baseX = cx - 10 + i * 4;
    float phase = frame * 0.3 + i * 0.8;
    int wiggle = (int)(4 * sin(phase));
    int y1 = cy + headR - 2;
    int x2 = baseX + wiggle, y2 = y1 + 8;
    int x3 = baseX + wiggle * 2, y3 = y1 + 16;
    u8g2.drawLine(baseX, y1, x2, y2);
    u8g2.drawLine(x2, y2, x3, y3);
  }

  u8g2.sendBuffer();
}

void splashScreen() {
  for (int frame = 0; frame < 40; frame++) {
    drawOctopus(frame);
    delay(100);
  }
}

void showCurrentMessage() {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tr);
  u8g2.drawStr(5, 11, "New Message");
  u8g2.drawStr(0, 35, msgQueue[queueHead]);

  char info[32];
  snprintf(info, sizeof(info), "Key %s: %s", KEY_LABELS[currentKey], KEY_GROUPS[currentKey]);
  u8g2.drawStr(0, 50, info);
  u8g2.sendBuffer();
}

void drawKeypad() {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tr);
  u8g2.drawStr(5, 11, "Custom Msg");
  u8g2.drawStr(0, 28, customMsg);

  if (cursorVisible) {
    int textW = u8g2.getStrWidth(customMsg);
    u8g2.drawVLine(textW + 1, 18, 10);
  }

  char info[24];
  snprintf(info, sizeof(info), "Key %s: %s", KEY_LABELS[currentKey], KEY_GROUPS[currentKey]);
  u8g2.drawStr(0, 50, info);
  u8g2.sendBuffer();
}

void drawMenu() {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tr);
  u8g2.drawStr(5, 11, "Send Message");

  for (int i = 0; i <= NUM_MESSAGES; i++) {
    int y = 28 + i * 9;
    const char* label = (i == 0) ? "Custom..." : MESSAGES[i - 1];
    if (i == selected) u8g2.drawStr(0, y, ">");
    u8g2.drawStr(10, y, label);
  }
  u8g2.sendBuffer();
}

void setup() {
  Serial.setRx(PA10);
  Serial.setTx(PA9);
  Serial.begin(115200);
  pinMode(PIN_LED, OUTPUT);
  pinMode(PIN_UP, INPUT_PULLUP);
  pinMode(PIN_DOWN, INPUT_PULLUP);
  pinMode(PIN_HASH, INPUT_PULLUP);
  pinMode(PIN_STAR, INPUT_PULLUP);
  delay(1500);

  u8g2.begin();
  splashScreen();

  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tr);
  u8g2.drawStr(0, 20, "radio init...");
  u8g2.sendBuffer();

  radio.setRfSwitchPins(PIN_RXEN, PIN_TXEN);
  int state = radio.begin(915.0, 125.0, 9, 7, RADIOLIB_SX126X_SYNC_WORD_PRIVATE, 10, 8, 0.0);

  if (state == RADIOLIB_ERR_NONE) {
    Serial.println("radio init success");
    radio.setPacketReceivedAction(onPacket);
    radio.startReceive();
  } else {
    Serial.print("radio init FAILED, code ");
    Serial.println(state);
  }

  drawMenu();
}

void loop() {
  bool up = digitalRead(PIN_UP);
  bool down = digitalRead(PIN_DOWN);
  bool hash = digitalRead(PIN_HASH);
  bool star = digitalRead(PIN_STAR);
  unsigned long now = millis();

  // --- always check for incoming packets ---
  if (packetArrived) {
    packetArrived = false;
    int len = radio.getPacketLength();
    if (len > MSG_MAXLEN - 1) len = MSG_MAXLEN - 1;

    char buf[MSG_MAXLEN];
    int rxState = radio.readData((uint8_t*)buf, len);
    buf[len] = '\0';
    radio.startReceive();

    if (rxState == RADIOLIB_ERR_NONE && queueCount < MAX_QUEUE) {
      strncpy(msgQueue[queueTail], buf, MSG_MAXLEN);
      queueTail = (queueTail + 1) % MAX_QUEUE;
      queueCount++;
    }
  }

  if (!showingReceived && queueCount > 0) {
    showingReceived = true;
    showCurrentMessage();
  }

  if (showingReceived) {
    if (star == LOW && lastStar == HIGH) {
      queueHead = (queueHead + 1) % MAX_QUEUE;
      queueCount--;
      if (queueCount > 0) {
        showCurrentMessage();
      } else {
        showingReceived = false;
        if (customMode) drawKeypad(); else drawMenu();
      }
    }
    lastUp = up; lastDown = down; lastHash = hash; lastStar = star;
    delay(50);
    return;
  }

  // --- custom text entry mode ---
  if (customMode) {
    
    if (now - lastTapTime > TAP_TIMEOUT) lastKeyPressed = -1;

    if (now - lastBlinkToggle >= BLINK_INTERVAL) {
      cursorVisible = !cursorVisible;
      lastBlinkToggle = now;
      drawKeypad();
    }

    if (up == LOW && lastUp == HIGH) {
      currentKey = (currentKey - 1 + 11) % 11;
      drawKeypad();
    }
    if (down == LOW && lastDown == HIGH) {
      currentKey = (currentKey + 1) % 11;
      drawKeypad();
    }

    if (hash == LOW && lastHash == HIGH) {
      if (currentKey == DEL_INDEX) {
        if (customLen > 0) {
          customLen--;
          customMsg[customLen] = '\0';
        }
      } else {
        const char* group = KEY_GROUPS[currentKey];
        int groupLen = strlen(group);
        if (lastKeyPressed == currentKey) {
          tapIndex = (tapIndex + 1) % groupLen;
          customMsg[customLen - 1] = group[tapIndex];
        } else {
          tapIndex = 0;
          if (customLen < 98) {
            customMsg[customLen] = group[0];
            customLen++;
            customMsg[customLen] = '\0';
          }
        }
      }
      lastKeyPressed = currentKey;
      lastTapTime = now;
      drawKeypad();
    }

    if (star == LOW && lastStar == HIGH) starPressStart = now;
    if (star == HIGH && lastStar == LOW) {
      unsigned long duration = now - starPressStart;
      if (duration >= LONG_PRESS_MS) {
        if (customLen > 0) {
          customLen--;
          customMsg[customLen] = '\0';
        }
        lastKeyPressed = -1;
        drawKeypad();
      } else {
        if (customLen > 0) {
          int txState = radio.transmit((uint8_t*)customMsg, customLen);
          packetArrived = false;
          radio.startReceive();
          u8g2.clearBuffer();
          u8g2.setFont(u8g2_font_6x10_tr);
          if (txState == RADIOLIB_ERR_NONE) {
            u8g2.drawStr(0, 10, "Sent:");
            u8g2.drawStr(0, 35, customMsg);
          } else {
            u8g2.drawStr(0, 20, "TX failed");
          }
          u8g2.sendBuffer();
          delay(2000);
        }
        customMode = false;
        drawMenu();
      }
    }

    lastUp = up; lastDown = down; lastHash = hash; lastStar = star;
    delay(50);
    return;
  }

  // --- normal menu ---
  if (up == LOW && lastUp == HIGH) {
    selected = (selected - 1 + NUM_MESSAGES + 1) % (NUM_MESSAGES + 1);
    drawMenu();
  }
  if (down == LOW && lastDown == HIGH) {
    selected = (selected + 1) % (NUM_MESSAGES + 1);
    drawMenu();
  }
  if (hash == LOW && lastHash == HIGH) {
    if (selected == 0) {
      customMode = true;
      customLen = 0;
      customMsg[0] = '\0';
      currentKey = 0;
      lastKeyPressed = -1;
      drawKeypad();
    } else {
      const char* msg = MESSAGES[selected - 1];
      int state = radio.transmit((uint8_t*)msg, strlen(msg));
      packetArrived = false;
      radio.startReceive();
      u8g2.clearBuffer();
      u8g2.setFont(u8g2_font_6x10_tr);
      if (state == RADIOLIB_ERR_NONE) {
        u8g2.drawStr(0, 10, "Sent:");
        u8g2.drawStr(0, 35, msg);
      } else {
        u8g2.drawStr(0, 20, "TX failed");
      }
      u8g2.sendBuffer();
      delay(2000);
      drawMenu();
    }
  }

  lastUp = up;
  lastDown = down;
  lastHash = hash;
  lastStar = star;
  delay(50);
}
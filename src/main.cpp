// Off-grid LoRa communicator (STM32 prototype).
//
//   config.h   pins and optional hardware
//   buttons.h  debounced button events
//   link.*     sender ID, ACK + retries, fragments
//   inbox.*    messages saved in flash
//   ui.*       all drawing
//   main.cpp   connects them: hardware setup and "which screen am I on"
//
// loop() never waits (except while the radio is transmitting), so buttons
// and incoming messages keep working while a message is being sent.

#include <Arduino.h>
#include <SPI.h>
#include <RadioLib.h>
#include <U8g2lib.h>

#include "config.h"
#include "buttons.h"
#include "link.h"
#include "inbox.h"
#include "gps.h"
#include "ui.h"

U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, U8X8_PIN_NONE, PIN_SCL, PIN_SDA);
SX1262 radio = new Module(PIN_NSS, PIN_DIO1, PIN_RST, PIN_BUSY);

Link loraLink;
Inbox inbox;
Button btnUp, btnDown, btnHash, btnStar;

// ---------------- menu and keypad data ----------------

const char* MENU[] = {"Custom...", "OK", "Need help", "On my way", "Call me",
                      "Send location"};
const int MENU_COUNT = sizeof(MENU) / sizeof(MENU[0]);
const int MENU_LOCATION = MENU_COUNT - 1;

const int KEY_COUNT = 11;
const int DEL_INDEX = 10;
const char* KEY_GROUPS[KEY_COUNT] = {
  "1", "ABC2", "DEF3", "GHI4", "JKL5", "MNO6", "PQRS7", "TUV8", "WXYZ9", " 0", ""
};
const char* KEY_LABELS[KEY_COUNT] = {
  "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "DEL"
};
const uint32_t TAP_TIMEOUT = 1000;
const uint32_t BLINK_INTERVAL = 500;

// ---------------- state ----------------

enum class Screen : uint8_t {
  Home, SendMenu, Keypad, SendStatus, InboxList, InboxView, Signal, Battery, Sound, Device,
  Restart, Gps
};
Screen screen = Screen::Home;
bool dirty = true;          // the display needs redrawing
bool popupShown = false;    // an incoming message is covering the screen

int card = CARD_MESSAGES;
int slide = 0;              // home card animation
int menuSel = 0;
int inboxRow = 0;           // 0 = newest
int scroll = 0;             // text scroll in a message view
int popupScroll = 0;

char customMsg[MSG_MAX_LEN + 1] = "";
int customLen = 0;
int currentKey = 0;
int lastKeyPressed = -1;
int tapIndex = 0;
uint32_t lastTapTime = 0;
bool cursorVisible = true;
uint32_t lastBlink = 0;

uint32_t deliveredAt = 0;
uint32_t lastRefresh = 0;

int ledSteps = 0;           // non-blocking LED blink on new message
uint32_t ledTimer = 0;

volatile bool packetArrived = false;
int radioCode = 0;          // 0 = radio fine
int lastTxError = 0;
uint16_t myId = 0;
uint32_t sentCount = 0, receivedCount = 0;

bool heard = false;         // info for the Signal screen
uint16_t heardFrom = 0;
int heardRssi = 0, heardSnr10 = 0;
uint32_t heardAt = 0;

void onRadioInterrupt() { packetArrived = true; }

// ---------------- flash storage driver ----------------

// The last 8 KB of the 128 KB flash. platformio.ini keeps the program out of it.
const uint32_t STORE_BASE = 0x08020000UL - STORE_SLOTS * STORE_SLOT_SIZE;

const uint8_t* flashSlot(uint8_t i) {
  return (const uint8_t*)(STORE_BASE + i * STORE_SLOT_SIZE);
}

bool flashWrite(uint8_t slot, const uint8_t* data, size_t len) {
  uint32_t addr = STORE_BASE + slot * STORE_SLOT_SIZE;

  FLASH_EraseInitTypeDef erase = {};
  erase.TypeErase = FLASH_TYPEERASE_PAGES;
  erase.Banks = FLASH_BANK_1;
  erase.PageAddress = addr;
  erase.NbPages = STORE_SLOT_SIZE / FLASH_PAGE_SIZE;
  uint32_t badPage = 0;

  HAL_FLASH_Unlock();
  __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_PGERR | FLASH_FLAG_WRPERR);
  bool ok = HAL_FLASHEx_Erase(&erase, &badPage) == HAL_OK;
  for (size_t i = 0; ok && i < len; i += 2) {  // F1 flash is written 16 bits at a time
    uint16_t half = data[i] | ((i + 1 < len ? data[i + 1] : 0xFF) << 8);
    ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, addr + i, half) == HAL_OK;
  }
  HAL_FLASH_Lock();
  return ok;
}

// ---------------- connections between link, radio and inbox ----------------

bool radioTransmit(const uint8_t* data, size_t len) {
  if (radioCode != 0) return false;
  if (data[1] == TYPE_ACK) delay(30);  // let the sender get back to listening
  lastTxError = radio.transmit(data, len);
  packetArrived = false;               // DIO1 also fires on "transmit done"
  radio.startReceive();
  return lastTxError == RADIOLIB_ERR_NONE;
}

bool canStore() { return inbox.canAccept(); }

bool deliver(uint16_t from, const char* text, int16_t rssi) {
  if (!inbox.add(from, text, rssi)) return false;
  receivedCount++;
  // adding can remove an old message, so an open message view may now be wrong
  if (screen == Screen::InboxView) screen = Screen::InboxList;
#if BUZZER_ENABLED
  if (inbox.soundOn()) tone(PIN_BUZZER, 2400, 150);
#endif
  ledSteps = 6;  // three blinks
  dirty = true;
  return true;
}

uint32_t linkMillis() { return millis(); }
uint32_t linkRandom(uint32_t below) { return random(below); }

void pollRadio() {
  if (radioCode != 0 || !packetArrived) return;
  packetArrived = false;

  size_t len = radio.getPacketLength();
  uint8_t buf[PACKET_MAX];
  if (len == 0 || len > PACKET_MAX) {  // not one of ours
    radio.startReceive();
    return;
  }
  int state = radio.readData(buf, len);
  int rssi = (int)radio.getRSSI();
  int snr10 = (int)(radio.getSNR() * 10);
  radio.startReceive();
  if (state != RADIOLIB_ERR_NONE) return;  // damaged packet

  // record signal info before handling, which may transmit an ACK
  if (len >= HEADER_LEN && buf[0] == PACKET_MAGIC) {
    heard = true;
    heardFrom = (buf[2] << 8) | buf[3];
    heardRssi = rssi;
    heardSnr10 = snr10;
    heardAt = millis();
  }
  loraLink.onPacket(buf, len, rssi);
}

// ---------------- restart ----------------

// Start the program again from the beginning WITHOUT resetting the chip.
// NVIC_SystemReset() would be simpler, but every real reset re-reads the BOOT0
// pin, and on this board that landed in the ROM bootloader (frozen screen).
// So: put the hardware back to its power-on state, then jump to the program.
[[noreturn]] void restartProgram() {
  radio.standby();
  Serial.println("restarting");
  Serial.flush();

  HAL_RCC_DeInit();  // back to the internal clock (needs interrupts still on)

  __disable_irq();
  SysTick->CTRL = 0;                       // stop the millisecond timer
  for (int i = 0; i < 3; i++) {            // switch off and clear all interrupts
    NVIC->ICER[i] = 0xFFFFFFFF;
    NVIC->ICPR[i] = 0xFFFFFFFF;
  }
  SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
  EXTI->IMR = 0;                           // pin interrupts (radio DIO1)
  EXTI->PR = 0xFFFFFFFF;
  __HAL_RCC_APB1_FORCE_RESET();            // reset I2C, UART, timers, GPIO...
  __HAL_RCC_APB1_RELEASE_RESET();
  __HAL_RCC_APB2_FORCE_RESET();
  __HAL_RCC_APB2_RELEASE_RESET();

  // The first two words of a program are its stack address and entry point.
  const uint32_t* vectors = (const uint32_t*)FLASH_BASE;
  uint32_t stack = vectors[0];
  uint32_t entry = vectors[1];
  SCB->VTOR = FLASH_BASE;
  __DSB();
  __ISB();
  __enable_irq();
  __asm volatile("msr msp, %0\n"
                 "bx  %1\n" ::"r"(stack), "r"(entry));
  __builtin_unreachable();
}

// ---------------- screen changes ----------------

void go(Screen next) {
  screen = next;
  scroll = 0;
  dirty = true;
}

void startSend(const char* text) {
  if (loraLink.send(text)) {
    deliveredAt = 0;
    go(Screen::SendStatus);
  }
}

// Send our position, or show the GPS screen if there is none yet.
void sendLocation() {
  GpsInfo g = gpsInfo();
  if (g.state != GpsState::Fix) {
    go(Screen::Gps);
    return;
  }
  char text[48];
  snprintf(text, sizeof(text), "My location: %s,%s", g.lat, g.lon);
  startSend(text);
}

void openCard() {
  switch (card) {
    case CARD_MESSAGES: menuSel = 0; go(Screen::SendMenu); break;
    case CARD_INBOX:    inboxRow = 0; go(Screen::InboxList); break;
    case CARD_GPS:      go(Screen::Gps); break;
    case CARD_SIGNAL:   go(Screen::Signal); break;
    case CARD_BATTERY:  go(Screen::Battery); break;
    case CARD_SOUND:    go(Screen::Sound); break;
    case CARD_DEVICE:   go(Screen::Device); break;
    case CARD_RESTART:  go(Screen::Restart); break;
  }
}

// ---------------- input, one function per screen ----------------

void deleteChar() {
  if (customLen > 0) customMsg[--customLen] = '\0';
}

void keypadType() {
  uint32_t now = millis();
  if (currentKey == DEL_INDEX) {
    deleteChar();
    lastKeyPressed = -1;
  } else {
    const char* group = KEY_GROUPS[currentKey];
    if (lastKeyPressed == currentKey && customLen > 0) {  // tap again: next letter
      tapIndex = (tapIndex + 1) % strlen(group);
      customMsg[customLen - 1] = group[tapIndex];
    } else if (customLen < (int)MSG_MAX_LEN) {            // new letter
      tapIndex = 0;
      customMsg[customLen++] = group[0];
      customMsg[customLen] = '\0';
      lastKeyPressed = currentKey;
    }
  }
  lastTapTime = now;
}

void handleKeypad() {
  if (millis() - lastTapTime > TAP_TIMEOUT) lastKeyPressed = -1;

  if (millis() - lastBlink >= BLINK_INTERVAL) {
    lastBlink = millis();
    cursorVisible = !cursorVisible;
    dirty = true;
  }
  if (btnUp.press)   { currentKey = (currentKey + KEY_COUNT - 1) % KEY_COUNT; dirty = true; }
  if (btnDown.press) { currentKey = (currentKey + 1) % KEY_COUNT; dirty = true; }
  if (btnHash.press) { keypadType(); dirty = true; }
  if (btnStar.longPress) { deleteChar(); lastKeyPressed = -1; dirty = true; }
  if (btnStar.click) {
    if (customLen == 0) go(Screen::SendMenu);
    else startSend(customMsg);
  }
}

void handleSendStatus() {
  SendState s = loraLink.state();
  if (s == SendState::Sending) {
    if (btnStar.press) { btnStar.consume(); loraLink.cancel(); go(Screen::SendMenu); }
  } else if (s == SendState::Failed) {
    if (btnHash.press) { loraLink.retry(); dirty = true; }
    if (btnStar.press) { btnStar.consume(); loraLink.cancel(); go(Screen::SendMenu); }
  } else {  // delivered (or nothing left to show)
    bool anyKey = btnUp.press || btnDown.press || btnHash.press || btnStar.press;
    if (anyKey || millis() - deliveredAt > 2000) {
      btnStar.consume();
      loraLink.cancel();
      go(Screen::SendMenu);
    }
  }
}

void handleInput() {
  // "*" means "back" on most screens
  bool back = btnStar.click;

  switch (screen) {
    case Screen::Home:
      if (btnUp.press)   { card = (card + CARD_COUNT - 1) % CARD_COUNT; slide = -CARD_SPACING; dirty = true; }
      if (btnDown.press) { card = (card + 1) % CARD_COUNT; slide = CARD_SPACING; dirty = true; }
      if (btnHash.press) openCard();
      break;

    case Screen::SendMenu:
      if (btnUp.press)   { menuSel = (menuSel + MENU_COUNT - 1) % MENU_COUNT; dirty = true; }
      if (btnDown.press) { menuSel = (menuSel + 1) % MENU_COUNT; dirty = true; }
      if (btnHash.press) {
        if (menuSel == 0) {
          customLen = 0;
          customMsg[0] = '\0';
          currentKey = 0;
          lastKeyPressed = -1;
          go(Screen::Keypad);
        } else if (menuSel == MENU_LOCATION) {
          sendLocation();
        } else {
          startSend(MENU[menuSel]);
        }
      }
      if (back) go(Screen::Home);
      break;

    case Screen::Keypad:
      handleKeypad();
      break;

    case Screen::SendStatus:
      handleSendStatus();
      break;

    case Screen::InboxList: {
      int n = inbox.count();
      if (inboxRow >= n) inboxRow = n > 0 ? n - 1 : 0;
      if (n > 0 && btnUp.press)   { inboxRow = (inboxRow + n - 1) % n; dirty = true; }
      if (n > 0 && btnDown.press) { inboxRow = (inboxRow + 1) % n; dirty = true; }
      if (n > 0 && btnHash.press) { btnHash.consume(); go(Screen::InboxView); }
      if (back) go(Screen::Home);
      break;
    }

    case Screen::InboxView:
      if (btnUp.press)   { scroll--; dirty = true; }
      if (btnDown.press) { scroll++; dirty = true; }
      if (btnHash.longPress) {
        inbox.remove(inbox.count() - 1 - inboxRow);
        if (inboxRow > 0 && inboxRow >= inbox.count()) inboxRow--;
        go(Screen::InboxList);
      }
      if (back) go(Screen::InboxList);
      break;

    case Screen::Sound:
      if (btnHash.press) {
        inbox.setSoundOn(!inbox.soundOn());
#if BUZZER_ENABLED
        if (inbox.soundOn()) tone(PIN_BUZZER, 2400, 150);
#endif
        dirty = true;
      }
      if (back) go(Screen::Home);
      break;

    case Screen::Signal:
    case Screen::Battery:
    case Screen::Device:
      if (back) go(Screen::Home);
      break;

    case Screen::Gps:
      if (btnHash.press && gpsInfo().state == GpsState::Fix) sendLocation();
      if (back) go(Screen::Home);
      break;

    case Screen::Restart:
      if (btnHash.press) {
        uiNotice(u8g2, "Restart", "Restarting...", "");
        delay(600);
        restartProgram();  // never returns
      }
      if (back) go(Screen::Home);
      break;
  }
}

// An unread message covers whatever is on screen until * dismisses it.
void handlePopup() {
  if (btnUp.press)   { popupScroll--; dirty = true; }
  if (btnDown.press) { popupScroll++; dirty = true; }
  if (btnStar.press) {
    btnStar.consume();
    int i = inbox.firstUnread();
    if (i >= 0) inbox.markRead(i);
    popupScroll = 0;
    dirty = true;
  }
}

void consumeAllButtons() {
  btnUp.consume();
  btnDown.consume();
  btnHash.consume();
  btnStar.consume();
}

// ---------------- drawing ----------------

int batteryMillivolts() {
#if BATTERY_ENABLED
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogRead(PIN_BATTERY);
  return (int)(sum / 8 * ADC_REF_MV * BATTERY_DIVIDER / 4095);
#else
  return 0;
#endif
}

void render() {
  if (popupShown) {
    int i = inbox.firstUnread();
    if (i >= 0) uiIncoming(u8g2, inbox.at(i), inbox.unreadCount() - 1, popupScroll);
    return;
  }
  switch (screen) {
    case Screen::Home:       uiHome(u8g2, card, slide); break;
    case Screen::SendMenu:   uiList(u8g2, "Send Message", MENU, MENU_COUNT, menuSel); break;
    case Screen::Keypad:
      uiKeypad(u8g2, customMsg, MSG_MAX_LEN, KEY_LABELS[currentKey],
               KEY_GROUPS[currentKey], cursorVisible);
      break;
    case Screen::SendStatus: uiSendStatus(u8g2, loraLink); break;
    case Screen::InboxList:  uiInbox(u8g2, inbox, inboxRow); break;
    case Screen::InboxView:
      if (inboxRow < inbox.count()) {
        uiMessage(u8g2, inbox.at(inbox.count() - 1 - inboxRow), inboxRow + 1,
                  inbox.count(), scroll);
      }
      break;
    case Screen::Signal:
      uiSignal(u8g2, heard, heardFrom, heardRssi, heardSnr10, (millis() - heardAt) / 1000);
      break;
    case Screen::Restart:    uiRestart(u8g2); break;
    case Screen::Gps:        uiGps(u8g2, gpsInfo()); break;
    case Screen::Battery:    uiBattery(u8g2, BATTERY_ENABLED, batteryMillivolts()); break;
    case Screen::Sound:      uiSound(u8g2, inbox.soundOn(), BUZZER_ENABLED); break;
    case Screen::Device:
      uiDevice(u8g2, myId, radioCode, sentCount, receivedCount, inbox.saveOk());
      break;
  }
}

// ---------------- setup and loop ----------------

// Every STM32 has a factory-unique serial number. Squeeze it into 16 bits.
uint16_t makeNodeId() {
  uint32_t words[3] = {HAL_GetUIDw0(), HAL_GetUIDw1(), HAL_GetUIDw2()};
  const uint8_t* p = (const uint8_t*)words;
  uint32_t h = 2166136261UL;  // FNV-1a hash
  for (size_t i = 0; i < sizeof(words); i++) h = (h ^ p[i]) * 16777619UL;
  uint16_t id = (uint16_t)(h ^ (h >> 16));
  return id == BROADCAST_ID ? 0 : id;
}

void setup() {
  Serial.setRx(PA10);
  Serial.setTx(PA9);
  Serial.begin(115200);
  pinMode(PIN_LED, OUTPUT);
  btnUp.begin(PIN_UP);
  btnDown.begin(PIN_DOWN);
  btnHash.begin(PIN_HASH);
  btnStar.begin(PIN_STAR);
#if BATTERY_ENABLED
  analogReadResolution(12);
  pinMode(PIN_BATTERY, INPUT_ANALOG);
#endif
  gpsBegin();
  delay(1500);

  u8g2.begin();
  for (int frame = 0; frame < SPLASH_FRAMES; frame++) {
    uiSplash(u8g2, frame);
    delay(60);
  }
  uiNotice(u8g2, "Starting", "radio init...", "");

  FlashDriver flash = {flashSlot, flashWrite};
  inbox.begin(flash);
  myId = makeNodeId();

  radio.setRfSwitchPins(PIN_RXEN, PIN_TXEN);
  radioCode = radio.begin(915.0, 125.0, 9, 7, RADIOLIB_SX126X_SYNC_WORD_PRIVATE, 10, 8, 0.0);

  uint16_t firstMsgId = 0;
  if (radioCode == RADIOLIB_ERR_NONE) {
    // random starting number, so messages sent after a reboot look new
    firstMsgId = (radio.randomByte() << 8) | radio.randomByte();
    randomSeed(((uint32_t)myId << 16) ^ firstMsgId ^ micros());
    radio.setPacketReceivedAction(onRadioInterrupt);
    radio.startReceive();
    Serial.println("radio init success");
  } else {
    Serial.print("radio init FAILED, code ");
    Serial.println(radioCode);
    char code[20];
    snprintf(code, sizeof(code), "error %d", radioCode);
    uiNotice(u8g2, "Radio FAILED", code, "Check the module");
    delay(3000);
  }
  Serial.print("node id ");
  Serial.println(myId, HEX);

  LinkHooks hooks = {radioTransmit, canStore, deliver, linkMillis, linkRandom};
  loraLink.begin(myId, firstMsgId, hooks);
}

void loop() {
  uint32_t now = millis();
  btnUp.update(now);
  btnDown.update(now);
  btnHash.update(now);
  btnStar.update(now);

  pollRadio();
  gpsPoll();

  // react when the outgoing message changes (new part, retry, result)
  static uint32_t lastSend = 0;
  uint32_t sendNow = ((uint32_t)loraLink.state() << 16) | (loraLink.fragment() << 8) |
                     loraLink.attempt();
  if (sendNow != lastSend) {
    bool justDelivered = loraLink.state() == SendState::Delivered &&
                         (lastSend >> 16) != (uint32_t)SendState::Delivered;
    if (justDelivered) {
      sentCount++;
      deliveredAt = millis();
    }
    lastSend = sendNow;
    if (screen == Screen::SendStatus) dirty = true;
  }

  // popup appearing or disappearing: held buttons must not carry over
  bool wantPopup = inbox.unreadCount() > 0;
  if (wantPopup != popupShown) {
    popupShown = wantPopup;
    consumeAllButtons();
    lastKeyPressed = -1;
    popupScroll = 0;
    dirty = true;
  }

  if (popupShown) handlePopup();
  else handleInput();

  // live screens refresh once a second
  if ((screen == Screen::Signal || screen == Screen::Battery || screen == Screen::Device ||
       screen == Screen::Gps) &&
      now - lastRefresh >= 1000) {
    lastRefresh = now;
    dirty = true;
  }

  if (ledSteps > 0 && now - ledTimer >= 120) {
    ledTimer = now;
    ledSteps--;
    digitalWrite(PIN_LED, ledSteps % 2);  // ends LOW (off)
  }

  // GPS wiring report on the USB serial port (no coordinates are printed)
  static uint32_t lastGpsReport = 0;
  if (now - lastGpsReport >= 5000) {
    lastGpsReport = now;
    GpsInfo g = gpsInfo();
    char line[160];
    snprintf(line, sizeof(line), "gps: state=%d bytes=%lu good=%lu sats=%d view=%d heard=%d best=%d",
             (int)g.state,
             (unsigned long)gpsBytes(), (unsigned long)gpsGoodSentences(), g.satellites,
             g.skyKnown ? g.inView : -1, g.heard, g.signal[0]);
    Serial.println(line);
  }

  if (dirty) {
    dirty = false;
    render();
    if (screen == Screen::Home && !popupShown && slide != 0) {  // next animation frame
      slide = slide > 0 ? max(0, slide - 11) : min(0, slide + 11);
      dirty = true;
    }
  }

  loraLink.tick();
  delay(2);
}

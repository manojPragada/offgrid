// Debounced buttons that report events instead of raw pin levels.
//
//   press     - true for one loop when the button goes down
//   click     - true for one loop when it is released after a SHORT press
//   longPress - true for one loop once it has been held for LONG_PRESS_MS
//
// consume() means "this press has been used". Its release will not also
// count as a click. This stops one press from acting on two screens.
#pragma once
#include <Arduino.h>

constexpr uint32_t DEBOUNCE_MS = 25;
constexpr uint32_t LONG_PRESS_MS = 600;

struct Button {
  uint32_t pin = 0;
  bool down = false;
  bool lastRaw = false;
  bool consumed = false;
  uint32_t changedAt = 0;
  uint32_t pressedAt = 0;
  bool press = false, click = false, longPress = false;

  void begin(uint32_t p) {
    pin = p;
    pinMode(pin, INPUT_PULLUP);
  }

  void update(uint32_t now) {
    press = click = longPress = false;

    bool raw = digitalRead(pin) == LOW;
    if (raw != lastRaw) {
      lastRaw = raw;
      changedAt = now;
    }

    // accept a change only after the pin has been steady for a moment
    if (raw != down && now - changedAt >= DEBOUNCE_MS) {
      down = raw;
      if (down) {
        press = true;
        pressedAt = now;
        consumed = false;
      } else if (!consumed) {
        click = true;
      }
    }

    if (down && !consumed && now - pressedAt >= LONG_PRESS_MS) {
      longPress = true;
      consumed = true;
    }
  }

  void consume() {
    consumed = true;
    press = click = longPress = false;
  }
};

// The inbox, saved to flash so it survives a reset or power loss.
//
// Flash can only be erased a whole page at a time and each page survives
// about 10,000 erases. So every save goes to the NEXT of several slots:
// wear is spread out, and if power dies mid-save the previous slot is
// still intact. A checksum (CRC) tells us which slots are good.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "link.h"

constexpr uint8_t INBOX_CAP = 10;
constexpr uint8_t STORE_SLOTS = 4;
constexpr size_t STORE_SLOT_SIZE = 2048;  // two 1 KB flash pages

struct Message {
  uint16_t from;
  int16_t rssi;
  uint8_t unread;
  char text[MSG_MAX_LEN + 1];
};

struct Snapshot {
  uint32_t magic;
  uint32_t seq;      // higher = newer
  uint8_t count;
  uint8_t soundOn;
  uint16_t reserved;
  Message items[INBOX_CAP];  // oldest first
  uint32_t crc;              // must stay the last field
};
static_assert(sizeof(Snapshot) <= STORE_SLOT_SIZE, "inbox does not fit a slot");

struct FlashDriver {
  const uint8_t* (*slot)(uint8_t index);  // where a slot can be read
  bool (*write)(uint8_t index, const uint8_t* data, size_t len);  // erase + write
};

class Inbox {
 public:
  void begin(const FlashDriver& flash);

  uint8_t count() const { return data_.count; }
  const Message& at(uint8_t i) const { return data_.items[i]; }
  uint8_t unreadCount() const;
  int firstUnread() const;  // oldest unread, or -1

  bool canAccept() const;   // free space, or an old read message to drop
  bool add(uint16_t from, const char* text, int16_t rssi);
  void markRead(uint8_t i);
  void remove(uint8_t i);

  bool soundOn() const { return data_.soundOn != 0; }
  void setSoundOn(bool on);

  bool saveOk() const { return saveOk_; }

 private:
  void save();
  void drop(uint8_t i);

  FlashDriver flash_{};
  Snapshot data_{};
  bool saveOk_ = true;
};

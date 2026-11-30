#include "inbox.h"
#include <string.h>

static constexpr uint32_t STORE_MAGIC = 0x494E4231;  // "INB1"

static uint32_t crc32(const uint8_t* p, size_t n) {
  uint32_t crc = 0xFFFFFFFF;
  while (n--) {
    crc ^= *p++;
    for (int i = 0; i < 8; i++) crc = (crc >> 1) ^ (0xEDB88320 & (0 - (crc & 1)));
  }
  return ~crc;
}

static uint32_t checksum(const Snapshot& s) {
  return crc32((const uint8_t*)&s, offsetof(Snapshot, crc));
}

void Inbox::begin(const FlashDriver& flash) {
  flash_ = flash;
  memset(&data_, 0, sizeof(data_));
  data_.magic = STORE_MAGIC;
  data_.soundOn = 1;

  // load the newest slot that passes its checks
  bool found = false;
  uint32_t bestSeq = 0;
  for (uint8_t i = 0; i < STORE_SLOTS; i++) {
    Snapshot s;
    memcpy(&s, flash_.slot(i), sizeof(s));
    if (s.magic != STORE_MAGIC || s.count > INBOX_CAP || s.crc != checksum(s)) continue;
    if (!found || s.seq > bestSeq) {
      found = true;
      bestSeq = s.seq;
      data_ = s;
    }
  }
}

void Inbox::save() {
  data_.seq++;
  data_.crc = checksum(data_);
  uint8_t slot = data_.seq % STORE_SLOTS;
  saveOk_ = flash_.write(slot, (const uint8_t*)&data_, sizeof(data_)) &&
            memcmp(flash_.slot(slot), &data_, sizeof(data_)) == 0;
}

uint8_t Inbox::unreadCount() const {
  uint8_t n = 0;
  for (uint8_t i = 0; i < data_.count; i++) n += data_.items[i].unread ? 1 : 0;
  return n;
}

int Inbox::firstUnread() const {
  for (uint8_t i = 0; i < data_.count; i++) {
    if (data_.items[i].unread) return i;
  }
  return -1;
}

bool Inbox::canAccept() const {
  return data_.count < INBOX_CAP || unreadCount() < data_.count;
}

void Inbox::drop(uint8_t i) {
  memmove(&data_.items[i], &data_.items[i + 1], (data_.count - i - 1) * sizeof(Message));
  data_.count--;
  memset(&data_.items[data_.count], 0, sizeof(Message));
}

bool Inbox::add(uint16_t from, const char* text, int16_t rssi) {
  if (!canAccept()) return false;
  if (data_.count == INBOX_CAP) {  // full: throw away the oldest READ one
    for (uint8_t i = 0; i < data_.count; i++) {
      if (!data_.items[i].unread) {
        drop(i);
        break;
      }
    }
  }
  Message& m = data_.items[data_.count++];
  memset(&m, 0, sizeof(m));
  m.from = from;
  m.rssi = rssi;
  m.unread = 1;
  strncpy(m.text, text, MSG_MAX_LEN);
  save();
  return true;
}

void Inbox::markRead(uint8_t i) {
  if (i >= data_.count || !data_.items[i].unread) return;
  data_.items[i].unread = 0;
  save();
}

void Inbox::remove(uint8_t i) {
  if (i >= data_.count) return;
  drop(i);
  save();
}

void Inbox::setSoundOn(bool on) {
  data_.soundOn = on ? 1 : 0;
  save();
}

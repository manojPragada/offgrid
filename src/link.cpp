#include "link.h"
#include <string.h>

static void put16(uint8_t* p, uint16_t v) {
  p[0] = v >> 8;
  p[1] = v & 0xFF;
}

static uint16_t get16(const uint8_t* p) {
  return (uint16_t)((p[0] << 8) | p[1]);
}

void Link::begin(uint16_t myId, uint16_t firstMsgId, const LinkHooks& hooks) {
  myId_ = myId;
  nextMsgId_ = firstMsgId;
  hooks_ = hooks;
}

// ---------------- sending ----------------

bool Link::send(const char* text) {
  if (state_ == SendState::Sending) return false;

  size_t len = strlen(text);
  if (len == 0) return false;
  if (len > MSG_MAX_LEN) len = MSG_MAX_LEN;

  memmove(out_, text, len);
  out_[len] = '\0';
  outLen_ = len;
  outId_ = nextMsgId_++;
  fragCount_ = (uint8_t)((len + FRAG_LEN - 1) / FRAG_LEN);
  startSending();
  return true;
}

void Link::retry() {
  if (state_ == SendState::Failed) startSending();
}

void Link::startSending() {
  frag_ = 0;
  attempt_ = 0;
  awaitingAck_ = false;
  radioError_ = false;
  timer_ = hooks_.millis();
  state_ = SendState::Sending;
}

void Link::cancel() {
  state_ = SendState::Idle;
}

void Link::tick() {
  if (state_ != SendState::Sending) return;

  uint32_t now = hooks_.millis();
  if ((int32_t)(now - timer_) < 0) return;  // still waiting

  if (awaitingAck_) {  // the ACK did not arrive in time
    awaitingAck_ = false;
    if (attempt_ >= MAX_ATTEMPTS) {
      state_ = SendState::Failed;
    } else {
      timer_ = now + hooks_.random(RETRY_JITTER_MS);
    }
    return;
  }

  attempt_++;
  sendFragment();
}

void Link::sendFragment() {
  uint8_t packet[PACKET_MAX];
  size_t offset = (size_t)frag_ * FRAG_LEN;
  size_t n = outLen_ - offset;
  if (n > FRAG_LEN) n = FRAG_LEN;

  packet[0] = PACKET_MAGIC;
  packet[1] = TYPE_DATA;
  put16(packet + 2, myId_);
  put16(packet + 4, BROADCAST_ID);
  put16(packet + 6, outId_);
  packet[8] = frag_;
  packet[9] = fragCount_;
  memcpy(packet + HEADER_LEN, out_ + offset, n);

  if (!hooks_.transmit(packet, HEADER_LEN + n)) {
    radioError_ = true;
    state_ = SendState::Failed;
    return;
  }
  awaitingAck_ = true;
  timer_ = hooks_.millis() + ACK_TIMEOUT_MS;  // counted from END of transmit
}

void Link::handleAck(const uint8_t* data) {
  if (get16(data + 4) != myId_) return;
  if (get16(data + 6) != outId_ || data[8] != frag_) return;

  bool lastFragment = (frag_ + 1 == fragCount_);

  // a very late ACK for the final piece still means the message landed
  if (state_ == SendState::Failed && lastFragment && !radioError_) {
    state_ = SendState::Delivered;
    return;
  }
  if (state_ != SendState::Sending) return;

  if (lastFragment) {
    state_ = SendState::Delivered;
    return;
  }
  frag_++;
  attempt_ = 0;
  awaitingAck_ = false;
  timer_ = hooks_.millis() + NEXT_FRAG_GAP_MS;
}

// ---------------- receiving ----------------

bool Link::onPacket(const uint8_t* data, size_t len, int16_t rssi) {
  if (len < HEADER_LEN || len > PACKET_MAX) return false;
  if (data[0] != PACKET_MAGIC) return false;

  uint8_t index = data[8], count = data[9];
  if (count == 0 || count > MAX_FRAGS || index >= count) return false;

  if (data[1] == TYPE_ACK) {
    if (len != HEADER_LEN) return false;
    handleAck(data);
    return true;
  }
  if (data[1] == TYPE_DATA) {
    size_t n = len - HEADER_LEN;
    bool last = (index + 1 == count);
    if (n == 0) return false;
    if (!last && n != FRAG_LEN) return false;
    if ((size_t)index * FRAG_LEN + n > MSG_MAX_LEN) return false;
    handleData(data, len, rssi);
    return true;
  }
  return false;
}

void Link::handleData(const uint8_t* data, size_t len, int16_t rssi) {
  uint16_t from = get16(data + 2);
  uint16_t to = get16(data + 4);
  uint16_t msgId = get16(data + 6);
  uint8_t index = data[8], count = data[9];

  if (to != myId_ && to != BROADCAST_ID) return;

  if (wasRecentlyReceived(from, msgId)) {  // our ACK got lost: ACK again
    sendAck(from, msgId, index, count);
    return;
  }

  uint32_t now = hooks_.millis();
  if (in_.active && (in_.from != from || in_.msgId != msgId)) {
    // busy with someone else's message: stay silent, they will retry
    if (in_.from != from && now - in_.lastAt < REASSEMBLY_TIMEOUT_MS) return;
    in_.active = false;
  }

  if (!in_.active) {
    if (!hooks_.canStore()) return;  // inbox full: sender sees "no reply"
    in_.active = true;
    in_.from = from;
    in_.msgId = msgId;
    in_.count = count;
    in_.mask = 0;
    in_.totalLen = 0;
  }
  if (count != in_.count) return;

  size_t offset = (size_t)index * FRAG_LEN;
  size_t n = len - HEADER_LEN;
  for (size_t i = 0; i < n; i++) {
    char c = (char)data[HEADER_LEN + i];
    in_.text[offset + i] = (c >= 32 && c <= 126) ? c : '?';  // printable only
  }
  if (index + 1 == count) in_.totalLen = offset + n;
  in_.mask |= (uint8_t)(1u << index);
  in_.lastAt = now;

  if (in_.mask == (uint8_t)((1u << count) - 1)) {  // every piece is here
    in_.text[in_.totalLen] = '\0';
    // store FIRST, ACK second: "delivered" should mean it was saved
    if (!hooks_.deliver(from, in_.text, rssi)) return;
    rememberReceived(from, msgId);
    in_.active = false;
  }
  sendAck(from, msgId, index, count);
}

void Link::sendAck(uint16_t to, uint16_t msgId, uint8_t index, uint8_t count) {
  uint8_t packet[HEADER_LEN];
  packet[0] = PACKET_MAGIC;
  packet[1] = TYPE_ACK;
  put16(packet + 2, myId_);
  put16(packet + 4, to);
  put16(packet + 6, msgId);
  packet[8] = index;
  packet[9] = count;
  hooks_.transmit(packet, HEADER_LEN);
}

bool Link::wasRecentlyReceived(uint16_t from, uint16_t msgId) const {
  for (const Seen& s : recent_) {
    if (s.used && s.from == from && s.msgId == msgId) return true;
  }
  return false;
}

void Link::rememberReceived(uint16_t from, uint16_t msgId) {
  recent_[recentNext_] = {true, from, msgId};
  recentNext_ = (recentNext_ + 1) % RECENT_COUNT;
}

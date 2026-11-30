// Messaging protocol: sender ID, ACK + retries, and fragments.
//
// This file knows nothing about RadioLib or the screen. It talks to the
// outside world through the functions in LinkHooks.
//
// Packet layout (binary, multi-byte numbers are high byte first):
//
//   0      1      2-3    4-5    6-7     8          9          10...
//   magic  type   from   to     msg id  frag index frag count payload
//
// A long message is cut into FRAG_LEN pieces. The sender sends one piece,
// waits for its ACK, then sends the next ("stop and wait").
//
// NOT ENCRYPTED YET: anyone with a LoRa radio on the same settings can read it.
#pragma once
#include <stddef.h>
#include <stdint.h>

constexpr size_t MSG_MAX_LEN = 160;
constexpr size_t FRAG_LEN = 48;
constexpr uint8_t MAX_FRAGS = (MSG_MAX_LEN + FRAG_LEN - 1) / FRAG_LEN;
constexpr size_t HEADER_LEN = 10;
constexpr size_t PACKET_MAX = HEADER_LEN + FRAG_LEN;

constexpr uint8_t PACKET_MAGIC = 0xC5;
constexpr uint8_t TYPE_DATA = 1;
constexpr uint8_t TYPE_ACK = 2;
constexpr uint16_t BROADCAST_ID = 0xFFFF;

constexpr uint8_t MAX_ATTEMPTS = 4;            // 1 try + 3 retries, per fragment
constexpr uint32_t ACK_TIMEOUT_MS = 900;
constexpr uint32_t RETRY_JITTER_MS = 600;      // random wait, so two senders un-collide
constexpr uint32_t NEXT_FRAG_GAP_MS = 40;
constexpr uint32_t REASSEMBLY_TIMEOUT_MS = 20000;
constexpr uint8_t RECENT_COUNT = 8;

struct LinkHooks {
  // Send one packet and go back to listening. false = radio error.
  bool (*transmit)(const uint8_t* data, size_t len);
  // Is there room for another incoming message?
  bool (*canStore)();
  // Store a complete message. false = refused, so no ACK is sent.
  bool (*deliver)(uint16_t from, const char* text, int16_t rssi);
  uint32_t (*millis)();
  uint32_t (*random)(uint32_t below);
};

enum class SendState : uint8_t { Idle, Sending, Delivered, Failed };

class Link {
 public:
  void begin(uint16_t myId, uint16_t firstMsgId, const LinkHooks& hooks);

  bool send(const char* text);   // start a new message
  void retry();                  // resend the failed one with the SAME id
  void cancel();
  void tick();                   // call every loop
  // returns true if the bytes were a well-formed packet of ours
  bool onPacket(const uint8_t* data, size_t len, int16_t rssi);

  SendState state() const { return state_; }
  uint8_t fragment() const { return frag_; }
  uint8_t fragmentCount() const { return fragCount_; }
  uint8_t attempt() const { return attempt_; }
  bool radioError() const { return radioError_; }
  const char* outgoing() const { return out_; }

 private:
  void startSending();
  void sendFragment();
  void sendAck(uint16_t to, uint16_t msgId, uint8_t index, uint8_t count);
  void handleData(const uint8_t* data, size_t len, int16_t rssi);
  void handleAck(const uint8_t* data);
  bool wasRecentlyReceived(uint16_t from, uint16_t msgId) const;
  void rememberReceived(uint16_t from, uint16_t msgId);

  LinkHooks hooks_{};
  uint16_t myId_ = 0;
  uint16_t nextMsgId_ = 0;

  // outgoing
  char out_[MSG_MAX_LEN + 1] = "";
  size_t outLen_ = 0;
  uint16_t outId_ = 0;
  uint8_t frag_ = 0, fragCount_ = 0, attempt_ = 0;
  bool awaitingAck_ = false;
  bool radioError_ = false;
  uint32_t timer_ = 0;
  SendState state_ = SendState::Idle;

  // incoming message being rebuilt from fragments
  struct {
    bool active = false;
    uint16_t from = 0, msgId = 0;
    uint8_t count = 0, mask = 0;
    size_t totalLen = 0;
    uint32_t lastAt = 0;
    char text[MSG_MAX_LEN + 1];
  } in_;

  // recently completed messages, so a resend is ACKed but not stored twice
  struct Seen { bool used; uint16_t from, msgId; };
  Seen recent_[RECENT_COUNT] = {};
  uint8_t recentNext_ = 0;
};

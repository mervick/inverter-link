#pragma once
#include <stdint.h>

namespace ats {
enum class Kind : uint8_t { Activate = 1, Ack = 2, Probe = 3, ProbeAck = 4 };
enum class Result : uint8_t { None = 0, Accepted = 1, Duplicate = 2, DryRun = 3 };
enum class Role : uint8_t { Station, Receiver };

struct Packet {
  uint32_t magic;
  uint8_t version;
  Kind kind;
  Result result;
  uint8_t reserved;
  uint64_t event;
};
static_assert(sizeof(Packet) == 16, "Unexpected ESP-NOW packet layout");
constexpr uint32_t MAGIC = 0x494C4154; // Inverter Link ATS
constexpr uint8_t VERSION = 1;

inline Packet request(uint64_t event) {
  return {MAGIC, VERSION, Kind::Activate, Result::None, 0, event};
}
inline Packet ack(uint64_t event, Result result) {
  return {MAGIC, VERSION, Kind::Ack, result, 0, event};
}
inline bool valid(const Packet &p) {
  if (p.magic != MAGIC || p.version != VERSION || p.reserved != 0 || p.event == 0) return false;
#ifdef ATS_DEBUG_PROBE
  if (p.kind == Kind::Probe || p.kind == Kind::ProbeAck) return p.result == Result::None;
#endif
  if (p.kind == Kind::Activate) return p.result == Result::None;
  return p.kind == Kind::Ack &&
         (p.result == Result::Accepted || p.result == Result::Duplicate || p.result == Result::DryRun);
}
inline bool matchingAck(const Packet &p, uint64_t event) {
  return valid(p) && p.kind == Kind::Ack && p.event == event;
}

bool begin(Role role);
bool send(const Packet &packet);
bool receive(Packet &packet);
void end();
#ifdef ATS_DEBUG_PROBE
// Debug-only radio channel change; encrypted peer uses the current channel.
bool debugSetChannel(uint8_t channel);
bool debugSetPower(uint8_t dbm);
#endif
}

#include <assert.h>
#include "ats_link.h"

int main() {
  assert(ats::valid(ats::request(42)));
  assert(!ats::valid(ats::request(0)));
  assert(ats::matchingAck(ats::ack(42, ats::Result::DryRun), 42));
  assert(!ats::matchingAck(ats::ack(42, ats::Result::DryRun), 43));
  auto probe = ats::Packet{ats::MAGIC, ats::VERSION, ats::Kind::Probe, ats::Result::None, 0, 42};
  auto reply = probe;
  reply.kind = ats::Kind::ProbeAck;
  // Bench probes must never be interpreted as relay activation or its ACK.
  assert(probe.kind != ats::Kind::Activate);
  assert(!ats::matchingAck(reply, 42));
#ifdef ATS_DEBUG_PROBE
  assert(ats::valid(probe));
  assert(ats::valid(reply));
#else
  assert(!ats::valid(probe));
  assert(!ats::valid(reply));
#endif
  probe.reserved = 1;
  assert(!ats::valid(probe));
  reply.event = 0;
  assert(!ats::valid(reply));
  reply.event = 42;
  reply.result = ats::Result::Accepted;
  assert(!ats::valid(reply));
}

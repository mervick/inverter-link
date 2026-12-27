"""Host simulations of the actual firmware with a fake clock, GPIO and link."""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]

STUBS = {
    'Arduino.h': '''#pragma once
#include <cstdint>
#include <cassert>
#include <vector>
#include <utility>
constexpr int INPUT=0, OUTPUT=1, HIGH=1;
inline uint32_t clockMs=0;
inline int pinModeValue=-1, pinLevel=-1, activations=0;
inline uint64_t wakeUs=0;
inline bool linkEnded=false;
inline std::vector<std::pair<uint32_t, int>> actions;
inline uint32_t millis() { return clockMs; }
inline void delay(uint32_t ms) { clockMs+=ms; }
inline void pinMode(int, int mode) {
  pinModeValue=mode;
  if (mode==OUTPUT) ++activations;
}
inline void digitalWrite(int, int level) { pinLevel=level; }
#define ESP_ERROR_CHECK(expr) assert((expr)==0)
''',
    'driver/gpio.h': '''#pragma once
using gpio_num_t=int;
inline void gpio_hold_dis(int) {}
inline void gpio_hold_en(int) { actions.push_back({clockMs, 4}); }
inline void gpio_deep_sleep_hold_dis() {}
inline void gpio_deep_sleep_hold_en() {}
''',
    'esp_sleep.h': '''#pragma once
constexpr int ESP_SLEEP_WAKEUP_ALL=0;
struct Slept {};
inline void esp_sleep_disable_wakeup_source(int) { wakeUs=0; }
inline int esp_sleep_enable_timer_wakeup(uint64_t us) { wakeUs=us; return 0; }
inline void esp_deep_sleep_start() { throw Slept{}; }
''',
    'esp_system.h': '#pragma once\ninline unsigned esp_random() { return 42; }\n',
    'SPI.h': '''#pragma once
struct FakeSPI { void end() { actions.push_back({clockMs, 3}); } };
inline FakeSPI SPI;
''',
    'board_pins.h': '#pragma once\nconstexpr int PIN_CC1101_GDO0=2, PIN_CC1101_CS=4;\n',
    'inverter_transmitter.h': '''#pragma once
enum class InverterCommand { On };
inline int16_t transmitInverterCommand(InverterCommand) {
  actions.push_back({clockMs, 1}); delay(100); return 0;
}
''',
    'radio_device.h': '''#pragma once
constexpr int RADIOLIB_ERR_NONE=0;
inline int radioInit=0;
inline int16_t initializeRadio() { return radioInit; }
struct FakeRadio { int16_t sleep() { actions.push_back({clockMs, 2}); return 0; } };
inline FakeRadio radio;
''',
    # Avoid reading private pairing keys in host tests.
    'ats_config.h': '''#pragma once
namespace ats_config {
constexpr bool configured=true, relayEnabled=true;
constexpr int relayPin=4, relayOnLevel=1;
constexpr uint32_t pulseMs=10000;
}
''',
}

RECEIVER = r'''
#include "Arduino.h"
#include "ats_link.h"
inline std::vector<ats::Packet> replies;
namespace ats {
bool begin(Role) { delay(500); return true; }
bool send(const Packet &p) { replies.push_back(p); return true; }
bool receive(Packet &) { return false; }
void end() { linkEnded=true; }
}
#include "src/ats/main.cpp"
void expectSleep() {
  try { loop(); assert(false); } catch (Slept &) {}
  assert(wakeUs==30000000 && linkEnded && pinModeValue==INPUT);
}
int main() {
  setup();
  assert(pinModeValue==INPUT && activations==0);
  clockMs=1999; loop(); // Full 1.5 seconds AFTER the 500 ms radio setup.
  expectSleep();
  // Model a fresh boot after timer wake: ordinary globals are reinitialized.
  eventActive=false; linkEnded=false; setup();
  clockMs=listeningAt+1499;
  handleRequest(ats::request(42));
  const auto first=acceptedAt;
  assert(pinModeValue==OUTPUT && pinLevel==HIGH && activations==1);
  assert(replies.back().event==42);
  clockMs=first+9000;
  handleRequest(ats::request(42));
  handleRequest(ats::request(99)); // Every request gets its own matching ACK.
  assert(acceptedAt==first && activations==1 && replies.back().event==99);
  clockMs=first+9999; loop(); expectSleep();
  eventActive=false; linkEnded=false; setup();
  handleRequest(ats::request(42)); // Same event after sleep MAY pulse again.
  assert(activations==2);
}
'''

SENDER = r'''
#include "Arduino.h"
#include "ats_link.h"
#include <limits>
inline std::vector<uint32_t> sends;
inline uint64_t sentEvent=0;
inline int ackAfter=-1;
inline bool setupOK=true;
namespace ats {
bool begin(Role) { delay(500); return setupOK; }
bool send(const Packet &p) {
  sends.push_back(millis());
  assert(!sentEvent || sentEvent==p.event);
  sentEvent=p.event; return true;
}
bool receive(Packet &p) {
  if (sends.empty() || ackAfter<0) return false;
  if (uint32_t(millis()-sends.front()) < unsigned(ackAfter)) return false;
  p=ack(sentEvent, Result::Accepted); return true;
}
void end() { linkEnded=true; }
}
#include "src/autostart-ats/notify.cpp"
void reset(uint32_t start) {
  clockMs=start; sends.clear(); sentEvent=0; linkEnded=false;
}
int main() {
  for (auto start : {uint32_t(0), std::numeric_limits<uint32_t>::max()-10000}) {
    reset(start); ackAfter=-1; notifyAts();
    assert(sends.size()==600 && linkEnded);
    assert(uint32_t(millis()-sends.front())==180000);
    for (unsigned i=1; i<sends.size(); ++i)
      assert(uint32_t(sends[i]-sends[i-1])==300);
  }
  reset(0); ackAfter=125000; notifyAts();
  assert(linkEnded && millis()-sends.front()==125000);
  reset(0); ackAfter=1; notifyAts(); assert(sends.size()==1 && linkEnded);
  reset(0); setupOK=false; notifyAts(); assert(sends.empty() && linkEnded);
}
'''

STATION = r'''
#include "Arduino.h"
#include "src/autostart/main.cpp"
void notifyAts() {
  assert(actions.back().second==4); // SPI off and CSN held before ESP-NOW.
  actions.push_back({clockMs, 5});
}
int main() {
  try { setup(); assert(false); } catch (Slept &) {}
#ifdef AUTOSTART_WITH_ATS
  const std::vector<std::pair<uint32_t,int>> expected = {
    {0,1}, {1100,1}, {2200,1}, {2300,2}, {2300,3}, {2300,4}, {3300,5}};
#else
  const std::vector<std::pair<uint32_t,int>> expected = {
    {0,1}, {3100,1}, {3200,2}, {3200,3}, {3200,4}};
#endif
  assert(actions==expected && wakeUs==0);
  actions.clear(); radioInit=-1;
  try { setup(); assert(false); } catch (Slept &) {}
  assert(actions.size()==2 && actions[0].second==3 && actions[1].second==4);
}
'''


class FirmwareTests(unittest.TestCase):
    def simulate(self, source, *flags):
        with tempfile.TemporaryDirectory() as tmp:
            folder = pathlib.Path(tmp)
            for name, content in STUBS.items():
                target = folder / name
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_text(content)
            (folder / 'check.cpp').write_text(source)
            subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            *flags, '-I', tmp, '-I', str(ROOT),
                            '-I', str(ROOT / 'include'), str(folder / 'check.cpp'),
                            '-o', str(folder / 'check')], check=True, capture_output=True)
            subprocess.run([str(folder / 'check')], check=True, capture_output=True)

    def test_receiver_windows_and_repeated_pulse(self):
        self.simulate(RECEIVER)

    def test_sender_timeout_ack_and_clock_wrap(self):
        self.simulate(SENDER)

    def test_paired_station_sequence_and_radio_sleep(self):
        self.simulate(STATION, '-DAUTOSTART_WITH_ATS')

    def test_standalone_station_unchanged(self):
        self.simulate(STATION)

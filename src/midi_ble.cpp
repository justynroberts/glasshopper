// MIT License - Copyright (c) fintonlabs.com
#include "midi_ble.h"

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>

#include "ble_midi_codec.h"

namespace ble {
namespace {

const NimBLEUUID kService("03B80E5A-EDE8-4B33-A751-6CE34EC4C700");
const NimBLEUUID kCharacteristic("7772E5DB-3868-4112-A1A9-F2669D106BF3");
constexpr uint32_t kScanMs = 5000, kRetryMs = 5000;

struct Msg {
  uint8_t d[3];
  uint8_t len;
  uint16_t ms;
};
struct Device {
  NimBLEAddress address;
  char name[20];
};

TaskHandle_t s_task = nullptr;
QueueHandle_t s_out = nullptr, s_in = nullptr;
Device s_found[kMaxDevices], s_saved;
volatile int s_count = 0;
volatile bool s_on = false, s_hasSaved = false, s_wantSave = false;
volatile bool s_scanReq = false, s_forgetReq = false, s_connectReq = false;
volatile State s_state = State::Off;
volatile uint32_t s_changes = 0, s_sent = 0, s_dropped = 0;
bool s_radio = false;
NimBLEClient *s_client = nullptr;
NimBLERemoteCharacteristic *s_chr = nullptr;
uint32_t s_triedAt = 0;

void bump() { s_changes = s_changes + 1; }
void setState(State s) {
  s_state = s;
  bump();
}

class ScanCallbacks : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice *d) override {
    if (!d->isAdvertisingService(kService)) return;
    const std::string name = d->getName();
    int i = 0;
    while (i < s_count && s_found[i].address != d->getAddress()) ++i;
    if (i == kMaxDevices) return;
    s_found[i].address = d->getAddress();
    if (!name.empty() || i == s_count) {
      snprintf(s_found[i].name, sizeof(s_found[i].name), "%s", name.empty() ? "unnamed" : name.c_str());
    }
    if (i == s_count) s_count = i + 1;
    bump();
  }
} s_scanCallbacks;

void onNotify(NimBLERemoteCharacteristic *, uint8_t *data, size_t len, bool) {
  ble_midi::parse(data, len, [](const uint8_t *m, uint8_t n) {
    uint8_t msg[3] = {m[0], uint8_t(n > 1 ? m[1] : 0), uint8_t(n > 2 ? m[2] : 0)};
    xQueueSend(s_in, msg, 0);
  });
}

bool openConnection() {
  if (!s_client) {
    s_client = NimBLEDevice::createClient();
    s_client->setConnectTimeout(3000);
    s_client->setConnectionParams(6, 12, 0, 200);  // 7.5 to 15 ms between packets
  }
  if (!s_client->connect(s_saved.address)) return false;
  NimBLERemoteService *service = s_client->getService(kService);
  s_chr = service ? service->getCharacteristic(kCharacteristic) : nullptr;
  if (!s_chr) {
    s_client->disconnect();
    return false;
  }
  s_chr->readValue();  // the BLE MIDI spec asks for this; it also triggers pairing where needed
  if (s_chr->canNotify()) s_chr->subscribe(true, onNotify);
  return true;
}

void close() {
  s_chr = nullptr;
  if (s_client && s_client->isConnected()) s_client->disconnect();
}

// Send everything queued, as few packets as possible.
void sendQueued(Msg m) {
  ble_midi::Packer packer(std::min<int>(s_client->getMTU() - 3, 128));
  auto flush = [&] {
    if (!packer.size()) return;
    bool ok = false;
    for (int i = 0; i < 10 && !ok && s_client->isConnected(); ++i) {
      ok = s_chr->writeValue(packer.data(), packer.size(), false);
      if (!ok) vTaskDelay(pdMS_TO_TICKS(3));  // out of radio buffers
    }
    if (ok) s_sent = s_sent + packer.messages();
    else s_dropped = s_dropped + packer.messages();
    packer.clear();
  };
  do {
    if (!packer.add(m.d, m.len, m.ms)) {
      flush();
      packer.add(m.d, m.len, m.ms);
    }
  } while (xQueueReceive(s_out, &m, 0) == pdTRUE);
  flush();
}

void task(void *) {
  for (;;) {
    Msg m;
    const bool got = xQueueReceive(s_out, &m, pdMS_TO_TICKS(50)) == pdTRUE;
    const bool linked = s_chr && s_client && s_client->isConnected();
    if (got && linked) sendQueued(m);
    if (s_state == State::Connected && !linked) {  // lost: try again soon
      s_chr = nullptr;
      s_triedAt = millis();
      setState(State::Idle);
    }

    if (!s_on) {
      if (s_state != State::Off) {
        if (s_radio) NimBLEDevice::getScan()->stop();
        close();
        setState(State::Off);
      }
      continue;
    }
    if (!s_radio) {
      NimBLEDevice::init("Glasshopper");
      NimBLEDevice::setMTU(185);
      NimBLEDevice::setSecurityAuth(true, false, true);
      NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
      NimBLEScan *scan = NimBLEDevice::getScan();
      scan->setScanCallbacks(&s_scanCallbacks);
      scan->setActiveScan(true);  // names often come in the scan response
      scan->setInterval(100);
      scan->setWindow(60);
      s_radio = true;
    }
    if (s_state == State::Off) setState(State::Idle);

    if (s_forgetReq) {
      s_forgetReq = false;
      close();
      s_hasSaved = false;
      s_saved.name[0] = 0;
      s_wantSave = true;
      setState(State::Idle);
    }
    if (s_scanReq) {
      s_scanReq = false;
      if (s_state != State::Scanning) {
        s_count = 0;
        if (NimBLEDevice::getScan()->start(kScanMs, false)) setState(State::Scanning);
      }
    }
    if (s_state == State::Scanning && !NimBLEDevice::getScan()->isScanning()) setState(State::Idle);

    const bool retry = s_hasSaved && s_state == State::Idle && millis() - s_triedAt > kRetryMs;
    if (s_connectReq || retry) {
      const bool asked = s_connectReq;
      s_connectReq = false;
      NimBLEDevice::getScan()->stop();
      if (asked) close();
      setState(State::Connecting);
      const bool ok = openConnection();
      s_triedAt = millis();
      if (ok) xQueueReset(s_out);  // nothing stale
      setState(ok ? State::Connected : State::Idle);
    }
  }
}

void startTask() {
  if (s_task) return;
  s_out = xQueueCreate(128, sizeof(Msg));
  s_in = xQueueCreate(64, 3);
  xTaskCreatePinnedToCore(task, "blemidi", 6144, nullptr, 4, &s_task, 1);
}

}  // namespace

void begin() {
  Preferences prefs;
  if (!prefs.begin("ble", true)) return;  // never used
  uint8_t a[7];
  if (prefs.getBytes("addr", a, sizeof(a)) == sizeof(a)) {
    s_saved.address = NimBLEAddress(a, a[6]);
    prefs.getString("name", s_saved.name, sizeof(s_saved.name));
    s_hasSaved = true;
  }
  const bool on = prefs.getBool("on", false);
  prefs.end();
  if (on) {
    startTask();
    s_triedAt = millis() - kRetryMs;
    s_on = true;
  }
}

void setOn(bool on) {
  startTask();
  s_on = on;
  s_triedAt = millis() - kRetryMs;
  s_wantSave = true;
  bump();
}
bool on() { return s_on; }
State state() { return s_state; }
void scan() { s_scanReq = true; }
int deviceCount() { return s_count; }
const char *deviceName(int i) { return s_found[i].name; }
void connect(int i) {
  if (i >= s_count) return;
  s_saved = s_found[i];
  s_hasSaved = true;
  s_wantSave = true;
  s_connectReq = true;
}
void forget() { s_forgetReq = true; }
const char *currentName() { return s_hasSaved ? s_saved.name : ""; }
uint32_t changes() { return s_changes; }

void service(bool playing) {
  if (!s_wantSave || playing) return;
  s_wantSave = false;
  Preferences prefs;
  if (!prefs.begin("ble", false)) return;
  prefs.putBool("on", s_on);
  if (s_hasSaved) {
    uint8_t a[7];
    memcpy(a, s_saved.address.getVal(), 6);
    a[6] = s_saved.address.getType();
    prefs.putBytes("addr", a, sizeof(a));
    prefs.putString("name", s_saved.name);
  } else {
    prefs.remove("addr");
  }
  prefs.end();
}

void send(const uint8_t *msg, uint8_t len) {
  if (s_state != State::Connected || len == 0 || len > 3) return;
  Msg m{{msg[0], uint8_t(len > 1 ? msg[1] : 0), uint8_t(len > 2 ? msg[2] : 0)}, len, uint16_t(millis() & 0x1FFF)};
  if (xQueueSend(s_out, &m, 0) != pdTRUE) s_dropped = s_dropped + 1;
}

bool receive(uint8_t msg[3]) { return s_in && xQueueReceive(s_in, msg, 0) == pdTRUE; }
uint32_t sent() { return s_sent; }
uint32_t dropped() { return s_dropped; }

}  // namespace ble

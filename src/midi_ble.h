// MIT License - Copyright (c) fintonlabs.com
#pragma once
#include <stdint.h>

// Bluetooth LE MIDI, as the central: the board looks for BLE MIDI instruments,
// connects to the one picked, and reconnects to it after that. All Bluetooth
// work happens on its own task, so callers never wait for the radio.
namespace ble {

constexpr int kMaxDevices = 4;

enum class State : uint8_t { Off, Idle, Scanning, Connecting, Connected };

void begin();              // restores the saved device; starts the radio only if it was on
void setOn(bool on);
bool on();
State state();
void scan();               // five seconds
int deviceCount();
const char *deviceName(int i);
void connect(int i);
void forget();             // drop the connection and the remembered device
const char *currentName(); // the remembered device, or ""
uint32_t changes();        // goes up whenever any of the above changed
void service(bool playing);  // main loop: remembers settings in flash, never while playing

// Sequencer side.
void send(const uint8_t *msg, uint8_t len);
bool receive(uint8_t msg[3]);  // next incoming channel or realtime message
uint32_t sent();
uint32_t dropped();

}  // namespace ble

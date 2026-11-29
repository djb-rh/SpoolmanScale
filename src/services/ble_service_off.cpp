// Bluetooth on the Tab5: not there yet. NimBLE-Arduino 2.5.1 does not build
// for the ESP32-P4, whose Bluetooth is the ESP32-C6 behind esp-hosted. Every
// call answers as a device with the master switch off and no stack, which the
// screens already handle: label printing over Bluetooth is simply unavailable.
// The core's own BLE library runs on the Tab5 and can take this place later.
#if defined(BOARD_TAB5)

#include "services/ble_service.h"

bool bleEnabled() { return false; }
bool bleStackAvailable() { return false; }
void bleSetEnabled(bool) {}
bool bleStackStuck() { return false; }

int bleScan(BleDevice*, int, uint32_t, BleProgressFn, const char*) { return -1; }

BleWriteResult bleWriteBlocks(const char*, uint16_t, uint16_t, const BleBlock*, int,
                              BleProgressFn, const BleDone*) {
  return BLE_WRITE_OFF;
}

BleSessionPhase bleSessionPhase() { return BLE_PHASE_IDLE; }
void bleSessionBytes(size_t* sent, size_t* total) {
  if (sent) *sent = 0;
  if (total) *total = 0;
}

BleWriteResult bleTalkOpen(const char*, const BleTalkEndpoint&, BleProgressFn) { return BLE_WRITE_OFF; }
bool   bleTalkSend(const uint8_t*, size_t) { return false; }
size_t bleTalkMaxWrite() { return 0; }
size_t bleTalkRead(uint8_t*, size_t, uint32_t) { return 0; }
bool   bleTalkConnected() { return false; }
void   bleTalkSetPhase(BleSessionPhase) {}
void   bleTalkSetProgress(size_t, size_t) {}
BleWriteResult bleTalkClose() { return BLE_WRITE_OK; }

#endif  // BOARD_TAB5

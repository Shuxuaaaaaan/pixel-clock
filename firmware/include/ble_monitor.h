#pragma once

#include <Arduino.h>
#include <stddef.h>
#include <stdint.h>

struct BleSample {
  uint32_t epoch;          // Unix epoch seconds (0 if NTP not synced)
  uint32_t uptimeSec;      // Seconds since boot
  uint16_t total;          // Total unique BLE advertisers in 4s passive scan
  uint16_t rssi65;         // Count with RSSI >= -65 dBm (~1-2.5m)
  uint16_t rssi75;         // Count with RSSI >= -75 dBm (~3-6m)
  uint16_t rssi85;         // Count with RSSI >= -85 dBm (~6-12m)
  uint8_t  addrPublic;     // Public / Public-ID address count
  uint8_t  addrStaticRand; // Static random address count (MSB top2 == 11)
  uint8_t  addrRpa;        // Resolvable Private Address count (MSB top2 == 01)
  uint8_t  appleCount;     // Apple Company ID (0x004C) count
  uint8_t  persistent;     // Fixed-MAC count seen >=30m span & >=10 scans
  uint8_t  transientTotal; // total - persistent (clamped to 255)
  uint8_t  transientR75;   // RSSI >= -75 dBm and NOT persistent
  uint8_t  rpa78;          // Non-persistent RPA with RSSI >= -78 dBm (room phones/wearables)
  uint8_t  occupiedFlag;   // 1 if presence state machine evaluated OCCUPIED on this sample
  int8_t   maxRssi;        // Strongest RSSI (-127 if empty)
  uint8_t  reserved0;      // Alignment padding
  uint8_t  reserved1;
};

struct BlePresenceInfo {
  bool     occupied = false;
  uint16_t quietMinutes = 0;
  uint8_t  holdMinutes = 10;
  float    rpaMa5 = 0.0f;
  float    rpa78Ma5 = 0.0f;
  float    tr75Ma5 = 0.0f;
  float    r75Ma5 = 0.0f;
  uint32_t lastChangeEpoch = 0;
  uint32_t scanCount = 0;
};

struct BleDeviceInfo {
  char     mac[18];        // "xx:xx:xx:xx:xx:xx"
  char     typeLabel[6];   // "PUB", "STAT", "RPA", "NRPA"
  int8_t   rssi;
  uint16_t companyId;      // Manufacturer Company ID (0xFFFF if absent)
  uint32_t ageSec;         // First-seen to last-seen span in seconds
  uint16_t seenCount;      // Number of scans seen
  bool     persistent;     // Classified as persistent fixed device
  char     name[24];       // Sanitized advertised name (if any)
};

class BleMonitor {
public:
  static constexpr uint32_t SCAN_INTERVAL_MS = 60000UL; // 1 sample / minute
  static constexpr uint32_t SCAN_DURATION_SEC = 4UL;    // 4s passive window
  static constexpr size_t   MAX_SNAPSHOT_DEVICES = 64;

  void begin(volatile bool* wifiBusyFlag, volatile bool* otaBusyFlag, uint8_t holdMinutes = 10);
  void pauseForOta();
  void setHoldMinutes(uint8_t holdMinutes);

  bool isReady() const { return initialized_; }
  bool isScanning() const { return scanningNow_; }
  bool isOccupied() const;
  BlePresenceInfo getPresenceInfo() const;

  size_t getSampleCount() const;
  size_t getCapacity() const { return historyCap_; }
  uint32_t getScanCount() const;

  bool getLatestSample(BleSample& out) const;
  size_t copyHistorySlice(size_t startLogicalIdx, BleSample* outBuf, size_t maxCount) const;
  size_t copyLatestDevices(BleDeviceInfo* outBuf, size_t maxCount) const;

  static void formatEpoch(uint32_t epoch, char* buf, size_t len);

private:
  static void taskEntry(void* param);
  void runLoop();
  void runSingleScan();
  bool updateTracker(const uint8_t* addr6, uint8_t addrType, int8_t rssi,
                     uint32_t nowSec, uint32_t& outAgeSec, uint16_t& outSeenCount);
  void evaluatePresenceLocked(BleSample& sample);

  struct TrackedMac {
    uint8_t  addr[6];
    uint8_t  addrType;
    bool     inUse;
    uint32_t firstSeenSec;
    uint32_t lastSeenSec;
    uint16_t seenCount;
    int8_t   lastRssi;
  };

  static constexpr size_t TRACKER_CAP = 192;
  TrackedMac tracker_[TRACKER_CAP]{};

  BleSample* history_ = nullptr;
  size_t historyCap_ = 0;
  size_t historyHead_ = 0;  // Next write position
  size_t historyCount_ = 0;

  BleDeviceInfo snapshot_[MAX_SNAPSHOT_DEVICES]{};
  size_t snapshotCount_ = 0;

  // Presence smoothing & hysteresis state (protected by mutex_)
  uint8_t winRpa_[5]{};
  uint8_t winRpa78_[5]{};
  uint8_t winTr75_[5]{};
  uint16_t winR75_[5]{};
  uint8_t winCount_ = 0;
  uint8_t winHead_ = 0;
  uint8_t fastStreak_ = 0;
  uint8_t holdMinutes_ = 10;
  BlePresenceInfo presence_{};

  SemaphoreHandle_t mutex_ = nullptr;
  volatile bool* wifiBusyPtr_ = nullptr;
  volatile bool* otaBusyPtr_ = nullptr;
  volatile bool initialized_ = false;
  volatile bool scanningNow_ = false;
  uint32_t totalScans_ = 0;
};

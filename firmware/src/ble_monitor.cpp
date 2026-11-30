#include "ble_monitor.h"

#include <BLEDevice.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>
#include <algorithm>
#include <cstring>
#include <sys/time.h>
#include <time.h>
#include <vector>

namespace {
void satInc8(uint8_t& val) {
  if (val < 255) val++;
}

void sanitizeName(const String& src, char* dst, size_t dstLen) {
  size_t j = 0;
  for (size_t i = 0; i < src.length() && j + 1 < dstLen; i++) {
    unsigned char c = static_cast<unsigned char>(src[i]);
    if (c >= 0x20 && c <= 0x7E && c != '"' && c != '\\' && c != ',') {
      dst[j++] = static_cast<char>(c);
    } else if (c >= 0x80) {
      continue;
    } else {
      dst[j++] = ' ';
    }
  }
  dst[j] = '\0';
}

const char* classifyAddrType(uint8_t addrType, const uint8_t* addr6,
                             uint8_t& outKind) {
  // BLE addrType: 0=PUBLIC, 1=RANDOM, 2=PUBLIC_ID, 3=RANDOM_ID
  // In NimBLE BLEAddress, native m_address[5] holds MSB.
  if (addrType == 0 || addrType == 2) {
    outKind = 0;
    return "PUB";
  }
  uint8_t top2 = (addr6[5] >> 6) & 0x03;
  if (top2 == 0x03) {
    outKind = 1;
    return "STAT";
  }
  if (top2 == 0x01) {
    outKind = 2;
    return "RPA";
  }
  outKind = 3;
  return "NRPA";
}

uint8_t clampHold(uint8_t m) {
  if (m < 3) return 3;
  if (m > 60) return 60;
  return m;
}
} // namespace

void BleMonitor::formatEpoch(uint32_t epoch, char* buf, size_t len) {
  if (epoch < 1700000000UL) {
    snprintf(buf, len, "unsynced");
    return;
  }
  time_t t = static_cast<time_t>(epoch);
  struct tm tmVal{};
  localtime_r(&t, &tmVal);
  snprintf(buf, len, "%04u-%02u-%02u %02u:%02u:%02u",
           static_cast<unsigned>((tmVal.tm_year + 1900) % 10000),
           static_cast<unsigned>((tmVal.tm_mon + 1) % 100),
           static_cast<unsigned>(tmVal.tm_mday % 100),
           static_cast<unsigned>(tmVal.tm_hour % 100),
           static_cast<unsigned>(tmVal.tm_min % 100),
           static_cast<unsigned>(tmVal.tm_sec % 100));
}

void BleMonitor::begin(volatile bool* wifiBusyFlag, volatile bool* otaBusyFlag, uint8_t holdMinutes) {
  wifiBusyPtr_ = wifiBusyFlag;
  otaBusyPtr_ = otaBusyFlag;
  holdMinutes_ = clampHold(holdMinutes);
  presence_ = BlePresenceInfo{};
  presence_.holdMinutes = holdMinutes_;

  mutex_ = xSemaphoreCreateMutex();
  memset(tracker_, 0, sizeof(tracker_));

  if (psramFound()) {
    historyCap_ = 2880; // 48 hours at 1 sample/min
    history_ = static_cast<BleSample*>(ps_calloc(historyCap_, sizeof(BleSample)));
  }
  if (!history_) {
    historyCap_ = 1440; // Fallback 24 hours in internal DRAM
    history_ = static_cast<BleSample*>(calloc(historyCap_, sizeof(BleSample)));
  }
  if (!history_) {
    historyCap_ = 0;
    Serial.println("[BLE] Failed to allocate history buffer.");
    return;
  }

  if (!BLEDevice::init("")) {
    Serial.println("[BLE] BLEDevice::init failed.");
    return;
  }

  BLEScan* pScan = BLEDevice::getScan();
  if (!pScan) {
    Serial.println("[BLE] Failed to get BLEScan instance.");
    return;
  }
  pScan->setActiveScan(false);     // Passive only (zero SCAN_REQ TX)
  pScan->setDuplicateFilter(true); // Deduplicate within each 4s scan window
  pScan->setInterval(160);         // 160 ms interval
  pScan->setWindow(80);            // 80 ms window (50% duty leaves Wi-Fi headroom)

  initialized_ = true;
  Serial.printf("[BLE] Monitor + presence initialized (cap=%u, hold=%um, psram=%s)\n",
                static_cast<unsigned>(historyCap_),
                static_cast<unsigned>(holdMinutes_),
                psramFound() ? "yes" : "no");

  xTaskCreatePinnedToCore(taskEntry, "ble_mon_task", 8192, this, 1, nullptr, 0);
}

void BleMonitor::setHoldMinutes(uint8_t holdMinutes) {
  if (!mutex_) {
    holdMinutes_ = clampHold(holdMinutes);
    return;
  }
  xSemaphoreTake(mutex_, portMAX_DELAY);
  holdMinutes_ = clampHold(holdMinutes);
  presence_.holdMinutes = holdMinutes_;
  xSemaphoreGive(mutex_);
}

void BleMonitor::pauseForOta() {
  if (!initialized_) return;
  BLEScan* pScan = BLEDevice::getScan();
  if (pScan && pScan->isScanning()) {
    pScan->stop();
  }
}

void BleMonitor::taskEntry(void* param) {
  static_cast<BleMonitor*>(param)->runLoop();
}

void BleMonitor::runLoop() {
  // Brief startup settle so boot Wi-Fi / NTP sync is uninterrupted
  for (int i = 0; i < 2; i++) {
    vTaskDelay(pdMS_TO_TICKS(1000));
  }

  for (;;) {
    bool blocked = (otaBusyPtr_ && *otaBusyPtr_) || (wifiBusyPtr_ && *wifiBusyPtr_);
    if (!blocked) {
      runSingleScan();
    }

    const uint32_t waitSlices = (SCAN_INTERVAL_MS / 1000UL > SCAN_DURATION_SEC)
                                    ? (SCAN_INTERVAL_MS / 1000UL - SCAN_DURATION_SEC)
                                    : 56;
    for (uint32_t s = 0; s < waitSlices; s++) {
      vTaskDelay(pdMS_TO_TICKS(1000));
    }
  }
}

bool BleMonitor::updateTracker(const uint8_t* addr6, uint8_t addrType, int8_t rssi,
                               uint32_t nowSec, uint32_t& outAgeSec, uint16_t& outSeenCount) {
  int freeIdx = -1;
  int oldestIdx = 0;
  uint32_t oldestSeen = 0xFFFFFFFFUL;

  for (size_t i = 0; i < TRACKER_CAP; i++) {
    if (tracker_[i].inUse) {
      if (tracker_[i].addrType == addrType &&
          memcmp(tracker_[i].addr, addr6, 6) == 0) {
        tracker_[i].lastSeenSec = nowSec;
        if (tracker_[i].seenCount < 65535) tracker_[i].seenCount++;
        tracker_[i].lastRssi = rssi;
        outAgeSec = nowSec - tracker_[i].firstSeenSec;
        outSeenCount = tracker_[i].seenCount;
        return (outAgeSec >= 1800U && tracker_[i].seenCount >= 10U);
      }
      if (tracker_[i].lastSeenSec < oldestSeen) {
        oldestSeen = tracker_[i].lastSeenSec;
        oldestIdx = static_cast<int>(i);
      }
    } else if (freeIdx < 0) {
      freeIdx = static_cast<int>(i);
    }
  }

  int targetIdx = (freeIdx >= 0) ? freeIdx : oldestIdx;
  memcpy(tracker_[targetIdx].addr, addr6, 6);
  tracker_[targetIdx].addrType = addrType;
  tracker_[targetIdx].inUse = true;
  tracker_[targetIdx].firstSeenSec = nowSec;
  tracker_[targetIdx].lastSeenSec = nowSec;
  tracker_[targetIdx].seenCount = 1;
  tracker_[targetIdx].lastRssi = rssi;
  outAgeSec = 0;
  outSeenCount = 1;
  return false;
}

void BleMonitor::evaluatePresenceLocked(BleSample& s) {
  winRpa_[winHead_] = s.addrRpa;
  winRpa78_[winHead_] = s.rpa78;
  winTr75_[winHead_] = s.transientR75;
  winR75_[winHead_] = s.rssi75;
  winHead_ = (winHead_ + 1) % 5;
  if (winCount_ < 5) winCount_++;

  uint32_t sumRpa = 0;
  uint32_t sumRpa78 = 0;
  uint32_t sumTr75 = 0;
  uint32_t sumR75 = 0;
  for (uint8_t i = 0; i < winCount_; i++) {
    sumRpa += winRpa_[i];
    sumRpa78 += winRpa78_[i];
    sumTr75 += winTr75_[i];
    sumR75 += winR75_[i];
  }

  const float denom = static_cast<float>(winCount_);
  const float rpa5 = sumRpa / denom;
  const float rpa78_5 = sumRpa78 / denom;
  const float tr75_5 = sumTr75 / denom;
  const float r75_5 = sumR75 / denom;

  const bool fastHit = (s.rpa78 >= 3) ||
                       (s.addrRpa >= 6 && s.rssi75 >= 7) ||
                       (s.addrRpa >= 8) ||
                       (s.rssi65 >= 3 && s.addrRpa >= 4);
  if (fastHit) {
    if (fastStreak_ < 255) fastStreak_++;
  } else {
    fastStreak_ = 0;
  }

  // Empirical thresholds calibrated from 48h AEDL BLE baseline (night p95 rpa5=3.8, max=4.0):
  const bool immediateStrong = (s.addrRpa >= 10) || (s.rpa78 >= 4) || (s.rssi75 >= 10 && s.addrRpa >= 4);
  const bool sustainedWake = (winCount_ >= 3) &&
                             (rpa5 >= 5.5f || tr75_5 >= 5.5f || r75_5 >= 8.0f || rpa78_5 >= 2.2f);
  const bool wakeCond = sustainedWake || (fastStreak_ >= 2) || immediateStrong;
  const bool keepCond = (rpa5 >= 5.0f) ||
                        (tr75_5 >= 5.0f && rpa5 >= 3.5f) ||
                        (r75_5 >= 7.5f) ||
                        (rpa78_5 >= 1.8f) ||
                        (s.rpa78 >= 3);

  bool nextOcc = presence_.occupied;
  if (!nextOcc) {
    if (wakeCond) {
      nextOcc = true;
      presence_.quietMinutes = 0;
    }
  } else {
    if (keepCond) {
      presence_.quietMinutes = 0;
    } else {
      if (presence_.quietMinutes < 60000) presence_.quietMinutes++;
      if (presence_.quietMinutes >= holdMinutes_) {
        nextOcc = false;
      }
    }
  }

  if (nextOcc != presence_.occupied) {
    presence_.occupied = nextOcc;
    if (s.epoch > 0) presence_.lastChangeEpoch = s.epoch;
    Serial.printf("[BLE-PRES] State -> %s (rpa5=%.1f rpa78_5=%.1f tr75_5=%.1f r75_5=%.1f quiet=%u/%u)\n",
                  nextOcc ? "OCCUPIED" : "EMPTY",
                  rpa5, rpa78_5, tr75_5, r75_5,
                  static_cast<unsigned>(presence_.quietMinutes),
                  static_cast<unsigned>(holdMinutes_));
  }

  presence_.rpaMa5 = rpa5;
  presence_.rpa78Ma5 = rpa78_5;
  presence_.tr75Ma5 = tr75_5;
  presence_.r75Ma5 = r75_5;
  presence_.holdMinutes = holdMinutes_;
  presence_.scanCount = totalScans_ + 1;

  s.occupiedFlag = presence_.occupied ? 1 : 0;
}

void BleMonitor::runSingleScan() {
  BLEScan* pScan = BLEDevice::getScan();
  if (!pScan) return;

  scanningNow_ = true;
  BLEScanResults* res = pScan->start(SCAN_DURATION_SEC, false);
  scanningNow_ = false;

  if ((otaBusyPtr_ && *otaBusyPtr_) || !res) {
    pScan->clearResults();
    return;
  }

  uint32_t nowSec = millis() / 1000UL;
  for (size_t i = 0; i < TRACKER_CAP; i++) {
    if (tracker_[i].inUse && (nowSec - tracker_[i].lastSeenSec > 3600UL)) {
      tracker_[i].inUse = false;
    }
  }

  struct timeval tv{};
  gettimeofday(&tv, nullptr);
  struct tm tmNow{};
  localtime_r(&tv.tv_sec, &tmNow);
  uint32_t epochNow = (tmNow.tm_year + 1900 >= 2024) ? static_cast<uint32_t>(tv.tv_sec) : 0;

  BleSample sample{};
  sample.epoch = epochNow;
  sample.uptimeSec = nowSec;
  sample.maxRssi = -127;

  int count = res->getCount();
  std::vector<BleDeviceInfo> devices;
  devices.reserve(static_cast<size_t>(count));

  for (int i = 0; i < count; i++) {
    BLEAdvertisedDevice dev = res->getDevice(static_cast<uint32_t>(i));
    BLEAddress addr = dev.getAddress();
    const uint8_t* raw = addr.getNative();
    uint8_t addrType = dev.getAddressType();
    int rssiVal = dev.haveRSSI() ? dev.getRSSI() : -127;
    if (rssiVal < -127) rssiVal = -127;
    if (rssiVal > 20) rssiVal = 20;
    int8_t rssi = static_cast<int8_t>(rssiVal);

    uint32_t ageSec = 0;
    uint16_t seenCnt = 1;
    bool isPersist = updateTracker(raw, addrType, rssi, nowSec, ageSec, seenCnt);

    sample.total++;
    if (rssi >= -65) sample.rssi65++;
    if (rssi >= -75) sample.rssi75++;
    if (rssi >= -85) sample.rssi85++;
    if (rssi > sample.maxRssi) sample.maxRssi = rssi;

    uint8_t addrKind = 3;
    const char* typeLbl = classifyAddrType(addrType, raw, addrKind);
    if (addrKind == 0) satInc8(sample.addrPublic);
    else if (addrKind == 1) satInc8(sample.addrStaticRand);
    else if (addrKind == 2) satInc8(sample.addrRpa);

    uint16_t cid = 0xFFFF;
    if (dev.haveManufacturerData()) {
      String md = dev.getManufacturerData();
      if (md.length() >= 2) {
        cid = static_cast<uint8_t>(md[0]) | (static_cast<uint16_t>(static_cast<uint8_t>(md[1])) << 8);
        if (cid == 0x004C) satInc8(sample.appleCount);
      }
    }

    if (isPersist) {
      satInc8(sample.persistent);
    } else {
      satInc8(sample.transientTotal);
      if (rssi >= -75) satInc8(sample.transientR75);
      if (addrKind == 2 && rssi >= -78) satInc8(sample.rpa78);
    }

    BleDeviceInfo info{};
    String macStr = addr.toString();
    snprintf(info.mac, sizeof(info.mac), "%s", macStr.c_str());
    snprintf(info.typeLabel, sizeof(info.typeLabel), "%s", typeLbl);
    info.rssi = rssi;
    info.companyId = cid;
    info.ageSec = ageSec;
    info.seenCount = seenCnt;
    info.persistent = isPersist;
    if (dev.haveName()) {
      sanitizeName(dev.getName(), info.name, sizeof(info.name));
    } else {
      info.name[0] = '\0';
    }
    devices.push_back(info);
  }

  pScan->clearResults();

  std::sort(devices.begin(), devices.end(),
            [](const BleDeviceInfo& a, const BleDeviceInfo& b) { return a.rssi > b.rssi; });

  xSemaphoreTake(mutex_, portMAX_DELAY);
  evaluatePresenceLocked(sample);
  if (history_ && historyCap_ > 0) {
    history_[historyHead_] = sample;
    historyHead_ = (historyHead_ + 1) % historyCap_;
    if (historyCount_ < historyCap_) historyCount_++;
  }
  snapshotCount_ = std::min(devices.size(), MAX_SNAPSHOT_DEVICES);
  for (size_t i = 0; i < snapshotCount_; i++) {
    snapshot_[i] = devices[i];
  }
  totalScans_++;
  xSemaphoreGive(mutex_);
}

bool BleMonitor::isOccupied() const {
  if (!initialized_) return true; // Fail-open if BLE subsystem disabled
  if (!mutex_) return true;
  xSemaphoreTake(mutex_, portMAX_DELAY);
  bool occ = presence_.occupied;
  xSemaphoreGive(mutex_);
  return occ;
}

BlePresenceInfo BleMonitor::getPresenceInfo() const {
  BlePresenceInfo out;
  if (!mutex_) return out;
  xSemaphoreTake(mutex_, portMAX_DELAY);
  out = presence_;
  xSemaphoreGive(mutex_);
  return out;
}

size_t BleMonitor::getSampleCount() const {
  if (!mutex_) return 0;
  xSemaphoreTake(mutex_, portMAX_DELAY);
  size_t c = historyCount_;
  xSemaphoreGive(mutex_);
  return c;
}

uint32_t BleMonitor::getScanCount() const {
  if (!mutex_) return 0;
  xSemaphoreTake(mutex_, portMAX_DELAY);
  uint32_t c = totalScans_;
  xSemaphoreGive(mutex_);
  return c;
}

bool BleMonitor::getLatestSample(BleSample& out) const {
  if (!mutex_ || !history_) return false;
  xSemaphoreTake(mutex_, portMAX_DELAY);
  if (historyCount_ == 0) {
    xSemaphoreGive(mutex_);
    return false;
  }
  size_t idx = (historyHead_ == 0) ? (historyCap_ - 1) : (historyHead_ - 1);
  out = history_[idx];
  xSemaphoreGive(mutex_);
  return true;
}

size_t BleMonitor::copyHistorySlice(size_t startLogicalIdx, BleSample* outBuf, size_t maxCount) const {
  if (!mutex_ || !history_ || !outBuf || maxCount == 0) return 0;
  xSemaphoreTake(mutex_, portMAX_DELAY);
  if (startLogicalIdx >= historyCount_) {
    xSemaphoreGive(mutex_);
    return 0;
  }
  size_t avail = historyCount_ - startLogicalIdx;
  size_t toCopy = (avail < maxCount) ? avail : maxCount;
  size_t oldestPhysical = (historyCount_ < historyCap_) ? 0 : historyHead_;
  for (size_t i = 0; i < toCopy; i++) {
    size_t phys = (oldestPhysical + startLogicalIdx + i) % historyCap_;
    outBuf[i] = history_[phys];
  }
  xSemaphoreGive(mutex_);
  return toCopy;
}

size_t BleMonitor::copyLatestDevices(BleDeviceInfo* outBuf, size_t maxCount) const {
  if (!mutex_ || !outBuf || maxCount == 0) return 0;
  xSemaphoreTake(mutex_, portMAX_DELAY);
  size_t toCopy = (snapshotCount_ < maxCount) ? snapshotCount_ : maxCount;
  for (size_t i = 0; i < toCopy; i++) {
    outBuf[i] = snapshot_[i];
  }
  xSemaphoreGive(mutex_);
  return toCopy;
}

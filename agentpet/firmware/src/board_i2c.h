#pragma once
#include <Wire.h>
#include <mutex>

// Protect Wire's multi-call register transactions against a driver restart.
// Sensor sampling uses IDF-owned transfers and never holds this mutex.
inline std::mutex& boardWireMutex(){static std::mutex lock;return lock;}

inline bool writeReg8(uint8_t address, uint8_t reg, uint8_t value) {
  std::lock_guard<std::mutex> lock(boardWireMutex());
  Wire.beginTransmission(address);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

inline bool readReg8(uint8_t address, uint8_t reg, uint8_t& value) {
  std::lock_guard<std::mutex> lock(boardWireMutex());
  Wire.beginTransmission(address);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(address, static_cast<uint8_t>(1)) != 1) return false;
  value = Wire.read();
  return true;
}

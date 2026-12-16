/*
 * TEA5767Local.h
 * Self-contained TEA5767 FM stereo radio driver (I2C).
 *
 * Register layout (datasheet TEA5767HN):
 *   byte 1: MUTE(7) SM(6) PLL[13:8]
 *   byte 2: PLL[7:0]
 *   byte 3: SUD(7) SSL1(6) SSL0(5) HLSI(4) MS(3) MR(2) ML(1) SWP1(0)
 *   byte 4: SWP2(7) STBY(6) BL(5) XTAL(4) SMUTE(3) HCC(2) SNC(1) SI(0)
 *   byte 5: PLLREF(7) 0 0 0 0 0 DTC(6) ... (reserved bits 0)
 *
 * Read status:
 *   byte 1: RF(7) BLF(6) PLL[13:8]
 *   byte 2: PLL[7:0]
 *   byte 3: STEREO(7) IF[6:0]
 *   byte 4: LEV[3:0] CI[3:1] 0
 *   byte 5: 0
 *
 * Volume: the TEA5767 has NO volume register. The only audio level
 * control is the hardware MUTE bit (full mute on/off).
 */
#pragma once
#include <Arduino.h>
#include <Wire.h>

class TEA5767 {
 public:
  static constexpr uint8_t kI2cAddress = 0x60;  // 7-bit I2C address (datasheet IC address 1100000b, 写 0xC0 / 读 0xC1)

  bool begin(TwoWire* wire = &Wire) {
    _wire = wire;
    return probe();
  }

  bool probe() {
    if (!_wire) return false;
    _wire->beginTransmission(kI2cAddress);
    return _wire->endTransmission() == 0;
  }

  // ---- configuration bits ----
  void setHighSideInjection(bool v) { _highSide = v; }
  void set32kCrystal(bool v) { _use32k = v; }
  void setSoftMute(bool v) { _softMute = v; }
  void setHighCut(bool v) { _hcc = v; }
  void setStereoNoiseCancel(bool v) { _snc = v; }
  void setDeEmphasis75(bool v) { _de75 = v; }
  bool isHighSideInjection() const { return _highSide; }
  bool use32kCrystal() const { return _use32k; }

  // ---- tuning ----
  // N = 4 * (f_RF +/- f_IF) / f_ref ; f_IF = 225 kHz, f_ref = 32.768 kHz (or 50 kHz for 13 MHz xtal)
  bool setFrequency(double mhz) {
    const double fRef = _use32k ? 32768.0 : 50000.0;
    const double num = 4.0 * (mhz * 1000000.0 + (_highSide ? 225000.0 : -225000.0));
    long n = lround(num / fRef);
    if (n < 0) n = 0;
    _pll = (uint16_t)(n & 0x3FFF);
    _tunedFrequency = mhz;
    return writeRegs();
  }

  void setMuted(bool m) { _muted = m; writeRegs(); }
  void setForcedMono(bool m) { _forcedMono = m; writeRegs(); }
  void setStandby(bool s) { _standby = s; writeRegs(); }

  double tunedFrequency() const { return _tunedFrequency; }
  bool isMuted() const { return _muted; }
  bool isForcedMono() const { return _forcedMono; }
  uint16_t pllWord() const { return _pll; }

  // ---- status read ----
  bool update() {
    if (!_wire) return false;
    int n = _wire->requestFrom((int)kI2cAddress, 5);
    if (n != 5) return false;
    uint8_t r[5];
    for (int i = 0; i < 5; i++) r[i] = (uint8_t)_wire->read();
    _ready = (r[0] & 0x80) != 0;
    _bandLimit = (r[0] & 0x40) != 0;
    _pllRead = (uint16_t)(((r[0] & 0x3F) << 8) | r[1]);
    _stereo = (r[2] & 0x80) != 0;
    _ifCounter = r[2] & 0x7F;
    _level = (r[3] >> 4) & 0x0F;
    _ci = r[3] & 0x0E;
    return true;
  }

  // Fresh IF-counter / status read per AN10133 section 4.3: the 7-bit IF
  // counter is not continuously updated, so a write to the tuner is required
  // before each read, followed by a wait of at least 27 ms (15.625 ms
  // counting window plus margin).
  bool measureIf(uint16_t waitMs = 30) {
    if (!writeRegs()) return false;
    if (waitMs < 28) waitMs = 28;
    delay(waitMs);
    return update();
  }

  // Add delta PLL counts (one count = f_ref/4: 8.192 kHz with the 32.768 kHz
  // crystal) to the tuned frequency; used by the IF-counter centring (AFC).
  bool nudgePll(int delta) {
    int p = (int)_pll + delta;
    if (p < 0) p = 0;
    if (p > 0x3FFF) p = 0x3FFF;
    _pll = (uint16_t)p;
    return writeRegs();
  }

  uint8_t rawLevel() const { return _level; }
  int signalPercent() const { return (int)_level * 100 / 15; }
  bool isStereo() const { return _stereo; }
  bool isReady() const { return _ready; }
  bool isBandLimit() const { return _bandLimit; }
  uint8_t ifCounter() const { return _ifCounter; }
  uint16_t pllReadback() const { return _pllRead; }

 private:
  bool writeRegs() {
    if (!_wire) return false;
    uint8_t b[5];
    b[0] = (uint8_t)((_pll >> 8) & 0x3F);
    if (_muted) b[0] |= 0x80;
    b[1] = (uint8_t)(_pll & 0xFF);
    b[2] = 0;
    if (_highSide) b[2] |= 0x10;
    if (_forcedMono) b[2] |= 0x08;
    b[3] = 0;
    if (_use32k) b[3] |= 0x10;
    if (_standby) b[3] |= 0x40;
    if (_softMute) b[3] |= 0x08;
    if (_hcc) b[3] |= 0x04;
    if (_snc) b[3] |= 0x02;
    b[4] = _de75 ? 0x40 : 0x00;
    _wire->beginTransmission(kI2cAddress);
    _wire->write(b, 5);
    return _wire->endTransmission() == 0;
  }

  TwoWire* _wire = nullptr;
  uint16_t _pll = 0;
  double _tunedFrequency = 0;
  bool _highSide = true;   // high side LO injection (datasheet example)
  bool _use32k = true;     // 32.768 kHz crystal (most breakout boards)
  bool _muted = false;
  bool _forcedMono = false;
  bool _standby = false;
  bool _softMute = false;
  bool _hcc = false;
  bool _snc = false;
  bool _de75 = false;

  bool _ready = false;
  bool _bandLimit = false;
  bool _stereo = false;
  uint8_t _level = 0;
  uint8_t _ifCounter = 0;
  uint8_t _ci = 0;
  uint16_t _pllRead = 0;
};

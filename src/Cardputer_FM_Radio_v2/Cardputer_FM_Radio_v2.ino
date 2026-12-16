/*
 * Cardputer FM Radio v2
 * Target : M5Stack Cardputer (v1.1)  +  TEA5767 FM module on Grove (SCL=G1, SDA=G2)
 *
 * Based on PatsBotBench/Cardputer_FM_Radio (MIT) and reworked:
 *   - new modern UI (dark theme, big frequency, band ruler, signal meter, status chips)
 *   - full FM feature set: scan, seek up/down, list nav, manual entry, fine tune,
 *     mute, forced mono, save/delete presets on SD (/RadioSta.txt)
 *   - TEA5767 driver rewritten locally (status read, standby, soft-mute/HCC/SNC bits)
 *
 * VOLUME NOTE
 *   The TEA5767 has no volume register (only a full mute bit). Volume is therefore
 *   set on the external speaker / headphone amp. Fn + '=' ("+") and Fn + '-' are
 *   mapped to screen brightness as a usable stand-in and kept in one place in the
 *   code so they can be re-pointed to a volume chip later.
 *
 * SD CARD
 *   /RadioSta.txt lines:  "97.50,Station name"   (file must live in SD root)
 */
#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <M5Cardputer.h>
#include <M5GFX.h>
#include "TEA5767Local.h"

static constexpr int W = 240;
static constexpr int H = 135;

constexpr uint16_t uiRgb(uint32_t c) {
  return (uint16_t)((((c >> 16) & 0xF8) << 8) | (((c >> 8) & 0xFC) << 3) | ((c & 0xF8) >> 3));
}
constexpr uint16_t C_BG     = uiRgb(0x0A101E);
constexpr uint16_t C_PANEL  = uiRgb(0x131C30);
constexpr uint16_t C_PANEL2 = uiRgb(0x22304E);
constexpr uint16_t C_BORDER = uiRgb(0x2A3A5C);
constexpr uint16_t C_TXT    = uiRgb(0xEEF3FA);
constexpr uint16_t C_DIM    = uiRgb(0x8D9BB8);
constexpr uint16_t C_FAINT  = uiRgb(0x5B6A88);
constexpr uint16_t C_CYAN   = uiRgb(0x35D6E8);
constexpr uint16_t C_AMBER  = uiRgb(0xFBBC4A);
constexpr uint16_t C_GREEN  = uiRgb(0x3EDC97);
constexpr uint16_t C_RED    = uiRgb(0xF87171);
constexpr uint16_t C_SLATE  = uiRgb(0x64748B);

TEA5767 radio;
M5Canvas canvas(&M5Cardputer.Display);

enum RadioMode { SCANNED, SAVED };
const RadioMode startupMode = SAVED;
RadioMode currentMode = startupMode;

const int i2cSdaPin = 2;
const int i2cSclPin = 1;
const int sdSpiSckPin = 40;
const int sdSpiMisoPin = 39;
const int sdSpiMosiPin = 14;
const int sdSpiCsPin = 12;
const uint32_t sdSpiFrequency = 25000000;

const double bottomFrequency = 87.50;
const double topFrequency = 108.00;
const double scanStep = 0.10;
const double fineTuneStep = 0.10;

// 实测本机 TEA5767 在室内（无外接天线）信号读数最高约 6/15，
// 原阈值 9 会导致扫描永远搜不到台。6 以上视为有台，0.26MHz 合并相邻频点。
const short minSignalLevel = 6;
const short weakStereoLevel = 4;  // weak stations: level >= 4 with stereo pilot
bool isStationCandidate(short lvl, bool stereo) {
  return lvl >= minSignalLevel || (stereo && lvl >= weakStereoLevel);
}
const unsigned long scanSettleMs = 110;
const unsigned long messageDuration = 1800;

const char* stationsFile = "/RadioSta.txt";
const char* stationsTempFile = "/RadioSta.tmp";
const int maxStations = 100;
const int maxStationNameLength = 20;

double frequency = bottomFrequency;
int stationCount = 0;
double stationFrequencies[maxStations];
short stationLevels[maxStations];
String stationNames[maxStations];

int savedStationCount = 0;
double savedStationFrequencies[maxStations];
String savedStationNames[maxStations];

bool sdAvailable = false;
bool muted = false;
bool forcedMono = false;
bool entering = false;
String entryText;
bool showMessage = false;
char messageText[40];
unsigned long messageStartTime = 0;
bool dirty = true;
uint8_t brightness = 200;
bool scanActive = false;
float scanProgress = 0;
int scanFound = 0;
unsigned long lastStatusPoll = 0;

// ---- v2.1.0: synced with CardputerZero FM 2.1.0 -------------------------
// Debounced STEREO/MONO indication (the TEA5767 pilot detector leaks,
// AN10133 3.6.2, so the raw STEREO bit chatters on borderline signals).
bool stereoShown = false;
uint8_t stereoCount = 0;

// Reception profile: signal-following noise reduction (SNC/HCC/SMUTE).
enum RxProfile { RX_AUTO = 0, RX_HIFI = 1, RX_DX = 2 };
RxProfile rxProfile = RX_AUTO;

// LO injection side: LOW / HIGH / AUTO image-frequency probe (AN10133 4.5).
enum ImageSideMode { HILO_LOW = 0, HILO_HIGH = 1, HILO_AUTO = 2 };
int hiloMode = HILO_AUTO;

// Deferred post-tune tuning intelligence.
bool afcPending = false;
bool hiloPending = false;
unsigned long lastTuneMs = 0;

const char* settingsFile = "/FMRadio.cfg";

void pollSerial(void);

// ------------------------------------------------------------------ helpers
double roundedFrequency(double value) { return round(value * 100.0) / 100.0; }
bool sameFrequency(double a, double b) { return fabs(roundedFrequency(a) - roundedFrequency(b)) < 0.01; }
double clampFrequency(double v) {
  if (v < bottomFrequency) return bottomFrequency;
  if (v > topFrequency) return topFrequency;
  return v;
}

void requestRedraw() { dirty = true; }

void toast(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(messageText, sizeof(messageText), fmt, ap);
  va_end(ap);
  showMessage = true;
  messageStartTime = millis();
  dirty = true;
}

// ---- v2.1.0 tuning / indication helpers ---------------------------------
void updateStereoIndicator() {
  bool raw = radio.isStereo();
  if (radio.isForcedMono()) { stereoShown = false; stereoCount = 0; return; }
  if (raw == stereoShown) { stereoCount = 0; return; }
  if (++stereoCount >= (raw ? 3 : 4)) { stereoShown = raw; stereoCount = 0; }
}

void markTuned() {
  lastTuneMs = millis();
  afcPending = true;
  hiloPending = (hiloMode == HILO_AUTO);
  lastStatusPoll = 0;
}

void tuneFrequency(double f) {
  radio.setFrequency(f);
  markTuned();
}

void applyReceptionProfile(bool announce) {
  radio.setForcedMono(false);
  switch (rxProfile) {
    case RX_HIFI:
      radio.setStereoNoiseCancel(true);
      radio.setHighCut(false);
      radio.setSoftMute(false);
      break;
    case RX_DX:
      radio.setForcedMono(true);
      radio.setStereoNoiseCancel(true);
      radio.setHighCut(true);
      radio.setSoftMute(true);
      break;
    default:
      radio.setStereoNoiseCancel(true);
      radio.setHighCut(true);
      radio.setSoftMute(true);
      break;
  }
  forcedMono = radio.isForcedMono();
  radio.setMuted(muted);  // commit all register bits
  if (forcedMono) { stereoShown = false; stereoCount = 0; }
  markTuned();
  if (announce) {
    if (rxProfile == RX_AUTO) toast("RX AUTO: SNC+HCC");
    else if (rxProfile == RX_HIFI) toast("RX HIFI: STEREO");
    else toast("RX DX: MONO+SNC");
  }
  dirty = true;
}

void cycleRxProfile() {
  rxProfile = (RxProfile)((rxProfile + 1) % 3);
  applyReceptionProfile(true);
}

void cycleImageSide() {
  hiloMode = (hiloMode + 1) % 3;
  if (hiloMode != HILO_AUTO) radio.setHighSideInjection(hiloMode == HILO_HIGH);
  tuneFrequency(frequency);
  if (hiloMode == HILO_LOW) toast("IMAGE SIDE: LOW");
  else if (hiloMode == HILO_HIGH) toast("IMAGE SIDE: HIGH");
  else toast("IMAGE SIDE: AUTO");
}

void saveSettings() {
  if (!sdAvailable) return;
  File f = SD.open(settingsFile, FILE_WRITE);
  if (!f) return;
  f.printf("rx=%d\nhilo=%d\n", (int)rxProfile, hiloMode);
  f.close();
}

void loadSettings() {
  File f = SD.open(settingsFile, FILE_READ);
  if (!f) return;
  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    int eq = line.indexOf('=');
    if (eq <= 0) continue;
    String k = line.substring(0, eq);
    String v = line.substring(eq + 1);
    if (k == "rx") {
      int n = v.toInt();
      if (n >= 0 && n <= 2) rxProfile = (RxProfile)n;
    } else if (k == "hilo") {
      int n = v.toInt();
      if (n >= 0 && n <= 2) {
        hiloMode = n;
        if (n != HILO_AUTO) radio.setHighSideInjection(n == HILO_HIGH);
      }
    }
  }
  f.close();
}

int probeLevel(double mhz) {
  radio.setFrequency(mhz);
  delay(32);                     // PLL lock + level ADC settling
  if (!radio.update()) return -1;
  return radio.rawLevel();
}

// AN10133 4.5: measure the RF level at f+450 kHz and f-450 kHz (the image
// slots of the two LO injection sides) and keep the quieter side.
void autoImageSide() {
  if (scanActive || hiloMode != HILO_AUTO) return;
  double f = frequency;
  bool wasMuted = muted;
  if (!wasMuted) radio.setMuted(true);

  int lvlHi = (f + 0.45 <= topFrequency + 0.05) ? probeLevel(f + 0.45) : 0;
  int lvlLo = (f - 0.45 >= bottomFrequency - 0.05) ? probeLevel(f - 0.45) : 0;
  if (lvlHi >= 0 && lvlLo >= 0) {
    if (lvlHi + 1 < lvlLo) radio.setHighSideInjection(true);
    else if (lvlLo + 1 < lvlHi) radio.setHighSideInjection(false);
  }
  radio.setFrequency(f);
  delay(20);
  if (!wasMuted) radio.setMuted(false);
  radio.update();
}

// IF-counter centring (digital AFC): nominal 225 kHz IF reads ~55 with the
// 32.768 kHz crystal; 1 count = 4096 Hz, 1 PLL step = 8.192 kHz.
void afcAlign() {
  if (scanActive) return;
  if (!radio.measureIf(30)) return;
  if (radio.rawLevel() < 4) return;
  int ifc = (int)radio.ifCounter();
  if (ifc < 0x20 || ifc > 0x50) return;
  int delta = ifc - 55;
  if (delta > 12) delta = 12;
  if (delta < -12) delta = -12;
  if (delta == 0) return;
  double stepHz = radio.use32kCrystal() ? 8192.0 : 12500.0;
  double errHz = (double)delta * (radio.use32kCrystal() ? 4096.0 : 4062.5);
  int steps = (int)lround(errHz / stepHz);
  if (steps > 3) steps = 3;
  if (steps < -3) steps = -3;
  if (steps == 0) return;
  int dir = radio.isHighSideInjection() ? -1 : 1;
  if (!radio.nudgePll(dir * steps)) return;
  radio.measureIf(30);
}

// Run the deferred tuning steps from loop() after a retune has settled.
void serviceTuning() {
  if (scanActive || entering) return;
  unsigned long now = millis();
  if (hiloPending && now - lastTuneMs >= 120) {
    hiloPending = false;
    autoImageSide();
    lastTuneMs = millis();
    afcPending = true;
    lastStatusPoll = 0;
    dirty = true;
  } else if (afcPending && now - lastTuneMs >= 150) {
    afcPending = false;
    afcAlign();
    lastStatusPoll = 0;
    dirty = true;
  }
}

int findSavedIndex(double target) {
  for (int i = 0; i < savedStationCount; i++) {
    if (sameFrequency(savedStationFrequencies[i], target)) return i;
  }
  return -1;
}

const String* findSavedName(double target) {
  int i = findSavedIndex(target);
  return i >= 0 ? &savedStationNames[i] : nullptr;
}

int findNavIndex(double target) {
  for (int i = 0; i < stationCount; i++) {
    if (sameFrequency(stationFrequencies[i], target)) return i;
  }
  return -1;
}

// ------------------------------------------------------------------ drawing
void drawHeader() {
  canvas.fillRect(0, 0, W, 18, C_PANEL);
  canvas.fillRect(0, 18, W, 1, C_BORDER);

  canvas.fillRoundRect(6, 2, 26, 15, 4, C_CYAN);
  canvas.setFont(&fonts::FreeSansBold9pt7b);
  canvas.setTextDatum(middle_center);
  canvas.setTextColor(C_BG);
  canvas.drawString("FM", 19, 11);

  canvas.setTextDatum(middle_left);
  canvas.setTextColor(C_DIM);
  canvas.drawString(currentMode == SCANNED ? "SCANNED" : "SAVED", 38, 11);

  const char* chip;
  uint16_t col;
  if (muted) {
    chip = "MUTE"; col = C_RED;
  } else if (forcedMono) {
    chip = "MONO"; col = C_AMBER;
  } else if (stereoShown) {
    chip = "STEREO"; col = C_GREEN;
  } else {
    chip = "MONO"; col = C_SLATE;
  }
  int tw = canvas.textWidth(chip);
  int cw = tw + 10;
  int cx = W - 6 - cw;
  canvas.fillRoundRect(cx, 2, cw, 15, 4, col);
  canvas.setTextDatum(middle_center);
  canvas.setTextColor(C_BG);
  canvas.drawString(chip, cx + cw / 2, 11);
}

void drawFrequency() {
  char buf[12];
  snprintf(buf, sizeof(buf), "%.2f", frequency);

  canvas.setFont(&fonts::DejaVu40);
  int wf = canvas.textWidth(buf);
  canvas.setFont(&fonts::FreeSansBold12pt7b);
  int wu = canvas.textWidth("MHz");
  const int gap = 4;
  int x0 = (W - (wf + gap + wu)) / 2;

  canvas.setTextDatum(top_left);
  canvas.setFont(&fonts::DejaVu40);
  canvas.setTextColor(muted ? C_FAINT : C_TXT);
  canvas.drawString(buf, x0, 15);

  canvas.setFont(&fonts::FreeSansBold12pt7b);
  canvas.setTextColor(C_CYAN);
  canvas.drawString("MHz", x0 + wf + gap, 15 + 26);

  const String* nm = findSavedName(frequency);
  canvas.setTextDatum(middle_center);
  if (nm && nm->length()) {
    String t = *nm;
    canvas.setFont(&fonts::FreeSansBold12pt7b);
    while (t.length() > 4 && canvas.textWidth(t) > 212) t.remove(t.length() - 1);
    canvas.setTextColor(C_AMBER);
    canvas.drawString(t, W / 2, 74);
  } else {
    canvas.setFont(&fonts::FreeSans9pt7b);
    canvas.setTextColor(C_FAINT);
    canvas.drawString("UNSAVED", W / 2, 74);
  }
}

void drawRuler() {
  const int x0 = 16, x1 = W - 16, y = 89, h = 3;
  canvas.fillRoundRect(x0, y, x1 - x0, h, 1, C_PANEL2);
  for (double f = 90.0; f < 108.0; f += 5.0) {
    int tx = x0 + (int)((f - bottomFrequency) / (topFrequency - bottomFrequency) * (x1 - x0));
    canvas.drawFastVLine(tx, y, h, C_BORDER);
  }
  double t = (frequency - bottomFrequency) / (topFrequency - bottomFrequency);
  if (t < 0) t = 0;
  if (t > 1) t = 1;
  int mx = x0 + (int)(t * (x1 - x0));
  canvas.fillRoundRect(mx - 2, y - 4, 4, h + 8, 2, C_CYAN);
}

void drawStatusRow() {
  int pct = radio.signalPercent();
  uint16_t col = pct >= 60 ? C_GREEN : (pct >= 35 ? C_AMBER : C_RED);
  const int bx = 14, by = 103, bw = 64, bh = 6;
  canvas.fillRoundRect(bx, by, bw, bh, 3, C_PANEL2);
  int fw = bw * pct / 100;
  if (fw < 4) fw = 4;
  if (fw > bw) fw = bw;
  canvas.fillRoundRect(bx, by, fw, bh, 3, col);

  canvas.setFont(&fonts::FreeSansBold9pt7b);
  canvas.setTextDatum(middle_left);
  canvas.setTextColor(col);
  char pb[12];
  snprintf(pb, sizeof(pb), "SIG %d%%", pct);
  canvas.drawString(pb, bx + bw + 6, by + 3);

  char ib[16];
  int idx = findNavIndex(frequency);
  if (stationCount > 0 && idx >= 0) {
    snprintf(ib, sizeof(ib), "%d/%d", idx + 1, stationCount);
  } else {
    snprintf(ib, sizeof(ib), "--/%d", stationCount);
  }
  canvas.setFont(&fonts::FreeSans9pt7b);
  canvas.setTextDatum(middle_right);
  canvas.setTextColor(C_TXT);
  canvas.drawString(ib, W - 14, by + 3);
}

static const char* kHints[] = {
  "/ , list   [] seek   d save",
  "x delete  c mode  m mute",
  "s scan  f mono  . ; fine",
  "0-9 tune  Enter ok  o rx",
  "g image  Fn+/- light  retune"
};

void drawFooter() {
  canvas.fillRect(0, 116, W, 1, C_BORDER);
  canvas.fillRect(0, 117, W, H - 117, C_PANEL);
  canvas.setTextDatum(middle_center);
  if (showMessage) {
    canvas.setFont(&fonts::FreeSansBold12pt7b);
    if (canvas.textWidth(messageText) > W - 12) canvas.setFont(&fonts::FreeSansBold9pt7b);
    canvas.setTextColor(C_AMBER);
    canvas.drawString(messageText, W / 2, 126);
  } else {
    int page = (int)((millis() / 3000) % 5);
    canvas.setFont(&fonts::FreeSans9pt7b);
    canvas.setTextColor(C_DIM);
    canvas.drawString(kHints[page], W / 2, 126);
  }
}

void drawEntryModal() {
  const int x = 14, y = 21, w = W - 28, h = 90;
  canvas.fillScreen(C_BG);
  drawHeader();
  canvas.fillRoundRect(x, y, w, h, 10, C_PANEL);
  canvas.drawRoundRect(x, y, w, h, 10, C_CYAN);

  canvas.setFont(&fonts::FreeSansBold9pt7b);
  canvas.setTextDatum(top_center);
  canvas.setTextColor(C_CYAN);
  canvas.drawString("TUNE FREQUENCY", W / 2, y + 6);

  String s = entryText + "_";
  canvas.setFont(&fonts::DejaVu40);
  canvas.setTextDatum(middle_center);
  canvas.setTextColor(C_TXT);
  canvas.drawString(s, W / 2, y + 42);

  canvas.setFont(&fonts::FreeSans9pt7b);
  canvas.setTextDatum(middle_center);
  canvas.setTextColor(C_DIM);
  canvas.drawString("ENT ok  DEL back  ` exit", W / 2, y + h - 14);
}

void drawScanOverlay() {
  canvas.fillScreen(C_BG);
  canvas.setFont(&fonts::FreeSansBold9pt7b);
  canvas.setTextDatum(top_left);
  canvas.setTextColor(C_CYAN);
  canvas.drawString("SCANNING", 12, 7);

  canvas.setTextDatum(top_right);
  canvas.setTextColor(C_AMBER);
  char b[24];
  snprintf(b, sizeof(b), "FOUND %d", scanFound);
  canvas.drawString(b, W - 12, 8);

  char fb[12];
  snprintf(fb, sizeof(fb), "%.2f", frequency);
  canvas.setFont(&fonts::DejaVu40);
  canvas.setTextDatum(middle_center);
  canvas.setTextColor(C_TXT);
  canvas.drawString(fb, W / 2, 52);

  canvas.setFont(&fonts::FreeSansBold9pt7b);
  canvas.setTextColor(C_CYAN);
  canvas.drawString("MHz", W / 2, 74);

  const int bx = 16, by = 90, bw = W - 32, bh = 6;
  canvas.fillRoundRect(bx, by, bw, bh, 3, C_PANEL2);
  int fw = (int)(bw * scanProgress);
  if (fw < 4) fw = 4;
  if (fw > bw) fw = bw;
  canvas.fillRoundRect(bx, by, fw, bh, 3, C_CYAN);

  canvas.setFont(&fonts::FreeSansBold9pt7b);
  canvas.setTextColor(C_DIM);
  snprintf(b, sizeof(b), "%d%%", (int)(scanProgress * 100));
  canvas.drawString(b, W / 2, by + 16);

  canvas.setFont(&fonts::FreeSans9pt7b);
  canvas.setTextColor(C_FAINT);
  canvas.drawString("DEL : stop scanning", W / 2, 122);
}

void drawUI() {
  if (scanActive) {
    drawScanOverlay();
    canvas.pushSprite(0, 0);
    return;
  }
  canvas.fillScreen(C_BG);
  if (entering) {
    drawEntryModal();
  } else {
    drawHeader();
    drawFrequency();
    drawRuler();
    drawStatusRow();
    drawFooter();
  }
  canvas.pushSprite(0, 0);
  dirty = false;
}

// ------------------------------------------------------------------ SD preset list
bool loadSavedStationList(bool showErrors) {
  savedStationCount = 0;
  File file = SD.open(stationsFile, FILE_READ);
  if (!file) {
    if (showErrors) toast("RadioSta.txt missing");
    return false;
  }
  while (file.available() && savedStationCount < maxStations) {
    String line = file.readStringUntil('\n');
    line.trim();
    if (line.length() == 0 || line.startsWith("#")) continue;
    int commaIndex = line.indexOf(',');
    if (commaIndex <= 0) continue;
    double savedFrequency = roundedFrequency(line.substring(0, commaIndex).toFloat());
    String name = line.substring(commaIndex + 1);
    name.trim();
    if (savedFrequency >= bottomFrequency && savedFrequency <= topFrequency &&
        findSavedIndex(savedFrequency) < 0) {
      savedStationFrequencies[savedStationCount] = savedFrequency;
      savedStationNames[savedStationCount] =
          name.length() > maxStationNameLength ? name.substring(0, maxStationNameLength) : name;
      savedStationCount++;
    }
  }
  file.close();
  if (savedStationCount == 0 && showErrors) toast("No valid saved stations");
  return savedStationCount > 0;
}

bool writeSavedStationListToSd() {
  if (!sdAvailable) return false;
  SD.remove(stationsTempFile);
  File file = SD.open(stationsTempFile, FILE_WRITE);
  if (!file) return false;
  for (int i = 0; i < savedStationCount; i++) {
    file.printf("%.2f,%s\n", savedStationFrequencies[i], savedStationNames[i].c_str());
  }
  file.close();
  SD.remove(stationsFile);
  return SD.rename(stationsTempFile, stationsFile);
}

void copySavedStationsToNavigation() {
  stationCount = savedStationCount;
  for (int i = 0; i < savedStationCount; i++) {
    stationFrequencies[i] = savedStationFrequencies[i];
    stationNames[i] = savedStationNames[i];
    stationLevels[i] = 0;
  }
}

void saveCurrentStation() {
  if (!sdAvailable) { toast("SD not found"); return; }
  double savedFrequency = roundedFrequency(clampFrequency(frequency));
  if (findSavedIndex(savedFrequency) >= 0) { toast("Already saved"); return; }
  if (savedStationCount >= maxStations) { toast("Save list full"); return; }

  char stationLabel[12];
  snprintf(stationLabel, sizeof(stationLabel), "%.2f", savedFrequency);
  savedStationFrequencies[savedStationCount] = savedFrequency;
  savedStationNames[savedStationCount] = stationLabel;
  savedStationCount++;
  if (!writeSavedStationListToSd()) {
    savedStationCount--;
    toast("Save failed");
    return;
  }
  if (currentMode == SAVED) copySavedStationsToNavigation();
  toast("Saved %.2f", savedFrequency);
}

void deleteCurrentStation() {
  if (!sdAvailable) { toast("SD not found"); return; }
  double deletedFrequency = roundedFrequency(clampFrequency(frequency));
  int savedIndex = findSavedIndex(deletedFrequency);
  if (savedIndex < 0) { toast("Not saved"); return; }

  int navIdxBefore = findNavIndex(deletedFrequency);
  double removedFrequency = savedStationFrequencies[savedIndex];
  String removedName = savedStationNames[savedIndex];
  for (int i = savedIndex; i < savedStationCount - 1; i++) {
    savedStationFrequencies[i] = savedStationFrequencies[i + 1];
    savedStationNames[i] = savedStationNames[i + 1];
  }
  savedStationCount--;
  if (!writeSavedStationListToSd()) {
    for (int i = savedStationCount; i > savedIndex; i--) {
      savedStationFrequencies[i] = savedStationFrequencies[i - 1];
      savedStationNames[i] = savedStationNames[i - 1];
    }
    savedStationFrequencies[savedIndex] = removedFrequency;
    savedStationNames[savedIndex] = removedName;
    savedStationCount++;
    toast("Delete failed");
    return;
  }
  if (currentMode == SAVED) {
    copySavedStationsToNavigation();
    if (stationCount > 0) {
      int newIdx = navIdxBefore < 0 ? 0 : navIdxBefore;
      if (newIdx >= stationCount) newIdx = stationCount - 1;
      frequency = stationFrequencies[newIdx];
      tuneFrequency(frequency);
    }
  }
  toast("Deleted %.2f", deletedFrequency);
}

// ------------------------------------------------------------------ scan / seek
void prescanStations() {
  radio.setMuted(true);
  double candF[maxStations];
  short candL[maxStations];
  int n = 0;
  scanActive = true;
  scanFound = 0;
  scanProgress = 0;
  bool cancelled = false;
  unsigned long lastDraw = 0;
  double f = bottomFrequency;

  while (f <= topFrequency + 0.0005) {
    frequency = roundedFrequency(f);
    radio.setFrequency(frequency);
    unsigned long t0 = millis();
    while (millis() - t0 < scanSettleMs) {
      M5Cardputer.update();
      pollSerial();
      if (M5Cardputer.Keyboard.keysState().del) { cancelled = true; break; }
      delay(5);
    }
    if (cancelled) break;
    radio.update();
    short lvl = radio.rawLevel();
    if (isStationCandidate(lvl, radio.isStereo()) && n < maxStations) {
      candF[n] = frequency;
      candL[n] = lvl;
      n++;
    }
    scanFound = n;
    scanProgress = (float)((f - bottomFrequency) / (topFrequency - bottomFrequency));
    if (millis() - lastDraw > 40 || cancelled) {
      lastDraw = millis();
      drawUI();
    }
    f += scanStep;
  }

  radio.setMuted(true);
  scanActive = false;
  stationCount = 0;
  // merge adjacent hits (keep the strongest within 0.26 MHz)
  for (int i = 0; i < n; i++) {
    if (stationCount > 0 && candF[i] - stationFrequencies[stationCount - 1] <= 0.26) {
      if (candL[i] > stationLevels[stationCount - 1]) {
        stationFrequencies[stationCount - 1] = candF[i];
        stationLevels[stationCount - 1] = candL[i];
      }
    } else {
      stationFrequencies[stationCount] = candF[i];
      stationLevels[stationCount] = candL[i];
      stationNames[stationCount] = "";
      stationCount++;
    }
  }
  radio.setMuted(muted);
  scanProgress = 1.0f;

  if (cancelled) {
    markTuned();
    toast("Scan stopped");
  } else if (stationCount > 0) {
    frequency = stationFrequencies[0];
    tuneFrequency(frequency);
    toast("Found %d stations", stationCount);
  } else {
    frequency = bottomFrequency;
    tuneFrequency(frequency);
    toast("No stations found");
  }
  dirty = true;
  drawUI();
}

void addScannedStation(double f, short lvl) {
  if (findNavIndex(f) >= 0) return;
  if (stationCount >= maxStations) return;
  int pos = 0;
  while (pos < stationCount && stationFrequencies[pos] < f) pos++;
  for (int i = stationCount; i > pos; i--) {
    stationFrequencies[i] = stationFrequencies[i - 1];
    stationLevels[i] = stationLevels[i - 1];
    stationNames[i] = stationNames[i - 1];
  }
  stationFrequencies[pos] = roundedFrequency(f);
  stationLevels[pos] = lvl;
  stationNames[pos] = "";
  stationCount++;
}

void seekStation(int dir) {
  if (scanActive) return;
  double f = frequency;
  bool found = false;
  bool cancelled = false;
  double foundF = f;
  short foundL = 0;

  radio.setMuted(true);
  toast(dir > 0 ? "SEEKING >>" : "SEEKING <<");
  drawUI();

  int maxSteps = (int)round((topFrequency - bottomFrequency) / scanStep) + 1;
  for (int step = 0; step < maxSteps; step++) {
    f = roundedFrequency(f + dir * scanStep);
    if (f > topFrequency + 0.0005 || f < bottomFrequency - 0.0005) break;
    frequency = f;
    radio.setFrequency(f);
    unsigned long t0 = millis();
    while (millis() - t0 < scanSettleMs) {
      M5Cardputer.update();
      pollSerial();
      if (M5Cardputer.Keyboard.keysState().del) { cancelled = true; break; }
      delay(5);
    }
    if (cancelled) break;
    radio.update();
    short lvl = radio.rawLevel();
    if (isStationCandidate(lvl, radio.isStereo())) {
      delay(25);
      M5Cardputer.update();
      radio.update();
      if (isStationCandidate(radio.rawLevel(), radio.isStereo())) {
        found = true;
        foundF = f;
        foundL = radio.rawLevel();
        break;
      }
    }
    drawUI();
  }

  radio.setMuted(muted);
  if (found) {
    frequency = foundF;
    tuneFrequency(frequency);
    if (currentMode == SCANNED) addScannedStation(foundF, foundL);
    toast("Found %.2f", foundF);
  } else if (cancelled) {
    tuneFrequency(frequency);
    toast("Seek stopped");
  } else {
    tuneFrequency(frequency);
    toast("No station found");
  }
  dirty = true;
  drawUI();
}

// ------------------------------------------------------------------ actions
void toggleMute() {
  muted = !muted;
  radio.setMuted(muted);
  toast(muted ? "Muted" : "Audio on");
  dirty = true;
}

void toggleForcedMono() {
  forcedMono = !forcedMono;
  radio.setForcedMono(forcedMono);
  if (forcedMono) { stereoShown = false; stereoCount = 0; }
  toast(forcedMono ? "Forced mono" : "Stereo allowed");
  dirty = true;
}

void tuneBy(double step) {
  frequency = roundedFrequency(frequency + step);
  if (frequency > topFrequency + 0.0005) frequency = bottomFrequency;
  if (frequency < bottomFrequency - 0.0005) frequency = topFrequency;
  tuneFrequency(frequency);
  dirty = true;
}

void retune() {
  frequency = roundedFrequency(clampFrequency(frequency));
  tuneFrequency(frequency);
  dirty = true;
}

void handleNextPrev(int dir) {
  if (stationCount <= 0) { toast("No station list"); return; }
  int idx = findNavIndex(frequency);
  if (idx < 0) idx = (dir > 0) ? stationCount - 1 : 0;
  idx = (idx + dir + stationCount) % stationCount;
  frequency = stationFrequencies[idx];
  tuneFrequency(frequency);
  dirty = true;
}

void cycleMode() {
  currentMode = (currentMode == SCANNED) ? SAVED : SCANNED;
  if (currentMode == SCANNED) {
    prescanStations();
  } else if (sdAvailable) {
    loadSavedStationList(true);
    copySavedStationsToNavigation();
    if (stationCount > 0) {
      frequency = stationFrequencies[0];
      tuneFrequency(frequency);
    } else {
      toast("No saved stations");
    }
    dirty = true;
  } else {
    stationCount = 0;
    toast("SD not found");
    dirty = true;
  }
}

void rescanOrReload() {
  if (currentMode == SCANNED) {
    prescanStations();
    return;
  }
  if (!sdAvailable) { toast("SD not found"); return; }
  loadSavedStationList(true);
  copySavedStationsToNavigation();
  if (stationCount > 0) {
    frequency = stationFrequencies[0];
    retune();
  }
  toast("Loaded %d stations", stationCount);
  dirty = true;
}

// ------------------------------------------------------------------ manual entry
void appendEntry(char c) {
  if (c == '.') {
    if (entryText.indexOf('.') >= 0) return;
    if (entryText.length() == 0) entryText = "0";
  }
  if (entryText.length() >= 6) return;
  entryText += c;
  dirty = true;
}

void beginEntry(char first) {
  entering = true;
  entryText = "";
  appendEntry(first);
}

void backspaceEntry() {
  if (entryText.length() == 0) { entering = false; dirty = true; return; }
  entryText.remove(entryText.length() - 1);
  dirty = true;
}

void cancelEntry() {
  entering = false;
  entryText = "";
  dirty = true;
}

void confirmEntry() {
  if (entryText.length() == 0) { cancelEntry(); return; }
  double v = roundedFrequency(entryText.toFloat());
  if (v < bottomFrequency || v > topFrequency) { toast("Out of band"); return; }
  entering = false;
  entryText = "";
  frequency = v;
  tuneFrequency(frequency);
  dirty = true;
}

// ------------------------------------------------------------------ Fn keys
// Stand-in for volume (TEA5767 has no volume register). Re-point here when a
// volume controller exists: adjustVolume(int direction) is the only call site.
void adjustBrightness(int dir) {
  int b = (int)brightness + dir * 32;
  if (b < 16) b = 16;
  if (b > 255) b = 255;
  brightness = (uint8_t)b;
  M5Cardputer.Display.setBrightness(brightness);
  toast("Light %d%%", brightness * 100 / 255);
  dirty = true;
}

// ------------------------------------------------------------------ keyboard / serial
std::string prevWord;
bool prevEnter = false;
bool prevDel = false;
char simKey = 0;
bool simEnter = false;
bool simDel = false;

void handleChar(char c) {
  if (c == 'c') { cycleMode(); return; }
  if (c == 'm') { toggleMute(); return; }
  if (c == 'f') { toggleForcedMono(); return; }
  if (c == 'd') { saveCurrentStation(); return; }
  if (c == 'x') { deleteCurrentStation(); return; }
  if (c == '/') { handleNextPrev(+1); return; }
  if (c == ',') { handleNextPrev(-1); return; }
  if (c == ']') { seekStation(+1); return; }
  if (c == '[') { seekStation(-1); return; }
  if (c == 's') { rescanOrReload(); return; }
  if (c == 'o') { cycleRxProfile(); saveSettings(); return; }
  if (c == 'g') { cycleImageSide(); saveSettings(); return; }
  if (c == '.') { tuneBy(-fineTuneStep); return; }
  if (c == ';') { tuneBy(+fineTuneStep); return; }
  if (c == '`') { return; }
  if (c >= '0' && c <= '9') { beginEntry(c); return; }
  if (c == '-') { beginEntry('.'); return; }
}

void handleKeys() {
  auto& ks = M5Cardputer.Keyboard.keysState();
  std::string cur;
  cur.reserve(ks.word.size());
  for (char c : ks.word) cur.push_back(c);

  std::string newChars;
  {
    std::string tmp = prevWord;
    for (char c : cur) {
      size_t p = tmp.find(c);
      if (p == std::string::npos) newChars.push_back(c);
      else tmp.erase(p, 1);
    }
  }
  bool enterNew = ks.enter && !prevEnter;
  bool delNew = ks.del && !prevDel;
  prevWord = cur;
  prevEnter = ks.enter;
  prevDel = ks.del;

  if (simKey) { newChars.push_back(simKey); simKey = 0; }
  if (simEnter) { enterNew = true; simEnter = false; }
  if (simDel) { delNew = true; simDel = false; }

  if (entering) {
    for (char c : newChars) {
      if (c >= '0' && c <= '9') appendEntry(c);
      else if (c == '-') appendEntry('.');
      else if (c == '`') cancelEntry();
    }
    if (delNew) backspaceEntry();
    if (enterNew) confirmEntry();
    return;
  }

  if (ks.fn) {
    for (char c : newChars) {
      if (c == '+' || c == '=') adjustBrightness(+1);
      else if (c == '-') adjustBrightness(-1);
    }
    return;
  }

  for (char raw : newChars) {
    handleChar((char)tolower((unsigned char)raw));
  }
  if (enterNew) {
    if (showMessage) { showMessage = false; dirty = true; }
    else retune();
  }
}

void dumpScreenshot() {
  const uint8_t* px = (const uint8_t*)canvas.getBuffer();
  Serial.print("SHOTSTART 240 135 16\n");
  Serial.write(px, (size_t)W * H * 2);
  Serial.print("\nSHOTEND\n");
  Serial.flush();
}

String serialLine;

void processSerial(const String& line) {
  if (line == "SHOT") { dumpScreenshot(); return; }
  if (line == "KF+") { adjustBrightness(+1); return; }
  if (line == "KF-") { adjustBrightness(-1); return; }
  if (line == "K!") { simEnter = true; return; }
  if (line == "K@") { simDel = true; return; }
  if (line.startsWith("K ")) { simKey = line.charAt(2); return; }
}

void pollSerial() {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      processSerial(serialLine);
      serialLine = "";
    } else if (serialLine.length() < 24) {
      serialLine += c;
    }
  }
}

// ------------------------------------------------------------------ setup / loop
void setup() {
  Serial.begin(115200);
  Wire.begin(i2cSdaPin, i2cSclPin);

  auto cfg = M5.config();
  M5Cardputer.begin(cfg, true);
  // M5GFX 0.3.x 为 Cardputer 面板配置了 rotation_offset=1（135x240 原生竖屏），
  // setRotation(0) 才是 240x135 的横向正向显示。这里自适应挑选能得到 240x135 的旋转值。
  M5Cardputer.Display.setRotation(0);
  if (M5Cardputer.Display.width() != W || M5Cardputer.Display.height() != H) {
    M5Cardputer.Display.setRotation(1);
  }
  Serial.printf("Display rotation=%d size=%dx%d\n", M5Cardputer.Display.getRotation(),
                M5Cardputer.Display.width(), M5Cardputer.Display.height());
  M5Cardputer.Display.setBrightness(brightness);
  M5Cardputer.Display.clear();

  canvas.setPsram(false);
  canvas.setColorDepth(16);
  if (!canvas.createSprite(W, H)) {
    Serial.println("canvas alloc failed");
  }

  if (!radio.begin(&Wire)) {
    Serial.println("TEA5767 not found on I2C");
  }
  radio.set32kCrystal(true);
  radio.setStereoNoiseCancel(true);
  radio.setHighCut(true);
  radio.setSoftMute(true);

  SPI.begin(sdSpiSckPin, sdSpiMisoPin, sdSpiMosiPin, sdSpiCsPin);
  sdAvailable = SD.begin(sdSpiCsPin, SPI, sdSpiFrequency);
  if (sdAvailable) {
    loadSavedStationList(false);
    loadSettings();
  }
  applyReceptionProfile(false);

  if (currentMode == SAVED && !sdAvailable) {
    currentMode = SCANNED;
    toast("No SD card - scan mode");
  }

  if (currentMode == SCANNED) {
    prescanStations();
  } else {
    copySavedStationsToNavigation();
    if (stationCount > 0) {
      frequency = stationFrequencies[0];
    } else {
      toast("No saved stations");
    }
    // 即使没有已存台，上电也要把调谐字写进芯片，否则芯片停在默认状态，读数无意义
    tuneFrequency(frequency);
    dirty = true;
    drawUI();
  }
  dirty = true;
}

void loop() {
  M5Cardputer.update();
  pollSerial();
  handleKeys();
  serviceTuning();

  unsigned long now = millis();
  if (showMessage && (now - messageStartTime >= messageDuration)) {
    showMessage = false;
    dirty = true;
  }
  // Fast status polling for 900 ms after a retune, then 180 ms (v2.0/v2.1).
  unsigned long interval = (now - lastTuneMs < 900) ? 35 : 180;
  if (now - lastStatusPoll >= interval) {
    lastStatusPoll = now;
    if (!scanActive) {
      if (radio.update()) updateStereoIndicator();
      dirty = true;
    }
  }
  if (dirty && !scanActive) drawUI();
  delay(5);
}
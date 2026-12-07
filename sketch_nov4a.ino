#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SH110X.h>
#include <FluxGarage_RoboEyes.h>

// =====================================================
// C.A.P. 1.0 — STUDBUD (v3 + Audio Buzzer)
// Arduino Uno + OLED SH1106 + FluxGarage RoboEyes + Active Buzzer
// =====================================================

enum ActivityState : uint8_t;
struct Button;

// ---------------- OLED ----------------
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define ROBOEYES_FPS 30

Adafruit_SH1106G display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
RoboEyes<Adafruit_SH1106G> roboEyes(display);

// ---------------- PIN ----------------
const byte IR_PIN = 2;
const byte NEXT_PIN = 3;
const byte SELECT_PIN = 4;
const byte BUZZER_PIN = 5;       // Pin untuk Active Buzzer (via Transistor)
const byte IR_ACTIVE_LEVEL = LOW;

// ---------------- TIMING ----------------
const uint32_t SHORT_BREAK = 5UL * 60UL * 1000UL;
const uint32_t LONG_BREAK = 15UL * 60UL * 1000UL;
const uint32_t BLURT_PREP_DURATION = 5UL * 60UL * 1000UL;
const uint32_t BLURT_RECALL_DURATION = 5UL * 60UL * 1000UL;
const uint32_t BLURT_REVIEW_DURATION = 3UL * 60UL * 1000UL;

const uint32_t BUTTON_DEBOUNCE = 25;
const uint32_t LONG_PRESS_TIME = 850;
const uint32_t IR_CLEAR_TIME = 400;      
const uint32_t ANGRY_DURATION = 2500;    
const uint32_t TIMER_RENDER_INTERVAL = 200;
const uint32_t FACE_RENDER_INTERVAL = 33;

// ---------------- BUTTON ----------------
struct Button {
  uint8_t pin;
  bool lastReading;
  bool stableState;
  uint32_t lastChange;
  uint32_t pressedAt;
  bool pressedEvent;
  bool releasedEvent;
  bool longFired;
  bool longEvent;
};

Button nextButton = {NEXT_PIN, HIGH, HIGH, 0, 0, false, false, false, false};
Button selectButton = {SELECT_PIN, HIGH, HIGH, 0, 0, false, false, false, false};

void updateButton(Button &button, uint32_t now) {
  button.pressedEvent = false;
  button.releasedEvent = false;
  button.longEvent = false;

  bool reading = digitalRead(button.pin);

  if (reading != button.lastReading) {
    button.lastChange = now;
    button.lastReading = reading;
  }

  if (now - button.lastChange >= BUTTON_DEBOUNCE) {
    if (reading != button.stableState) {
      button.stableState = reading;
      if (button.stableState == LOW) {
        button.pressedAt = now;
        button.longFired = false;
        button.pressedEvent = true;
      } else {
        button.releasedEvent = true;
      }
    }
  }

  if (button.stableState == LOW && !button.longFired &&
      now - button.pressedAt >= LONG_PRESS_TIME) {
    button.longFired = true;
    button.longEvent = true;
  }
}

// ---------------- ACTIVITY STATE ----------------
enum ActivityState : uint8_t {
  MENU,
  FOCUS_ACTIVE,
  FOCUS_COMPLETED,
  BREAK_ACTIVE,
  BREAK_COMPLETED,
  BLURT_PREPARATION,
  BLURT_RECALL,
  BLURT_REVIEW,
  BLURT_COMPLETED,
  READING_READY,
  READING_ACTIVE,
  READING_PAUSED,
  STATISTICS,
  SETTINGS
};

ActivityState activity = MENU;

enum DisplayState { FACE_DISPLAY, TIMER_DISPLAY };
DisplayState displayState = FACE_DISPLAY;   

// ---------------- ANIMATION ----------------
bool angryActive = false;
uint32_t angryStart = 0;
uint32_t lastRender = 0;

bool angrySoundActive = false;
uint32_t angrySoundStart = 0;

const uint32_t ANGRY_SOUND_DURATION = 2200;

// ---------------- TIMER ----------------
uint32_t phaseStart = 0;
uint32_t phaseDuration = 0;
uint32_t readingStart = 0;
uint32_t readingElapsed = 0;

// ---------------- INFRARED ----------------
bool irPresent = false;        
bool irClearTiming = false;
uint32_t irClearStart = 0;

// ---------------- MENU (disimpan di FLASH) ----------------
const byte MENU_COUNT = 5;
byte menuIndex = 0;

const char mn0[] PROGMEM = "FOCUS MODE";
const char mn1[] PROGMEM = "BLURTING";
const char mn2[] PROGMEM = "READING";
const char mn3[] PROGMEM = "STATISTICS";
const char mn4[] PROGMEM = "SETTINGS";

const char* const menuNames[MENU_COUNT] PROGMEM = {mn0, mn1, mn2, mn3, mn4};

const __FlashStringHelper* getMenuName(byte i) {
  return (const __FlashStringHelper*)pgm_read_ptr(&menuNames[i]);
}

// ---------------- SETTINGS ----------------
const uint16_t focusPresets[] = {25, 30, 45};
const byte FOCUS_PRESET_COUNT = 3;
byte focusPresetIndex = 0;

uint32_t getFocusDuration() {
  return (uint32_t)focusPresets[focusPresetIndex] * 60UL * 1000UL;
}

// ---------------- STATISTICS ----------------
struct StudyStatistics {
  uint32_t focusSeconds;
  uint32_t breakSeconds;
  uint32_t readingSeconds;
  uint32_t blurtingSeconds;
  uint16_t completedFocus;
  uint16_t completedBlurting;
  uint16_t interruptedSessions;
};

StudyStatistics stats = {0, 0, 0, 0, 0, 0, 0};
uint16_t focusCycle = 0;
byte statisticsPage = 0;

// =====================================================
// AUDIO HELPERS (Active Buzzer di Pin 5)
// =====================================================

void soundClick() {
  digitalWrite(BUZZER_PIN, HIGH);
  delay(35);
  digitalWrite(BUZZER_PIN, LOW);
}

void soundSelect() {
  digitalWrite(BUZZER_PIN, HIGH);
  delay(80);
  digitalWrite(BUZZER_PIN, LOW);
  delay(50);
  digitalWrite(BUZZER_PIN, HIGH);
  delay(120);
  digitalWrite(BUZZER_PIN, LOW);
}

void soundComplete() {
  digitalWrite(BUZZER_PIN, HIGH);
  delay(150);
  digitalWrite(BUZZER_PIN, LOW);
  delay(100);
  digitalWrite(BUZZER_PIN, HIGH);
  delay(150);
  digitalWrite(BUZZER_PIN, LOW);
  delay(100);
  digitalWrite(BUZZER_PIN, HIGH);
  delay(300);
  digitalWrite(BUZZER_PIN, LOW);
}


void soundAngry() {
  digitalWrite(BUZZER_PIN, HIGH);
  delay(450);
  digitalWrite(BUZZER_PIN, LOW);
}


// =====================================================
// DISPLAY HELPERS
// =====================================================

void forceRender() {
  lastRender = millis() - TIMER_RENDER_INTERVAL - 1;
}

void centerText(const char* text, int16_t y, uint8_t textSize) {
  int16_t x1, y1;
  uint16_t w, h;
  display.setTextSize(textSize);
  display.getTextBounds(text, 0, y, &x1, &y1, &w, &h);
  display.setCursor((SCREEN_WIDTH - w) / 2, y);
  display.print(text);
}

void centerText(const __FlashStringHelper* text, int16_t y, uint8_t textSize) {
  int16_t x1, y1;
  uint16_t w, h;
  display.setTextSize(textSize);
  display.getTextBounds(text, 0, y, &x1, &y1, &w, &h);
  display.setCursor((SCREEN_WIDTH - w) / 2, y);
  display.print(text);
}

void formatTime(uint32_t milliseconds, char* output, size_t outputSize) {
  uint32_t totalSeconds = milliseconds / 1000UL;
  uint16_t minutes = totalSeconds / 60UL;
  byte seconds = totalSeconds % 60UL;
  snprintf(output, outputSize, "%02u:%02u", minutes, seconds);
}

uint32_t getRemainingTime(uint32_t now) {
  uint32_t elapsed = now - phaseStart;
  if (elapsed >= phaseDuration) return 0;
  return phaseDuration - elapsed;
}

bool isStudyActive() {
  return activity == FOCUS_ACTIVE ||
         activity == BLURT_PREPARATION ||
         activity == BLURT_RECALL ||
         activity == BLURT_REVIEW;
}

// =====================================================
// ROBOEYES SYSTEM
// =====================================================

void applyFaceMood() {
  if (angryActive) return;

  switch (activity) {
    case MENU:
      roboEyes.setMood(DEFAULT);
      roboEyes.setIdleMode(ON, 2, 2);
      roboEyes.setCuriosity(ON);
      break;

    case FOCUS_ACTIVE:
    case BLURT_PREPARATION:
    case BLURT_RECALL:
    case BLURT_REVIEW:
      roboEyes.setMood(DEFAULT);
      roboEyes.setIdleMode(OFF, 0, 0);
      roboEyes.setCuriosity(OFF);
      break;

    case FOCUS_COMPLETED:
    case BLURT_COMPLETED:
      roboEyes.setMood(HAPPY);
      roboEyes.setIdleMode(OFF, 0, 0);
      break;

    case BREAK_ACTIVE:
      roboEyes.setMood(DEFAULT);
      roboEyes.setIdleMode(ON, 3, 2);
      roboEyes.setCuriosity(ON);
      break;

    case READING_ACTIVE:
    case READING_PAUSED:
      roboEyes.setMood(DEFAULT);
      roboEyes.setIdleMode(ON, 3, 2);
      break;

    case BREAK_COMPLETED:
    case READING_READY:
    case STATISTICS:
    case SETTINGS:
      roboEyes.setMood(DEFAULT);
      roboEyes.setIdleMode(OFF, 0, 0);
      break;
  }
}



void startAngry(uint32_t now) {
  if (angryActive) return;

  angryActive = true;
  angryStart = now;
  stats.interruptedSessions++;

  // AUDIO LANGSUNG AKTIF
  digitalWrite(BUZZER_PIN, HIGH);
  angrySoundStart = now;
  angrySoundActive = true;

  // Wajah di tengah
  roboEyes.setCuriosity(OFF);
  roboEyes.setPosition(DEFAULT);
  roboEyes.setMood(ANGRY);
  roboEyes.setIdleMode(OFF, 0, 0);

  roboEyes.setHFlicker(ON, 3);
  roboEyes.setVFlicker(ON, 1);

  displayState = FACE_DISPLAY;
  forceRender();
}




void updateAngry(uint32_t now) {

  // AUDIO NON-BLOCKING
  if (angrySoundActive &&
      now - angrySoundStart >= ANGRY_SOUND_DURATION) {

    digitalWrite(BUZZER_PIN, LOW);
    angrySoundActive = false;
  }

  if (!angryActive) return;

  if (now - angryStart >= ANGRY_DURATION) {
    angryActive = false;

    roboEyes.setHFlicker(OFF, 0);
    roboEyes.setVFlicker(OFF, 0);

    applyFaceMood();

    bool raw = digitalRead(IR_PIN) == IR_ACTIVE_LEVEL;
    irPresent = raw;
    irClearTiming = false;

    if (isStudyActive()) {
      displayState = TIMER_DISPLAY;
    } else if (activity == BREAK_ACTIVE ||
               activity == BREAK_COMPLETED) {
      displayState = FACE_DISPLAY;
    } else {
      displayState = raw ? TIMER_DISPLAY : FACE_DISPLAY;
    }

    forceRender();
  }
}

// =====================================================
// INFRARED SYSTEM
// =====================================================

void updateInfrared(uint32_t now) {
  if (angryActive) return;

  if (isStudyActive()) {
    if (displayState != TIMER_DISPLAY) {
      displayState = TIMER_DISPLAY;
      forceRender();
    }
    return;
  }

  if (activity == BREAK_ACTIVE || activity == BREAK_COMPLETED) {
    if (displayState != FACE_DISPLAY) {
      displayState = FACE_DISPLAY;
      forceRender();
    }
    return;
  }

  if (activity != MENU) return;

  bool raw = digitalRead(IR_PIN) == IR_ACTIVE_LEVEL;

  if (raw) {
    irClearTiming = false;
    if (!irPresent) {
      irPresent = true;
      displayState = TIMER_DISPLAY;
      forceRender();
    }
  } else if (irPresent) {
    if (!irClearTiming) {
      irClearTiming = true;
      irClearStart = now;
    }
    if (now - irClearStart >= IR_CLEAR_TIME) {
      irPresent = false;
      irClearTiming = false;
      displayState = FACE_DISPLAY;
      forceRender();
    }
  }
}

// =====================================================
// ACTIVITY CONTROL
// =====================================================

void startCountdown(ActivityState newActivity, uint32_t duration, uint32_t now) {
  activity = newActivity;
  phaseStart = now;
  phaseDuration = duration;

  if (isStudyActive()) {
    displayState = TIMER_DISPLAY;
  }

  applyFaceMood();
  forceRender();
}

void startFocus(uint32_t now) {
  soundSelect();
  startCountdown(FOCUS_ACTIVE, getFocusDuration(), now);
}

void startBreak(uint32_t now) {
  soundSelect();
  uint32_t duration = (focusCycle > 0 && focusCycle % 4 == 0) ? LONG_BREAK : SHORT_BREAK;
  startCountdown(BREAK_ACTIVE, duration, now);

  displayState = FACE_DISPLAY;
  forceRender();
}

void startBlurting(uint32_t now) {
  soundSelect();
  startCountdown(BLURT_PREPARATION, BLURT_PREP_DURATION, now);
}

void startReading() {
  soundSelect();
  readingElapsed = 0;
  readingStart = 0;
  activity = READING_READY;
  applyFaceMood();
}

// =====================================================
// TIMER ENGINE
// =====================================================

void updateActivityTimer(uint32_t now) {
  switch (activity) {

    case FOCUS_ACTIVE:
      if (getRemainingTime(now) == 0) {
        soundComplete();
        stats.focusSeconds += phaseDuration / 1000UL;
        stats.completedFocus++;
        focusCycle++;
        activity = FOCUS_COMPLETED;
        displayState = FACE_DISPLAY;
        applyFaceMood();
        forceRender();
      }
      break;

    case BREAK_ACTIVE:
      if (getRemainingTime(now) == 0) {
        soundComplete();
        stats.breakSeconds += phaseDuration / 1000UL;
        activity = BREAK_COMPLETED;
        displayState = FACE_DISPLAY;
        applyFaceMood();
        forceRender();
      }
      break;

    case BLURT_PREPARATION:
      if (getRemainingTime(now) == 0) {
        soundComplete();
        stats.blurtingSeconds += BLURT_PREP_DURATION / 1000UL;
        startCountdown(BLURT_RECALL, BLURT_RECALL_DURATION, now);
      }
      break;

    case BLURT_RECALL:
      if (getRemainingTime(now) == 0) {
        soundComplete();
        stats.blurtingSeconds += BLURT_RECALL_DURATION / 1000UL;
        startCountdown(BLURT_REVIEW, BLURT_REVIEW_DURATION, now);
      }
      break;

    case BLURT_REVIEW:
      if (getRemainingTime(now) == 0) {
        soundComplete();
        stats.blurtingSeconds += BLURT_REVIEW_DURATION / 1000UL;
        stats.completedBlurting++;
        activity = BLURT_COMPLETED;
        applyFaceMood();
      }
      break;

    default:
      break;
  }
}

// =====================================================
// RETURN TO MENU
// =====================================================

void returnToMenu() {
  soundClick();
  activity = MENU;
  applyFaceMood();

  bool raw = digitalRead(IR_PIN) == IR_ACTIVE_LEVEL;
  irPresent = raw;
  irClearTiming = false;
  displayState = raw ? TIMER_DISPLAY : FACE_DISPLAY;
  forceRender();
}

// =====================================================
// MENU CONTROL
// =====================================================

void handleMenuButtons(uint32_t now) {
  if (nextButton.pressedEvent) {
    soundClick();
    menuIndex++;
    if (menuIndex >= MENU_COUNT) menuIndex = 0;
  }

  if (selectButton.pressedEvent) {
    switch (menuIndex) {
      case 0: startFocus(now); break;
      case 1: startBlurting(now); break;
      case 2: startReading(); break;
      case 3:
        soundSelect();
        statisticsPage = 0;
        activity = STATISTICS;
        applyFaceMood();
        break;
      case 4:
        soundSelect();
        activity = SETTINGS;
        applyFaceMood();
        break;
    }
  }
}

// =====================================================
// BUTTON BEHAVIOR
// =====================================================

void handleButtons(uint32_t now) {

  if (isStudyActive()) {
    if (nextButton.pressedEvent || selectButton.pressedEvent) {
      startAngry(now);
    }
    return;
  }

  if (activity == MENU) {
    handleMenuButtons(now);
    return;
  }

  if (activity == FOCUS_COMPLETED) {
    if (selectButton.pressedEvent) startBreak(now);
    return;
  }

  if (activity == BREAK_ACTIVE) {
    if (nextButton.pressedEvent) returnToMenu();
    return;
  }

  if (activity == BREAK_COMPLETED) {
    if (nextButton.pressedEvent) {
      returnToMenu();
      return;
    }
    if (selectButton.pressedEvent) startFocus(now);
    return;
  }

  if (activity == BLURT_COMPLETED) {
    if (selectButton.pressedEvent) returnToMenu();
    return;
  }

  if (activity == READING_READY) {
    if (selectButton.pressedEvent) {
      soundSelect();
      readingStart = now;
      activity = READING_ACTIVE;
      applyFaceMood();
    }
    if (nextButton.pressedEvent) returnToMenu();
    return;
  }

  if (activity == READING_ACTIVE) {
    if (selectButton.pressedEvent) {
      soundClick();
      readingElapsed += now - readingStart;
      activity = READING_PAUSED;
      applyFaceMood();
    }
    if (nextButton.pressedEvent) {
      readingElapsed += now - readingStart;
      stats.readingSeconds += readingElapsed / 1000UL;
      returnToMenu();
    }
    return;
  }

  if (activity == READING_PAUSED) {
    if (selectButton.pressedEvent) {
      soundSelect();
      readingStart = now;
      activity = READING_ACTIVE;
      applyFaceMood();
    }
    if (nextButton.pressedEvent) {
      stats.readingSeconds += readingElapsed / 1000UL;
      returnToMenu();
    }
    return;
  }

  if (activity == STATISTICS) {
    if (nextButton.pressedEvent) {
      soundClick();
      statisticsPage++;
      if (statisticsPage > 5) statisticsPage = 0;
    }
    if (selectButton.pressedEvent) returnToMenu();
    return;
  }

  if (activity == SETTINGS) {
    if (nextButton.pressedEvent) {
      soundClick();
      focusPresetIndex++;
      if (focusPresetIndex >= FOCUS_PRESET_COUNT) focusPresetIndex = 0;
    }
    if (selectButton.pressedEvent) returnToMenu();
    return;
  }
}

// =====================================================
// DISPLAY SCREENS (teks)
// =====================================================

void drawCountdownScreen(const __FlashStringHelper* label, uint32_t remaining) {
  char timeBuffer[8];
  formatTime(remaining, timeBuffer, sizeof(timeBuffer));

  centerText(label, 5, 1);
  display.drawLine(12, 19, 116, 19, SH110X_WHITE);
  centerText(timeBuffer, 27, 3);
  display.drawLine(12, 55, 116, 55, SH110X_WHITE);
  centerText(F("STUDBUD"), 56, 1);
}

void drawWaitingScreen(const __FlashStringHelper* label,
                       const __FlashStringHelper* instruction) {
  centerText(label, 10, 1);
  display.drawLine(15, 23, 113, 23, SH110X_WHITE);
  centerText(instruction, 34, 1);
}

void drawReadingScreen(uint32_t now) {
  uint32_t elapsed = readingElapsed;
  if (activity == READING_ACTIVE) elapsed += now - readingStart;

  char timeBuffer[8];
  formatTime(elapsed, timeBuffer, sizeof(timeBuffer));

  centerText(F("READING"), 7, 1);
  display.drawLine(12, 20, 116, 20, SH110X_WHITE);
  centerText(timeBuffer, 28, 3);

  if (activity == READING_READY) {
    centerText(F("SELECT TO START"), 56, 1);
  } else if (activity == READING_PAUSED) {
    centerText(F("SELECT TO RESUME"), 56, 1);
  } else {
    centerText(F("SELECT: PAUSE"), 56, 1);
  }
}

void drawStatisticsScreen() {
  centerText(F("STATISTICS"), 2, 1);
  display.drawLine(10, 14, 118, 14, SH110X_WHITE);

  char valueBuffer[16];

  switch (statisticsPage) {
    case 0:
      centerText(F("FOCUS TIME"), 23, 1);
      snprintf(valueBuffer, sizeof(valueBuffer), "%lu MIN",
               (unsigned long)(stats.focusSeconds / 60UL));
      break;
    case 1:
      centerText(F("BREAK TIME"), 23, 1);
      snprintf(valueBuffer, sizeof(valueBuffer), "%lu MIN",
               (unsigned long)(stats.breakSeconds / 60UL));
      break;
    case 2:
      centerText(F("READING TIME"), 23, 1);
      snprintf(valueBuffer, sizeof(valueBuffer), "%lu MIN",
               (unsigned long)(stats.readingSeconds / 60UL));
      break;
    case 3:
      centerText(F("BLURTING TIME"), 23, 1);
      snprintf(valueBuffer, sizeof(valueBuffer), "%lu MIN",
               (unsigned long)(stats.blurtingSeconds / 60UL));
      break;
    case 4:
      centerText(F("FOCUS COMPLETED"), 23, 1);
      snprintf(valueBuffer, sizeof(valueBuffer), "%u", stats.completedFocus);
      break;
    default:
      centerText(F("BLURTING COMPLETED"), 23, 1);
      snprintf(valueBuffer, sizeof(valueBuffer), "%u", stats.completedBlurting);
      break;
  }

  centerText(valueBuffer, 39, 2);
  centerText(F("NEXT: PAGE  SELECT: BACK"), 56, 1);
}

void drawSettingsScreen() {
  centerText(F("SETTINGS"), 5, 1);
  display.drawLine(12, 19, 116, 19, SH110X_WHITE);
  centerText(F("FOCUS DURATION"), 27, 1);

  char valueBuffer[12];
  snprintf(valueBuffer, sizeof(valueBuffer), "%u MIN", focusPresets[focusPresetIndex]);
  centerText(valueBuffer, 41, 2);

  centerText(F("NEXT: CHANGE"), 57, 1);
}

void drawTimerDisplay(uint32_t now) {
  display.clearDisplay();
  display.setTextColor(SH110X_WHITE);

  switch (activity) {

    case MENU:
      centerText(F("STUDBUD READY"), 8, 1);
      centerText(getMenuName(menuIndex), 29, 2);
      centerText(F("SELECT TO OPEN"), 55, 1);
      break;

    case FOCUS_ACTIVE:
      drawCountdownScreen(F("FOCUS"), getRemainingTime(now));
      break;

    case FOCUS_COMPLETED:
      drawWaitingScreen(F("FOCUS COMPLETED"), F("SELECT: START BREAK"));
      break;

    case BREAK_ACTIVE:
      drawCountdownScreen(F("BREAK"), getRemainingTime(now));
      break;

    case BREAK_COMPLETED:
      drawWaitingScreen(F("BREAK COMPLETED"), F("SELECT: NEXT FOCUS"));
      break;

    case BLURT_PREPARATION:
      drawCountdownScreen(F("PREPARATION"), getRemainingTime(now));
      break;

    case BLURT_RECALL:
      drawCountdownScreen(F("RECALL"), getRemainingTime(now));
      break;

    case BLURT_REVIEW:
      drawCountdownScreen(F("REVIEW"), getRemainingTime(now));
      break;

    case BLURT_COMPLETED:
      drawWaitingScreen(F("BLURT COMPLETED"), F("SELECT: FINISH"));
      break;

    case READING_READY:
    case READING_ACTIVE:
    case READING_PAUSED:
      drawReadingScreen(now);
      break;

    case STATISTICS:
      drawStatisticsScreen();
      break;

    case SETTINGS:
      drawSettingsScreen();
      break;
  }

  display.display();
}

// =====================================================
// FACE DISPLAY
// =====================================================

void drawFaceDisplay() {
  roboEyes.update();
}

// =====================================================
// RENDER SYSTEM
// =====================================================

void renderDisplay(uint32_t now) {
  uint32_t renderInterval =
    (displayState == FACE_DISPLAY) ? FACE_RENDER_INTERVAL : TIMER_RENDER_INTERVAL;

  if (now - lastRender < renderInterval) return;
  lastRender = now;

  if (displayState == FACE_DISPLAY) {
    drawFaceDisplay();
  } else {
    drawTimerDisplay(now);
  }
}

// =====================================================
// SETUP
// =====================================================

void runEyes(uint32_t ms) {
  uint32_t t = millis();
  while (millis() - t < ms) {
    roboEyes.update();
  }
}

void setup() {
  pinMode(NEXT_PIN, INPUT_PULLUP);
  pinMode(SELECT_PIN, INPUT_PULLUP);
  pinMode(IR_PIN, INPUT_PULLUP);
  
  // Konfigurasi pin buzzer sebagai OUTPUT dan pastikan mati di awal
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  nextButton.lastReading = digitalRead(NEXT_PIN);
  nextButton.stableState = nextButton.lastReading;
  selectButton.lastReading = digitalRead(SELECT_PIN);
  selectButton.stableState = selectButton.lastReading;

  delay(250);  

  if (!display.begin(0x3C, true)) {
    if (!display.begin(0x3D, true)) {
      while (true) { }  
    }
  }

  display.clearDisplay();
  display.setTextColor(SH110X_WHITE);
  display.display();

  roboEyes.begin(SCREEN_WIDTH, SCREEN_HEIGHT, ROBOEYES_FPS);
  roboEyes.setAutoblinker(OFF, 0, 0);
  roboEyes.setIdleMode(OFF, 0, 0);
  roboEyes.setMood(DEFAULT);

  roboEyes.close();      
  runEyes(600);
  roboEyes.open();       
  runEyes(900);

  // Bunyi beep pendek penanda alat siap
  soundClick();

  roboEyes.setAutoblinker(ON, 3, 2);
  applyFaceMood();

  irPresent = (digitalRead(IR_PIN) == IR_ACTIVE_LEVEL);
  displayState = irPresent ? TIMER_DISPLAY : FACE_DISPLAY;
  forceRender();
}

// =====================================================
// MAIN LOOP
// =====================================================

void loop() {
  uint32_t now = millis();

  updateButton(nextButton, now);
  updateButton(selectButton, now);
  updateAngry(now);
  updateInfrared(now);
  updateActivityTimer(now);
  handleButtons(now);
  renderDisplay(now);
}
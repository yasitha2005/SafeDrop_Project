// SafeDrop — Firebase version
// Replaces Blynk entirely. Requires the "Firebase ESP32 Client" library by mobizt
// (Arduino IDE: Library Manager -> search "Firebase ESP Client" by mobizt -> install)

#include <WiFi.h>
#include <time.h>
#include <Firebase_ESP_Client.h>
#include "addons/TokenHelper.h"
#include "addons/RTDBHelper.h"

// ---------- CONFIG ----------
#define WIFI_SSID       "YOUR_WIFI_SSID"
#define WIFI_PASSWORD   "YOUR_WIFI_PASSWORD"

// From Firebase Console -> Project settings -> General -> Web API Key
#define API_KEY         "YOUR_FIREBASE_WEB_API_KEY"

// From Firebase Console -> Realtime Database -> top of the page, e.g.
// https://safedrop-xxxxx-default-rtdb.firebaseio.com/
#define DATABASE_URL    "YOUR_DATABASE_URL"

// From Firebase Console -> Project settings -> Service accounts -> Database secrets
// (legacy secret — simplest auth method for a student project; fine for this scope)
#define DATABASE_SECRET "YOUR_DATABASE_SECRET"

// ---------- PIN MAP ----------
const int PIN_IR       = 4;
const int PIN_LIMIT    = 5;
const int PIN_PIR      = 13;
const int PIN_RELAY    = 22;
const int PIN_LED_GREEN= 25;
const int PIN_LED_RED  = 23;
const int PIN_BUZZER   = 27;
const int PIN_TRIG     = 32;
const int PIN_ECHO     = 34;
int ultrasonicThresholdCM = 15; // default; adjustable remotely via /safedrop/settings

// ---------- FIREBASE OBJECTS ----------
FirebaseData fbdo;
FirebaseData streamData;
FirebaseData lockRequestStreamData;
FirebaseAuth auth;
FirebaseConfig config;

// ---------- STATE MACHINE ----------
enum SystemState { UNLOCKED_IDLE, SECURED_LOCKED, PROXIMITY_WARN, TAMPER_ALERT };
SystemState currentState = UNLOCKED_IDLE;

bool remoteUnlockRequested = false;
bool manualLockRequested = false;
unsigned long lastProximityPush = 0;
unsigned long idleEnteredAt = 0;
bool lidOpenedSinceUnlock = false; // must see a genuine open event before the box is allowed to re-lock

// These track WHEN the tamper/proximity status fields were last set, so we
// can auto-clear them back to empty after a short window — otherwise they'd
// permanently show the last alert forever, even long after it's resolved.
unsigned long tamperFieldSetAt = 0;
bool tamperFieldActive = false;
bool tamperConditionActive = false; // tracks whether we're currently "inside" an open-lid event, for edge-triggering
bool proximityConditionActive = false; // same idea, for the PIR
unsigned long proximityFieldSetAt = 0;
bool proximityFieldActive = false;
const unsigned long STATUS_FIELD_CLEAR_DELAY = 10000UL; // 10s
const unsigned long AUTO_RELOCK_TIMEOUT = 300000UL; // 5 minutes
unsigned long proximityCooldown = 10000; // ms; default 10s, adjustable remotely via /safedrop/settings

void streamCallback(FirebaseStream data) {
  if (data.dataType() == "int" && data.intData() == 1) {
    remoteUnlockRequested = true;
    Serial.println("-> remoteUnlockRequested set TRUE (from Firebase)");
  }
}

// Fires when the app requests a manual lock — needed because an empty box
// (package already retrieved) won't trigger the automatic sensor-based lock,
// since there's nothing left for the IR/ultrasonic to detect.
void lockRequestCallback(FirebaseStream data) {
  if (data.dataType() == "int" && data.intData() == 1) {
    manualLockRequested = true;
    Serial.println("-> manualLockRequested set TRUE (from Firebase)");
  }
}

void streamTimeoutCallback(bool timeout) {
  if (timeout) Serial.println("Stream timeout, resuming...");
}

long readDistanceCM() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  long duration = pulseIn(PIN_ECHO, HIGH, 30000); // 30ms timeout (~5m max range)
  if (duration == 0) return 999; // no echo received, treat as "nothing there"
  return duration * 0.0343 / 2; // speed of sound conversion -> cm
}

// Writes a real-world timestamp to /safedrop/lastUpdated and appends a
// timestamped entry to /safedrop/history, so the app can show "updated X
// ago" and a scrollable event log.
void logEvent(String eventText) {
  time_t now = time(nullptr);
  Firebase.RTDB.setInt(&fbdo, "/safedrop/lastUpdated", (int)now);

  FirebaseJson json;
  json.set("event", eventText);
  json.set("timestamp", (int)now);
  Firebase.RTDB.pushJSON(&fbdo, "/safedrop/history", &json);
}

// Asks the separate camera board to take and upload a photo. The camera
// watches photoRequestTimestamp for changes; reason is written first so it's
// already in place by the time the camera reacts to the timestamp changing.
void requestPhoto(String reason) {
  time_t now = time(nullptr);
  Firebase.RTDB.setString(&fbdo, "/safedrop/photoRequestReason", reason);
  Firebase.RTDB.setInt(&fbdo, "/safedrop/photoRequestTimestamp", (int)now);
}

// Fires whenever the PIR detects motion, regardless of whether the box is
// currently locked or idle — extended from the original "idle only" behavior
// so you still get perimeter alerts after a package is already secured inside.
void triggerProximityAlert() {
  if (millis() - lastProximityPush > proximityCooldown) {
    Serial.println("Proximity triggered (cooldown clear) -> pushing alert");
    Firebase.RTDB.setString(&fbdo, "/safedrop/proximity", "Someone near the box");
    proximityFieldSetAt = millis();
    proximityFieldActive = true;
    lastProximityPush = millis();
    logEvent("Proximity detected");
    requestPhoto("Proximity detected");
  } else {
    Serial.println("Proximity detected but cooldown still active, skipping");
  }
}

// Reads adjustable settings from Firebase. If they don't exist yet (first boot),
// writes the current defaults so the app has something to display and edit.
void loadSettingsFromFirebase() {
  if (Firebase.RTDB.getInt(&fbdo, "/safedrop/settings/proximityCooldownSec")) {
    proximityCooldown = (unsigned long)fbdo.intData() * 1000UL;
  } else {
    Firebase.RTDB.setInt(&fbdo, "/safedrop/settings/proximityCooldownSec", (int)(proximityCooldown / 1000));
  }

  if (Firebase.RTDB.getInt(&fbdo, "/safedrop/settings/ultrasonicThresholdCM")) {
    ultrasonicThresholdCM = fbdo.intData();
  } else {
    Firebase.RTDB.setInt(&fbdo, "/safedrop/settings/ultrasonicThresholdCM", ultrasonicThresholdCM);
  }
}

void setRelay(bool locked) {
  // Confirmed on the bench: active-LOW relay with onboard pull-up.
  // Fail-secure solenoid: de-energized = locked, energized = unlocked.
  if (locked) {
    pinMode(PIN_RELAY, INPUT);
  } else {
    pinMode(PIN_RELAY, OUTPUT);
    digitalWrite(PIN_RELAY, LOW);
  }
}

void setLEDs(bool green, bool red) {
  digitalWrite(PIN_LED_GREEN, green ? HIGH : LOW);
  digitalWrite(PIN_LED_RED, red ? HIGH : LOW);
}

void enterState(SystemState newState, String reason = "") {
  currentState = newState;

  switch (newState) {
    case UNLOCKED_IDLE:
      setRelay(false);
      setLEDs(true, false);
      if (Firebase.RTDB.setString(&fbdo, "/safedrop/lockState", "Idle - Awaiting Delivery")) {
        Serial.println("Firebase write OK: lockState");
      } else {
        Serial.println("Firebase write FAILED: " + fbdo.errorReason());
      }
      Firebase.RTDB.setInt(&fbdo, "/safedrop/lockStatus", 0);
      idleEnteredAt = millis(); // starts the auto-relock countdown
      lidOpenedSinceUnlock = false; // require the lid to actually be opened before re-locking (fixes re-lock-on-retrieval)
      logEvent("Unlocked / idle");
      break;

    case SECURED_LOCKED:
      setRelay(true);
      setLEDs(false, true);
      if (Firebase.RTDB.setString(&fbdo, "/safedrop/lockState", "Parcel Secured Safely")) {
        Serial.println("Firebase write OK: lockState");
      } else {
        Serial.println("Firebase write FAILED: " + fbdo.errorReason());
      }
      Firebase.RTDB.setInt(&fbdo, "/safedrop/lockStatus", 1);
      logEvent(reason.length() > 0 ? reason : "Locked - parcel secured");
      break;

    case PROXIMITY_WARN:
      // Handled by triggerProximityAlert() now, called directly from loop()
      // regardless of lock state — see below.
      break;

    case TAMPER_ALERT:
      Firebase.RTDB.setString(&fbdo, "/safedrop/tamper", "TAMPER ALERT!");
      tamperFieldSetAt = millis();
      tamperFieldActive = true;
      logEvent("TAMPER ALERT triggered");
      requestPhoto("Tamper detected");
      for (int i = 0; i < 6; i++) {
        digitalWrite(PIN_LED_RED, !digitalRead(PIN_LED_RED));
        digitalWrite(PIN_BUZZER, !digitalRead(PIN_BUZZER)); // beeps in sync with the flash
        delay(150);
      }
      digitalWrite(PIN_BUZZER, LOW); // make sure it's off once the alert finishes
      break;
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_IR, INPUT);
  pinMode(PIN_LIMIT, INPUT_PULLUP);
  pinMode(PIN_PIR, INPUT_PULLDOWN); // stabilizes the pin against floating/noise when disconnected — without this, an unconnected pin reads random false triggers
  pinMode(PIN_LED_GREEN, OUTPUT);
  pinMode(PIN_LED_RED, OUTPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);

  setRelay(true); // lock immediately at power-on, before WiFi/Firebase even connect

  Serial.println("Connecting to WiFi...");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected: " + WiFi.localIP().toString());

  config.api_key = API_KEY;
  config.database_url = DATABASE_URL;
  config.signer.tokens.legacy_token = DATABASE_SECRET;

  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);

  // Sync real-world time via NTP so lastUpdated/history timestamps are meaningful
  configTime(0, 0, "pool.ntp.org"); // GMT+0; adjust offsets if you want local time instead
  Serial.println("Syncing time...");
  time_t now = time(nullptr);
  while (now < 100000) { // wait until it's actually synced, not still at epoch 0
    delay(200);
    now = time(nullptr);
  }
  Serial.println("Time synced.");

  // Reset the unlock request flag BEFORE starting the stream — Firebase
  // streams deliver whatever value currently exists the moment they connect,
  // so resetting AFTER beginStream() meant a leftover 1 from a previous
  // session would get replayed as a fake unlock trigger on every boot.
  Firebase.RTDB.setInt(&fbdo, "/safedrop/unlockRequest", 0);
  Firebase.RTDB.setInt(&fbdo, "/safedrop/lockRequest", 0);

  // Listen for remote unlock requests written by the Flutter app
  if (!Firebase.RTDB.beginStream(&streamData, "/safedrop/unlockRequest")) {
    Serial.println("Stream begin error: " + streamData.errorReason());
  }
  Firebase.RTDB.setStreamCallback(&streamData, streamCallback, streamTimeoutCallback);

  // Listen for manual lock requests (for locking an already-emptied box)
  if (!Firebase.RTDB.beginStream(&lockRequestStreamData, "/safedrop/lockRequest")) {
    Serial.println("Lock request stream begin error: " + lockRequestStreamData.errorReason());
  }
  Firebase.RTDB.setStreamCallback(&lockRequestStreamData, lockRequestCallback, streamTimeoutCallback);

  // Clear any stale tamper/proximity text left over from before this boot —
  // the auto-clear logic in loop() only knows about events THIS session sets,
  // so leftover text from a previous session would otherwise sit forever.
  // NOTE: deleteNode(), not setString(..., "") — the library silently fails
  // ("No data supplied") when given an empty string as the value.
  Firebase.RTDB.deleteNode(&fbdo, "/safedrop/tamper");
  Firebase.RTDB.deleteNode(&fbdo, "/safedrop/proximity");

  loadSettingsFromFirebase();
  Serial.println("proximityCooldown = " + String(proximityCooldown) + "ms, ultrasonicThresholdCM = " + String(ultrasonicThresholdCM));

  enterState(SECURED_LOCKED); // boots locked by default — must be unlocked via the app before a delivery can be accepted
}

void loop() {
  // Heartbeat: proves the device is alive and connected, independent of
  // whether anything actually happened. Without this, the app has no way to
  // tell "device is fine, nothing occurred" apart from "device lost power/WiFi
  // and everything shown is frozen/stale."
  static unsigned long lastHeartbeat = 0;
  if (millis() - lastHeartbeat > 30000UL) {
    lastHeartbeat = millis();
    Firebase.RTDB.setInt(&fbdo, "/safedrop/heartbeat", (int)time(nullptr));
  }

  // Re-check for settings changes made from the app every 60s (not just at boot)
  static unsigned long lastSettingsCheck = 0;
  if (millis() - lastSettingsCheck > 60000UL) {
    lastSettingsCheck = millis();
    loadSettingsFromFirebase();
  }

  // Auto-clear the tamper/proximity status fields a short while after they're
  // set, so the app shows "None"/"No activity" again once the moment passes,
  // instead of permanently displaying the last alert forever.
  // NOTE: deleteNode(), not setString(..., "") — the library silently fails
  // ("No data supplied") when given an empty string as the value.
  if (tamperFieldActive && millis() - tamperFieldSetAt > STATUS_FIELD_CLEAR_DELAY) {
    Serial.println("Attempting to clear tamper field...");
    if (Firebase.RTDB.deleteNode(&fbdo, "/safedrop/tamper")) {
      Serial.println("Tamper field CLEARED successfully.");
    } else {
      Serial.println("Tamper field clear FAILED: " + fbdo.errorReason());
    }
    tamperFieldActive = false;
  }
  if (proximityFieldActive && millis() - proximityFieldSetAt > STATUS_FIELD_CLEAR_DELAY) {
    Serial.println("Attempting to clear proximity field...");
    if (Firebase.RTDB.deleteNode(&fbdo, "/safedrop/proximity")) {
      Serial.println("Proximity field CLEARED successfully.");
    } else {
      Serial.println("Proximity field clear FAILED: " + fbdo.errorReason());
    }
    proximityFieldActive = false;
  }

  bool irRaw            = (digitalRead(PIN_IR) == LOW);
  long distanceCM       = readDistanceCM();
  bool ultrasonicConfirms = (distanceCM < ultrasonicThresholdCM);
  bool parcelDetected   = irRaw && ultrasonicConfirms; // both sensors must agree
  bool lidClosed        = (digitalRead(PIN_LIMIT) == LOW);
  bool personNearby     = (digitalRead(PIN_PIR) == HIGH);

  // Anomaly check: IR reading "detected" continuously for 5+ minutes while idle
  // and never combining with a lid-close usually means the sensor is blocked,
  // stuck, or being deliberately fooled — not a real, in-progress delivery.
  static unsigned long irDetectSince = 0;
  static bool irFaultLogged = false;
  if (irRaw && currentState == UNLOCKED_IDLE) {
    if (irDetectSince == 0) irDetectSince = millis();
    if (!irFaultLogged && millis() - irDetectSince > 300000UL) { // 5 minutes
      Firebase.RTDB.setString(&fbdo, "/safedrop/sensorFault", "IR sensor stuck - possible blockage or tamper");
      logEvent("Sensor fault: IR stuck");
      Serial.println("ANOMALY: IR sensor stuck detecting for 5+ minutes without a lid close");
      irFaultLogged = true;
    }
  } else {
    irDetectSince = 0;
    irFaultLogged = false;
  }

  // Edge-triggered, same fix as tamper: only fires once when motion STARTS,
  // not repeatedly for as long as the PIR stays continuously HIGH. Without
  // this, a sensor that's retriggering/staying HIGH could keep re-arming the
  // alert every time the cooldown expires, never giving it a clean gap to clear.
  if (personNearby) {
    if (!proximityConditionActive) {
      proximityConditionActive = true;
      triggerProximityAlert(); // still cooldown-gated internally as an extra safety margin
    }
  } else {
    proximityConditionActive = false; // motion stopped -> ready to detect a fresh trigger
  }

  switch (currentState) {

    case UNLOCKED_IDLE:
      if (!lidClosed) {
        lidOpenedSinceUnlock = true; // confirms this is a real open-then-close cycle, not a stale closed reading
      }

      if (manualLockRequested) {
        if (lidClosed) {
          manualLockRequested = false;
          Firebase.RTDB.setInt(&fbdo, "/safedrop/lockRequest", 0); // reset the flag in DB
          Serial.println("Processing manual lock request -> transitioning to SECURED_LOCKED");
          enterState(SECURED_LOCKED, "Manually locked after retrieval");
        } else {
          // Lid's still open — locking now would immediately trip the tamper
          // alarm. Keep the request pending; it'll fire automatically the
          // instant the lid actually closes.
          Serial.println("Manual lock requested but lid still open, waiting...");
        }
      } else if (millis() - idleEnteredAt > AUTO_RELOCK_TIMEOUT) {
        Serial.println("Auto re-lock: no delivery within timeout window, re-securing.");
        enterState(SECURED_LOCKED, "Auto re-locked - unlock timeout expired");
      } else if (parcelDetected && lidClosed && lidOpenedSinceUnlock) {
        // Only re-locks once the lid has ACTUALLY been opened and closed again this
        // session. Without lidOpenedSinceUnlock, unlocking to retrieve an existing
        // package (lid still closed, package still detected) would instantly
        // re-lock before you could ever lift the lid.
        enterState(SECURED_LOCKED);
      }
      break;

    case SECURED_LOCKED:
      if (!lidClosed) {
        if (!tamperConditionActive) {
          // Only fires on the transition INTO "open" — not every single loop
          // cycle for as long as it stays open. Without this, a lid that's
          // continuously reading open (loose switch, box not fully closed)
          // would retrigger the whole alert every ~1s forever, which is
          // exactly what was making tamper look permanently "stuck on."
          tamperConditionActive = true;
          Serial.println("Tamper triggered: lid open while SECURED_LOCKED");
          enterState(TAMPER_ALERT);
          currentState = SECURED_LOCKED;
          setLEDs(false, true);
        }
      } else {
        tamperConditionActive = false; // lid closed again -> ready to detect a fresh open event
        if (remoteUnlockRequested) {
          remoteUnlockRequested = false;
          Firebase.RTDB.setInt(&fbdo, "/safedrop/unlockRequest", 0); // reset the flag in DB
          Serial.println("Processing remote unlock -> transitioning to UNLOCKED_IDLE");
          enterState(UNLOCKED_IDLE);
        }
      }
      break;

    default:
      enterState(UNLOCKED_IDLE);
      break;
  }

  delay(50);
}

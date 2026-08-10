# SafeDrop — Final Project Files

This is the current, working state of every part of the project as of tonight's session.
Files not listed here (SafeDrop_Final.ino, SafeDrop_Build_Guide.md, the diagnostic
sketches) are earlier/superseded versions — safe to ignore for your final build.

## 1. Main board firmware — `SafeDrop_Firebase.ino`
Flash this onto the ESP32 DevKit running the lock/sensor logic (not the camera board).

**Final pin map:**

| Component | GPIO |
|---|---|
| IR obstacle sensor | 4 |
| Limit switch | 5 |
| PIR motion sensor | 19 |
| Relay (solenoid control) | 22 |
| Green LED | 25 |
| Red LED | 26 |
| Buzzer | 27 |
| HC-SR04 TRIG | 32 |
| HC-SR04 ECHO | 34 |

**What it does:**
- Boots directly into `SECURED_LOCKED` (make sure the lid is closed before powering on)
- Locks only when IR *and* ultrasonic *both* confirm a parcel present, and the lid is closed
- Tamper detection via the limit switch (lid forced open while locked)
- Auto re-locks after 5 minutes if unlocked with no delivery
- Remote unlock via the app, with confirmation
- Proximity cooldown and ultrasonic threshold are adjustable from the app's Settings screen — no reflashing needed for those
- Every event (lock/unlock/proximity/tamper/fault) gets a real timestamp and a history entry in Firebase
- Relay is controlled via `pinMode()` switching (INPUT = locked, OUTPUT+LOW = unlocked) — this was the confirmed-working fix for your specific relay board, don't revert it to plain `digitalWrite(HIGH/LOW)`

**Before flashing:** fill in `BLYNK_TEMPLATE_ID`... no — ignore any leftover Blynk references if you see them anywhere; this file is Firebase-only. Fill in `WIFI_SSID`, `WIFI_PASSWORD`, `API_KEY`, `DATABASE_URL`.

Library needed: **Firebase ESP Client** by mobizt (Library Manager).

## 2. Camera board firmware — `SafeDrop_Camera.ino`
Flash this onto the separate ESP32-CAM (AI Thinker), using your second ESP32 as the programmer.

**What it does:**
- Watches `/safedrop/lockStatus` — captures + uploads a photo to Firebase Storage the instant the box locks
- Fires the onboard flash LED (GPIO4) right before each capture
- Runs a live MJPEG stream server on port 81 (`/stream`), tuned for smooth remote viewing (VGA/QVGA resolution, ~10fps cap, lowered pixel clock to fix the signal-noise streaking you hit)

**Before flashing, fill in:** `WIFI_SSID`, `WIFI_PASSWORD`, `API_KEY`, `DATABASE_URL` (same four as the main board), plus `STORAGE_BUCKET_ID` (`safedrop-612af.firebasestorage.app`), `USER_EMAIL`/`USER_PASSWORD` (the Authentication user you created — `safedrop-cam@device.local`).

Same Firebase ESP Client library, plus your board's built-in camera/LittleFS support (no extra install needed).

## 3. Flutter app — `safedrop_app/`
```
safedrop_app/
├── pubspec.yaml
└── lib/
    ├── main.dart
    ├── settings_screen.dart
    ├── live_view_screen.dart
    └── firebase_options.dart   <- NOT included here, keep your existing one
```

**Don't overwrite your existing `firebase_options.dart`** — that one's already correctly generated for your specific Firebase project via `flutterfire configure`. Only replace `pubspec.yaml`, `main.dart`, `settings_screen.dart`, and `live_view_screen.dart` with these versions.

**Features in this build:**
- Live status cards: lock state, proximity, tamper, sensor fault — each with icon + color
- "Updated X ago" timestamp
- Confirm-before-unlock dialog
- Scrollable activity history log
- Settings screen (proximity cooldown, ultrasonic threshold — writes back to Firebase, ESP32 picks it up within 60s)
- Live View screen (MJPEG stream via a manually-entered Cloudflare Tunnel URL, since free tunnels regenerate their address each session)

**After copying files in:** `flutter pub get`, then `flutter run`.

## 4. Remote camera access (manual step each time you want it)
```
cloudflared tunnel --url http://<esp32-cam-local-ip>:81
```
Paste the resulting `https://....trycloudflare.com/stream` URL into the app's Live View screen (pencil icon).

## Known hardware notes for your writeup
- LEDs on the breadboard are currently non-functional (confirmed fried) — doesn't affect core lock/security logic, only visual status indicators
- Camera streaking was fixed via lowered pixel clock (20MHz → 10MHz) + reduced gain ceiling — worth mentioning in your report as a signal-integrity tradeoff, not a bug
- SW-420 vibration sensor was removed from the design; tamper detection was re-implemented using the limit switch instead (documented decision, not a missing part)

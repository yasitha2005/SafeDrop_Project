# SafeDrop — Complete Project Bundle

Everything from this project, organized and ready to use.

## Folder guide

| Folder | What's in it |
|---|---|
| `firmware/SafeDrop_Firebase/` | Main lock/sensor board firmware — flash this to the ESP32 running the lock logic |
| `firmware/SafeDrop_Camera/` | Camera board firmware — flash this to the ESP32-CAM |
| `cloud-functions/` | Push notification Cloud Functions — deploy with `firebase deploy --only functions` |
| `mobile-app/safedrop_app/` | The Flutter app — three UI versions included (`main.dart` = dark/brass, `main_v2_light.dart` = light, `main_v3_vibrant.dart` = colorful bento grid) |
| `docs/` | The full project report (`SafeDrop_IoT_Report.docx`), a technical README (`README_Final.md`), and notification setup steps (`NOTIFICATIONS_SETUP.md`) |
| `diagnostics/` | Standalone bench-test sketches for individual components (PIR, relay, general sensor diagnostic) — useful if you're troubleshooting one part in isolation |
| `archive/` | Superseded early versions (the original Blynk-based firmware, the outdated build guide) — kept for reference only, not part of the current working system |

## Before flashing or deploying anything

**Every firmware file and cloud config currently has placeholder credentials** (`YOUR_WIFI_SSID`, `YOUR_FIREBASE_WEB_API_KEY`, etc.) — fill in your real WiFi and Firebase details before uploading. Don't commit real credentials to a public GitHub repo; keep placeholders there and fill in real values only on your own machine.

## Quick start order

1. Read `docs/README_Final.md` first — it's the master reference for the whole system
2. Flash `firmware/SafeDrop_Firebase/` and `firmware/SafeDrop_Camera/` (fill in credentials first)
3. Deploy `cloud-functions/` if you want push notifications (see `docs/NOTIFICATIONS_SETUP.md`)
4. `cd mobile-app/safedrop_app && flutter pub get && flutter run`
5. Reference `docs/SafeDrop_IoT_Report.docx` for the full write-up, architecture diagrams, and design decisions

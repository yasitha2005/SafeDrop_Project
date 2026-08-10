# SafeDrop Flutter App — Setup

## 1. Firebase project
1. Go to https://console.firebase.google.com → Create project (name it `SafeDrop` or similar).
2. In the left sidebar: **Build → Realtime Database → Create Database**. Start in **test mode** for now (fine for a student project; lock it down later if needed).
3. Note the database URL shown at the top — this goes in the ESP32 firmware's `DATABASE_URL`.
4. **Project settings (gear icon) → Service accounts → Database secrets** → copy the secret → this goes in the firmware's `DATABASE_SECRET`.
5. **Project settings → General → Web API Key** → copy it → this goes in the firmware's `API_KEY`.

## 2. Register your app with Firebase (this generates the missing `firebase_options.dart`)
1. Install the Firebase CLI: https://firebase.google.com/docs/cli#install_the_firebase_cli
2. Install the FlutterFire CLI:
   ```
   dart pub global activate flutterfire_cli
   ```
3. From inside this `safedrop_app` folder, run:
   ```
   flutterfire configure
   ```
   Follow the prompts, select your SafeDrop Firebase project, and select Android (and iOS if you have a Mac). This automatically generates `lib/firebase_options.dart` and the platform config files — don't write these by hand.

## 3. Install dependencies and run
```
flutter pub get
flutter run
```
Pick your connected Android phone (USB debugging enabled) or an emulator as the target device.

## 4. Flash the ESP32
Use `SafeDrop_Firebase.ino`, with the "Firebase ESP Client" library by mobizt installed via Arduino Library Manager. Fill in your WiFi credentials and the three Firebase values from Step 1.

## Notes
- iOS builds require a Mac + Apple Developer account — if you're on Windows, Android is the realistic path for actually installing this on a phone.
- The Realtime Database structure this app expects:
  ```
  /safedrop/lockState       (string)
  /safedrop/lockStatus      (0 or 1)
  /safedrop/proximity       (string)
  /safedrop/tamper          (string)
  /safedrop/unlockRequest   (0 or 1, written by the app, read by the ESP32)
  ```

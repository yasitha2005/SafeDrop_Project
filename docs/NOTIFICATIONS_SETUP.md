# SafeDrop Push Notifications — Setup

## 1. Where these files go
```
C:\Users\Dell\Desktop\functions\
├── index.js
└── package.json
```
This `functions` folder is a sibling to `safedrop_app`, not inside it — Cloud Functions are their own separate project structure, not part of the Flutter app.

## 2. Install the Firebase CLI (skip if you already have it from earlier)
```
npm install -g firebase-tools
firebase login
```

## 3. Initialize the project (one-time)
From inside `C:\Users\Dell\Desktop\functions`:
```
firebase init functions
```
When prompted:
- **Select an existing project** → pick `safedrop-612af`
- **Language** → JavaScript
- **ESLint** → No (keeps it simple)
- **Install dependencies now** → Yes
- If it asks to overwrite `index.js` or `package.json` — say **No**, since you already have the correct versions here.

## 4. Deploy
```
firebase deploy --only functions
```
This uploads the two functions (`onTamperAlert`, `onProximityAlert`) to Firebase's servers. Takes a minute or two the first time.

## 5. Confirm it deployed
Firebase Console → left sidebar → **Build → Functions** — you should see both functions listed with a green "Healthy" status.

## How it works end to end
1. Your ESP32 writes a new value to `/safedrop/tamper` or `/safedrop/proximity` (unchanged from before)
2. The Cloud Function detects that write automatically and fires
3. It looks up every registered device token under `/safedrop/deviceTokens`
4. Sends a real push notification to all of them — this works even if the app is fully closed, not just backgrounded

## App-side notes
- The app registers itself automatically the first time it runs after this update — no button to press, it happens in `initState()`.
- On Android, you'll see a system permission prompt the first time asking to allow notifications — this must be accepted or nothing will show.
- If the app is open when an alert fires, you'll see an in-app red snackbar instead of (or alongside) the system notification, since foreground notifications don't always show as a banner by default.

## Cost note
Cloud Functions triggered this infrequently (only on tamper/proximity events) will stay well within Firebase's free tier even on the Blaze plan — realistically $0/month at this usage scale.

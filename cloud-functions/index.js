const {onValueWritten} = require("firebase-functions/v2/database");
const admin = require("firebase-admin");

admin.initializeApp();

// Sends a push notification to every registered device whenever the tamper
// or proximity fields get a new (non-empty) value written to them.
async function sendToAllDevices(title, body) {
  const tokensSnap = await admin.database().ref("/safedrop/deviceTokens").get();
  if (!tokensSnap.exists()) {
    console.log("No registered device tokens, skipping notification.");
    return;
  }

  const tokens = Object.keys(tokensSnap.val());
  if (tokens.length === 0) return;

  const message = {
    notification: {title, body},
    tokens,
  };

  const response = await admin.messaging().sendEachForMulticast(message);
  console.log(`Sent: ${response.successCount}, Failed: ${response.failureCount}`);

  // Clean up any tokens that are no longer valid (app uninstalled, etc.)
  response.responses.forEach((resp, idx) => {
    if (!resp.success) {
      admin.database().ref(`/safedrop/deviceTokens/${tokens[idx]}`).remove();
    }
  });
}

exports.onTamperAlert = onValueWritten(
  {
    ref: "/safedrop/tamper",
    region: "asia-southeast1", // must match your RTDB's actual region, not the function default
    instance: "safedrop-612af-default-rtdb", // your specific database instance name
  },
  async (event) => {
    const newValue = event.data.after.val();
    if (newValue && newValue.length > 0) {
      await sendToAllDevices("SafeDrop Tamper Alert", newValue);
    }
  }
);

exports.onProximityAlert = onValueWritten(
  {
    ref: "/safedrop/proximity",
    region: "asia-southeast1",
    instance: "safedrop-612af-default-rtdb",
  },
  async (event) => {
    const newValue = event.data.after.val();
    if (newValue && newValue.length > 0) {
      await sendToAllDevices("SafeDrop Proximity Alert", newValue);
    }
  }
);

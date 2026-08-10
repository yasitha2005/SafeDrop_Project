// SafeDrop Camera Module — ESP32-CAM (AI Thinker)
// Watches /safedrop/lockStatus on the same Firebase project as the main SafeDrop
// board. The moment the box locks (0 -> 1), it captures a photo and uploads it
// to Firebase Storage, then writes the download URL + a history entry to RTDB.
//
// Requires: "Firebase ESP Client" library by mobizt (same one the main board uses)
// Requires: Email/Password Authentication enabled in Firebase console (Storage
// access needs a real authenticated user, not the legacy database secret).

#include "WiFi.h"
#include "esp_camera.h"
#include "Arduino.h"
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"
#include "driver/rtc_io.h"
#include <LittleFS.h>
#include <FS.h>
#include <time.h>
#include <Firebase_ESP_Client.h>
#include <addons/TokenHelper.h>
#include <addons/RTDBHelper.h>
#include "esp_http_server.h"

// ---------- CONFIG ----------
const char* WIFI_SSID     = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

#define API_KEY          "YOUR_FIREBASE_WEB_API_KEY"
#define DATABASE_URL     "YOUR_DATABASE_URL"          // same one the main board uses
#define STORAGE_BUCKET_ID "YOUR_PROJECT_ID.appspot.com" // from Storage > Files page

// The email/password user you created in Firebase Console -> Authentication -> Users
#define USER_EMAIL    "YOUR_DEVICE_EMAIL"
#define USER_PASSWORD "YOUR_DEVICE_PASSWORD"

#define LOCAL_IMAGE_PATH "/photo.jpg"
const int FLASH_LED_PIN = 4; // AI Thinker board's built-in white LED

bool flashEnabled = true;             // adjustable remotely via /safedrop/settings
unsigned long flashDurationMs = 3000; // adjustable remotely via /safedrop/settings

unsigned long photoCooldown = 20000UL; // ms; default 20s, adjustable remotely via /safedrop/settings
unsigned long lastCaptureMillis = 0;

// OV2640 camera module pins (CAMERA_MODEL_AI_THINKER)
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

FirebaseData fbdo;
FirebaseData streamData;
FirebaseData requestStreamData;
FirebaseAuth auth;
FirebaseConfig config;

volatile bool shouldCapture = false;
volatile bool shouldCaptureExtra = false;
int lastLockStatus = 0;

// Fires whenever /safedrop/lockStatus changes; captures only on 0 -> 1 (locking)
void lockStatusCallback(FirebaseStream data) {
  if (data.dataType() == "int") {
    int newStatus = data.intData();
    if (newStatus == 1 && lastLockStatus == 0) {
      shouldCapture = true;
      Serial.println("Lock event detected -> will capture photo");
    }
    lastLockStatus = newStatus;
  }
}

// Fires whenever /safedrop/photoRequestTimestamp changes — covers tamper,
// proximity, and manual "take photo now" requests from the app, since they
// all just update this one shared timestamp field.
void photoRequestCallback(FirebaseStream data) {
  if (data.dataType() == "int") {
    shouldCaptureExtra = true;
    Serial.println("Photo request detected -> will capture photo");
  }
}

void streamTimeoutCallback(bool timeout) {
  if (timeout) Serial.println("Stream timeout, resuming...");
}

bool capturePhotoToSPIFFS() {
  if (flashEnabled) {
    digitalWrite(FLASH_LED_PIN, HIGH);
    delay(flashDurationMs); // longer settle time — lets auto-exposure actually react to the sudden light
  }

  // Discard one frame first: with double-buffering (fb_count=2), the very next
  // fb_get() can return a frame that was already sitting in the buffer from
  // BEFORE the flash turned on, giving you a normal unlit shot despite the flash.
  camera_fb_t *stale = esp_camera_fb_get();
  if (stale) esp_camera_fb_return(stale);

  camera_fb_t *fb = esp_camera_fb_get(); // this one should actually reflect the flash

  if (flashEnabled) {
    digitalWrite(FLASH_LED_PIN, LOW); // off immediately after the real capture
  }

  if (!fb) {
    Serial.println("Camera capture failed");
    return false;
  }

  File file = LittleFS.open(LOCAL_IMAGE_PATH, FILE_WRITE);
  if (!file) {
    Serial.println("Failed to open LittleFS file for writing");
    esp_camera_fb_return(fb);
    return false;
  }

  file.write(fb->buf, fb->len);
  Serial.printf("Photo saved: %s (%u bytes)\n", LOCAL_IMAGE_PATH, fb->len);
  file.close();
  esp_camera_fb_return(fb);
  return true;
}

// Reads the camera's own photo cooldown and flash settings from the same
// /safedrop/settings node the main board uses. If missing (first boot),
// writes the current defaults.
void loadCameraSettings() {
  if (Firebase.RTDB.getInt(&fbdo, "/safedrop/settings/photoCooldownSec")) {
    photoCooldown = (unsigned long)fbdo.intData() * 1000UL;
  } else {
    Firebase.RTDB.setInt(&fbdo, "/safedrop/settings/photoCooldownSec", (int)(photoCooldown / 1000));
  }

  if (Firebase.RTDB.getInt(&fbdo, "/safedrop/settings/flashEnabled")) {
    flashEnabled = (fbdo.intData() == 1);
  } else {
    Firebase.RTDB.setInt(&fbdo, "/safedrop/settings/flashEnabled", flashEnabled ? 1 : 0);
  }

  if (Firebase.RTDB.getInt(&fbdo, "/safedrop/settings/flashDurationMs")) {
    flashDurationMs = (unsigned long)fbdo.intData();
  } else {
    Firebase.RTDB.setInt(&fbdo, "/safedrop/settings/flashDurationMs", (int)flashDurationMs);
  }
}

void uploadPhotoAndLog(String reason = "Photo captured on lock") {
  if (!capturePhotoToSPIFFS()) return;

  time_t now = time(nullptr);
  String remotePath = "/safedrop_photos/" + String((long)now) + ".jpg";

  Serial.println("Uploading photo to Firebase Storage...");
  if (Firebase.Storage.upload(&fbdo, STORAGE_BUCKET_ID, LOCAL_IMAGE_PATH,
                               mem_storage_type_flash, remotePath.c_str(), "image/jpeg")) {
    String url = fbdo.downloadURL();
    Serial.println("Upload OK: " + url);

    Firebase.RTDB.setString(&fbdo, "/safedrop/lastPhotoUrl", url);

    FirebaseJson json;
    json.set("event", reason);
    json.set("timestamp", (int)now);
    json.set("photoUrl", url);
    Firebase.RTDB.pushJSON(&fbdo, "/safedrop/history", &json);
  } else {
    Serial.println("Upload FAILED: " + fbdo.errorReason());
  }
}

// ---------- LIVE MJPEG STREAM SERVER ----------
// Serves http://<esp32-cam-ip>:81/stream — viewable directly on your home WiFi,
// or through a tunnel (see setup notes) for remote access.
httpd_handle_t streamServer = NULL;

#define PART_BOUNDARY "safedropframeboundary"
static const char *STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char *STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char *STREAM_PART = "Content-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n";

static esp_err_t streamHandler(httpd_req_t *req) {
  camera_fb_t *fb = NULL;
  esp_err_t res = httpd_resp_set_type(req, STREAM_CONTENT_TYPE);
  if (res != ESP_OK) return res;

  char partBuf[64];
  while (true) {
    fb = esp_camera_fb_get();
    if (!fb) {
      res = ESP_FAIL;
    } else {
      res = httpd_resp_send_chunk(req, STREAM_BOUNDARY, strlen(STREAM_BOUNDARY));
      if (res == ESP_OK) {
        size_t hlen = snprintf(partBuf, 64, STREAM_PART, fb->len);
        res = httpd_resp_send_chunk(req, partBuf, hlen);
      }
      if (res == ESP_OK) res = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
      esp_camera_fb_return(fb);
    }
    if (res != ESP_OK) break; // client disconnected
    delay(100); // caps stream at ~10fps — trades smoothness for staying under tunnel bandwidth limits
  }
  return res;
}

void startStreamServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = 81;
  config.ctrl_port = 32768;

  httpd_uri_t streamUri = {
    .uri = "/stream",
    .method = HTTP_GET,
    .handler = streamHandler,
    .user_ctx = NULL
  };

  if (httpd_start(&streamServer, &config) == ESP_OK) {
    httpd_register_uri_handler(streamServer, &streamUri);
    Serial.println("Stream server started: http://" + WiFi.localIP().toString() + ":81/stream");
  } else {
    Serial.println("Stream server failed to start");
  }
}

void setup() {
  Serial.begin(115200);
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0); // disable brownout detector (common false trigger on ESP32-CAM)

  pinMode(FLASH_LED_PIN, OUTPUT);
  digitalWrite(FLASH_LED_PIN, LOW); // off by default

  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS mount failed");
    ESP.restart();
  }

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.println("Connecting to WiFi...");
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected: " + WiFi.localIP().toString());

  configTime(0, 0, "pool.ntp.org");
  time_t now = time(nullptr);
  while (now < 100000) {
    delay(200);
    now = time(nullptr);
  }

  camera_config_t camConfig;
  camConfig.ledc_channel = LEDC_CHANNEL_0;
  camConfig.ledc_timer = LEDC_TIMER_0;
  camConfig.pin_d0 = Y2_GPIO_NUM;
  camConfig.pin_d1 = Y3_GPIO_NUM;
  camConfig.pin_d2 = Y4_GPIO_NUM;
  camConfig.pin_d3 = Y5_GPIO_NUM;
  camConfig.pin_d4 = Y6_GPIO_NUM;
  camConfig.pin_d5 = Y7_GPIO_NUM;
  camConfig.pin_d6 = Y8_GPIO_NUM;
  camConfig.pin_d7 = Y9_GPIO_NUM;
  camConfig.pin_xclk = XCLK_GPIO_NUM;
  camConfig.pin_pclk = PCLK_GPIO_NUM;
  camConfig.pin_vsync = VSYNC_GPIO_NUM;
  camConfig.pin_href = HREF_GPIO_NUM;
  camConfig.pin_sscb_sda = SIOD_GPIO_NUM;
  camConfig.pin_sscb_scl = SIOC_GPIO_NUM;
  camConfig.pin_pwdn = PWDN_GPIO_NUM;
  camConfig.pin_reset = RESET_GPIO_NUM;
  camConfig.xclk_freq_hz = 10000000; // lowered from 20MHz — trades max frame rate for signal reliability, which is what fixes horizontal streaking on marginal wiring
  camConfig.pixel_format = PIXFORMAT_JPEG;

  // Tuned for smooth remote streaming over a bandwidth-limited tunnel connection
  // rather than maximum sharpness — lower res + more compression = less data
  // per frame = less chance of stuttering. Still plenty clear enough to confirm
  // "yes, a parcel is there" on the lock-event photos too.
  if (psramFound()) {
    camConfig.frame_size = FRAMESIZE_VGA;   // 640x480
    camConfig.jpeg_quality = 15;            // higher number = more compression = smaller frames
    camConfig.fb_count = 2;
  } else {
    camConfig.frame_size = FRAMESIZE_QVGA;  // 320x240
    camConfig.jpeg_quality = 18;
    camConfig.fb_count = 1;
  }

  esp_err_t err = esp_camera_init(&camConfig);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed: 0x%x\n", err);
    ESP.restart();
  }

  // Reduce max auto-gain — lower gain ceiling means less amplification of
  // whatever electrical noise is present, at the cost of slightly dimmer
  // images in low light. Worth trying alongside the lowered xclk above.
  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor) {
    // Raised back up from 2X — that lower value was specifically to reduce
    // noise on the live stream, which we've since dropped. Since flash photos
    // are now the priority, more gain (brighter in low light, some added
    // noise) is the better tradeoff.
    sensor->set_gainceiling(sensor, GAINCEILING_8X);
  }

  config.api_key = API_KEY;
  config.database_url = DATABASE_URL;
  auth.user.email = USER_EMAIL;
  auth.user.password = USER_PASSWORD;
  config.token_status_callback = tokenStatusCallback;

  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);

  // Wait until authenticated before starting the stream — with a timeout,
  // since a bad email/password or a Storage/Auth setup issue would otherwise
  // hang here forever with zero feedback.
  Serial.println("Waiting for Firebase authentication...");
  unsigned long authWaitStart = millis();
  while (!Firebase.ready()) {
    delay(200);
    if (millis() - authWaitStart > 20000UL) {
      Serial.println("Firebase auth TIMED OUT after 20s.");
      Serial.println("Check: USER_EMAIL/USER_PASSWORD match a user in Firebase Console -> Authentication -> Users,");
      Serial.println("and that Email/Password sign-in is Enabled under Sign-in method.");
      break; // continue anyway so at least WiFi/camera diagnostics keep running
    }
  }
  if (Firebase.ready()) {
    Serial.println("Firebase authenticated successfully.");
  }

  if (!Firebase.RTDB.beginStream(&streamData, "/safedrop/lockStatus")) {
    Serial.println("Stream begin error: " + streamData.errorReason());
  }
  Firebase.RTDB.setStreamCallback(&streamData, lockStatusCallback, streamTimeoutCallback);

  if (!Firebase.RTDB.beginStream(&requestStreamData, "/safedrop/photoRequestTimestamp")) {
    Serial.println("Request stream begin error: " + requestStreamData.errorReason());
  }
  Firebase.RTDB.setStreamCallback(&requestStreamData, photoRequestCallback, streamTimeoutCallback);

  Serial.println("SafeDrop camera module ready, watching for lock events.");

  loadCameraSettings();
  Serial.println("photoCooldown = " + String(photoCooldown) + "ms");

  startStreamServer();
}

void loop() {
  static unsigned long lastSettingsCheck = 0;
  if (millis() - lastSettingsCheck > 60000UL) {
    lastSettingsCheck = millis();
    loadCameraSettings();
  }

  if (shouldCapture) {
    shouldCapture = false;
    lastCaptureMillis = millis();
    uploadPhotoAndLog("Photo captured on lock");
  }

  if (shouldCaptureExtra) {
    shouldCaptureExtra = false;

    String reason = "Photo captured";
    if (Firebase.RTDB.getString(&fbdo, "/safedrop/photoRequestReason")) {
      reason = fbdo.stringData();
    }

    bool isTamper = (reason == "Tamper detected");
    bool cooldownActive = (millis() - lastCaptureMillis < photoCooldown);

    if (isTamper || !cooldownActive) {
      lastCaptureMillis = millis();
      uploadPhotoAndLog(reason);
    } else {
      Serial.println("Photo request skipped (cooldown active): " + reason);
    }
  }

  delay(100);
}

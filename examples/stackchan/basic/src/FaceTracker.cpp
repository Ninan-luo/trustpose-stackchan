#include "FaceTracker.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>

void FaceTracker::begin(aiavatar::AIAvatar& avatar, const char* serverHost, uint16_t serverPort) {
    avatar_ = &avatar;
    endpoint_ = "http://";
    endpoint_ += serverHost;
    endpoint_ += ':';
    endpoint_ += serverPort;
    endpoint_ += "/face-track";
    Serial.printf("[FaceTracker] endpoint=%s\n", endpoint_.c_str());
}

void FaceTracker::setActive(bool active) {
    if (active_ == active) return;
    active_ = active;
    hasFace_ = false;
    lastUpdateMs_ = 0;
    Serial.printf("[FaceTracker] %s\n", active ? "active" : "paused");
}

void FaceTracker::resetPose(int16_t yaw, int16_t pitch) {
    yaw_ = constrain(yaw, kYawMin, kYawMax);
    pitch_ = constrain(pitch, kPitchMin, kPitchMax);
    hasFace_ = false;
}

void FaceTracker::update() {
    if (!active_ || !avatar_ || WiFi.status() != WL_CONNECTED ||
        !avatar_->camera().isReady()) {
        return;
    }

    const uint32_t now = millis();
    if (now - lastUpdateMs_ < kUpdateIntervalMs) return;
    lastUpdateMs_ = now;

    uint8_t* jpeg = nullptr;
    size_t jpegLen = 0;
    if (!avatar_->camera().captureJpeg(&jpeg, &jpegLen, 65)) return;

    HTTPClient http;
    http.setConnectTimeout(350);
    http.setTimeout(700);
    http.begin(endpoint_);
    http.addHeader("Content-Type", "image/jpeg");
    const int status = http.POST(jpeg, jpegLen);
    free(jpeg);

    if (status != HTTP_CODE_OK) {
        http.end();
        return;
    }

    JsonDocument response;
    const DeserializationError error = deserializeJson(response, http.getStream());
    http.end();
    if (error || !(response["found"] | false)) {
        hasFace_ = false;
        return;
    }

    const int frameWidth = response["frameWidth"] | 320;
    const int frameHeight = response["frameHeight"] | 240;
    const int errorX = (response["cx"] | frameWidth / 2) - frameWidth / 2;
    const int errorY = (response["cy"] | frameHeight / 2) - frameHeight / 2;

    // The StackChan yaw servo is mounted opposite to the camera X axis.
    int yawStep = abs(errorX) > kDeadZoneX ? -errorX * 11 / 10 : 0;
    int pitchStep = abs(errorY) > kDeadZoneY ? -errorY * 9 / 10 : 0;
    yawStep = constrain(yawStep, -kMaxStep, kMaxStep);
    pitchStep = constrain(pitchStep, -kMaxStep, kMaxStep);

    if (yawStep == 0 && pitchStep == 0) {
        hasFace_ = true;
        lastFaceYaw_ = yaw_;
        lastFaceMs_ = now;
        return;
    }

    yaw_ = constrain(yaw_ + yawStep, kYawMin, kYawMax);
    pitch_ = constrain(pitch_ + pitchStep, kPitchMin, kPitchMax);
    avatar_->motion().move(yaw_, pitch_, kMotionSpeed);
    hasFace_ = true;
    lastFaceYaw_ = yaw_;
    lastFaceMs_ = now;
    Serial.printf("[FaceTracker] face error=%d,%d pose=%d,%d\n",
                  errorX, errorY, yaw_, pitch_);
}

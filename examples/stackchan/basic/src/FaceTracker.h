#pragma once

#include <AIAvatarStackChan.h>
#include <Arduino.h>

class FaceTracker {
public:
    void begin(aiavatar::AIAvatar& avatar, const char* serverHost, uint16_t serverPort);
    void setActive(bool active);
    void resetPose(int16_t yaw, int16_t pitch);
    void update();

    bool active() const { return active_; }
    bool hasFace() const { return hasFace_; }
    bool hasSeenFace() const { return lastFaceMs_ != 0; }
    int16_t lastFaceYaw() const { return lastFaceYaw_; }
    int16_t yaw() const { return yaw_; }
    int16_t pitch() const { return pitch_; }

private:
    static constexpr uint32_t kUpdateIntervalMs = 150;
    static constexpr int kDeadZoneX = 16;
    static constexpr int kDeadZoneY = 14;
    static constexpr int16_t kYawMin = -300;
    static constexpr int16_t kYawMax = 300;
    static constexpr int16_t kPitchMin = 350;
    static constexpr int16_t kPitchMax = 680;
    static constexpr int16_t kMaxStep = 45;
    static constexpr uint16_t kMotionSpeed = 220;

    aiavatar::AIAvatar* avatar_ = nullptr;
    String endpoint_;
    bool active_ = false;
    bool hasFace_ = false;
    int16_t yaw_ = 0;
    int16_t pitch_ = 550;
    int16_t lastFaceYaw_ = 0;
    uint32_t lastUpdateMs_ = 0;
    uint32_t lastFaceMs_ = 0;
};

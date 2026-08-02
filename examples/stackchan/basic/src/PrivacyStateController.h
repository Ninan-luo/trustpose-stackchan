#pragma once

#include <AIAvatarStackChan.h>
#include <Arduino.h>
#include <M5Unified.h>

#include "FaceTracker.h"

enum class PrivacyState : uint8_t {
    Private = 0,
    Standby,
    Receiving,
    Processing,
    Responding,
    Complete,
    Error,
};

class PrivacyStateController {
public:
    struct StatePresentation {
        const char* label;
        const char* detail;
        int16_t yaw;
        int16_t pitch;
        aiavatar::RgbColor led;
        aiavatar::Expression expression;
        uint16_t textColor;
        bool breatheLed;
    };

    void begin(aiavatar::AIAvatar& avatar, const char* serverHost, uint16_t serverPort);
    void update();

    PrivacyState state() const { return state_; }

private:
    static PrivacyStateController* s_instance;
    static void onStartStatic(const char* requestText);
    static void onFinalStatic(const char* responseText, const char* voiceText);
    static void onErrorStatic(const char* message);
    static void drawStatusOverlayStatic(LGFX_Sprite* canvas);

    void updateTopTouch();
    void updateStateFromRuntime();
    void updateCompleteMotion(uint32_t elapsedMs);
    void updateCancelMotion(uint32_t elapsedMs);
    void updateLed();
    void updateErrorMotion(uint32_t elapsedMs);
    void enterState(PrivacyState state);
    void enterPrivate();
    void cancelProcessing();
    void onStart();
    void onFinal();
    void drawStatusOverlay(LGFX_Sprite* canvas) const;
    const StatePresentation& presentation() const;

    aiavatar::AIAvatar* avatar_ = nullptr;
    FaceTracker faceTracker_;
    PrivacyState state_ = PrivacyState::Private;
    uint32_t stateStartMs_ = 0;
    uint32_t lastActivityMs_ = 0;
    uint32_t topPressStartMs_ = 0;
    uint32_t privateInputReadyMs_ = 0;
    uint32_t lastLedUpdateMs_ = 0;
    bool receiveStartedForPress_ = false;
    volatile bool requestStarted_ = false;
    volatile bool finalReceived_ = false;
    bool processingCancelArmed_ = false;
    bool cancelling_ = false;
    PrivacyState topPressState_ = PrivacyState::Private;
    int16_t privateAwayYaw_ = 300;
    uint8_t completeMotionPhase_ = 0;
    uint8_t cancelMotionPhase_ = 0;
    uint8_t errorMotionPhase_ = 0;
};

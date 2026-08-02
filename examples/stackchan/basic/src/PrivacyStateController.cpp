#include "PrivacyStateController.h"

#include <M5StackChan.h>
#include <cmath>

namespace {

// Servo values use tenths of a degree. The BSP interpolates at 20 ms intervals.
constexpr PrivacyStateController::StatePresentation kPresentations[] = {
    {"PRIVATE", "SENSING OFF", 300, 350, {0, 26, 26}, aiavatar::Expression::Neutral, TFT_CYAN, false},
    {"STANDBY", "NOT LISTENING", 300, 550, {25, 25, 25}, aiavatar::Expression::Neutral, TFT_WHITE, false},
    {"RECEIVING", "MIC ON", 0, 550, {0, 110, 0}, aiavatar::Expression::Neutral, TFT_GREEN, true},
    {"PROCESSING", "MIC OFF", -100, 680, {120, 80, 0}, aiavatar::Expression::Neutral, TFT_YELLOW, true},
    {"RESPONDING", "MIC OFF", 0, 550, {0, 0, 110}, aiavatar::Expression::Neutral, TFT_BLUE, false},
    {"COMPLETE", "DONE", 0, 550, {0, 110, 0}, aiavatar::Expression::Joy, TFT_GREEN, false},
    {"ERROR", "OPERATION FAILED", 0, 550, {130, 0, 0}, aiavatar::Expression::Sorrow, TFT_RED, false},
};

constexpr uint16_t kNormalMotionSpeed = 500;
constexpr uint16_t kAttentionMotionSpeed = 600;
constexpr uint32_t kReceiveHoldMs = 300;
constexpr uint32_t kPrivateInputGuardMs = 700;
constexpr uint32_t kPrivateClickMinMs = 40;
constexpr uint32_t kPrivateClickMaxMs = 800;
constexpr uint32_t kStandbyTimeoutMs = 30000;
constexpr uint32_t kCompleteDurationMs = 1000;
constexpr uint32_t kBreathingPeriodMs = 1200;
constexpr uint32_t kLedUpdateMs = 33;
constexpr uint32_t kCancelArmTimeoutMs = 3000;

aiavatar::RgbColor scaleColor(aiavatar::RgbColor color, float scale) {
    return {
        static_cast<uint8_t>(color.r * scale),
        static_cast<uint8_t>(color.g * scale),
        static_cast<uint8_t>(color.b * scale),
    };
}

}  // namespace

PrivacyStateController* PrivacyStateController::s_instance = nullptr;

void PrivacyStateController::begin(aiavatar::AIAvatar& avatar,
                                   const char* serverHost,
                                   uint16_t serverPort) {
    avatar_ = &avatar;
    s_instance = this;
    faceTracker_.begin(avatar, serverHost, serverPort);

    // The physical top sensor belongs exclusively to this privacy state machine.
    avatar_->motion().setNadeSensorEnabled(false);
    avatar_->motion().setSpeakingMotionEnabled(false);
    avatar_->systemUI().setTouchPushToTalkEnabled(false);
    avatar_->setVisionEnabled(false);
    avatar_->onStart(PrivacyStateController::onStartStatic);
    avatar_->onFinal(PrivacyStateController::onFinalStatic);
    avatar_->onError(PrivacyStateController::onErrorStatic);
    avatar_->onOverlay(PrivacyStateController::drawStatusOverlayStatic);

    avatar_->setMicMuted(true);
    state_ = PrivacyState::Private;
    stateStartMs_ = millis();
    lastActivityMs_ = stateStartMs_;
    enterState(PrivacyState::Private);
}

void PrivacyStateController::update() {
    if (!avatar_) return;

    // Background streaming is forbidden; PTT bypasses this only while Receiving.
    if (!avatar_->isMicMuted()) avatar_->setMicMuted(true);

    const PrivacyState previousState = state_;
    updateTopTouch();
    updateStateFromRuntime();

    // Commit the new status text before face tracking can block this loop on
    // camera capture or HTTP. LEDs are applied immediately in enterState().
    if (state_ != previousState) avatar_->display().update();

    faceTracker_.update();

    const uint32_t elapsed = millis() - stateStartMs_;
    if (state_ == PrivacyState::Complete) updateCompleteMotion(elapsed);
    if (state_ == PrivacyState::Error) updateErrorMotion(elapsed);
    if (cancelling_) updateCancelMotion(elapsed);

    if (state_ == PrivacyState::Standby && millis() - lastActivityMs_ >= kStandbyTimeoutMs) {
        enterPrivate();
    }

    if (processingCancelArmed_ && elapsed >= kCancelArmTimeoutMs) {
        processingCancelArmed_ = false;
        avatar_->display().setDirty();
    }


    updateLed();
}

void PrivacyStateController::updateTopTouch() {
    auto& touch = M5StackChan.TouchSensor;
    const uint32_t now = millis();

    if (touch.wasPressed()) {
        topPressStartMs_ = now;
        topPressState_ = state_;
        lastActivityMs_ = now;
        receiveStartedForPress_ = false;
        // Give push-to-talk timing priority over the synchronous face request.
        // Tracking resumes on release if this press does not reach the hold threshold.
        if (state_ == PrivacyState::Standby) faceTracker_.setActive(false);
    }

    if (touch.isPressed()) {
        const uint32_t heldMs = now - topPressStartMs_;

        if (state_ == PrivacyState::Standby && !receiveStartedForPress_ && heldMs >= kReceiveHoldMs) {
            receiveStartedForPress_ = avatar_->startPushToTalk();
            if (receiveStartedForPress_) enterState(PrivacyState::Receiving);
        }
    }

    if (!touch.wasReleased()) return;

    lastActivityMs_ = now;

    if (receiveStartedForPress_ && avatar_->isPushToTalkActive()) {
        // Close the microphone before moving into the Processing posture.
        avatar_->endPushToTalk();
        enterState(PrivacyState::Processing);
        return;
    }

    if (state_ == PrivacyState::Standby && topPressState_ == PrivacyState::Standby) {
        faceTracker_.setActive(true);
    }

    if (!touch.wasClicked()) return;

    if (state_ == PrivacyState::Private) {
        const uint32_t pressDurationMs = now - topPressStartMs_;
        if (topPressState_ != PrivacyState::Private ||
            static_cast<int32_t>(now - privateInputReadyMs_) < 0 ||
            pressDurationMs < kPrivateClickMinMs ||
            pressDurationMs > kPrivateClickMaxMs) {
            Serial.printf("[Privacy] ignored stale/private touch duration=%u origin=%u\n",
                          static_cast<unsigned>(pressDurationMs),
                          static_cast<unsigned>(topPressState_));
            return;
        }
        enterState(PrivacyState::Standby);
    } else if (state_ == PrivacyState::Processing) {
        if (!processingCancelArmed_) {
            processingCancelArmed_ = true;
            stateStartMs_ = now;
            avatar_->display().setDirty();
        } else {
            cancelProcessing();
        }
    }
}

void PrivacyStateController::updateStateFromRuntime() {
    if (cancelling_ || state_ == PrivacyState::Private ||
        state_ == PrivacyState::Complete || state_ == PrivacyState::Error) return;

    if (avatar_->isPushToTalkActive()) {
        if (state_ != PrivacyState::Receiving) enterState(PrivacyState::Receiving);
        return;
    }

    if (avatar_->speaker().isPlaying()) {
        if (state_ != PrivacyState::Responding) enterState(PrivacyState::Responding);
        return;
    }

    if (avatar_->isServerProcessing()) {
        if (state_ != PrivacyState::Processing) enterState(PrivacyState::Processing);
        return;
    }

    if (state_ == PrivacyState::Responding ||
        (state_ == PrivacyState::Processing && requestStarted_ && finalReceived_ &&
         avatar_->speaker().queuedSamples() == 0)) {
        enterState(PrivacyState::Complete);
    }
}

void PrivacyStateController::updateCompleteMotion(uint32_t elapsedMs) {
    if (completeMotionPhase_ == 0) {
        avatar_->motion().move(0, 400, kNormalMotionSpeed);
        completeMotionPhase_ = 1;
    } else if (completeMotionPhase_ == 1 && elapsedMs >= 300) {
        avatar_->motion().move(0, 550, kNormalMotionSpeed);
        completeMotionPhase_ = 2;
    }

    if (elapsedMs >= kCompleteDurationMs) enterPrivate();
}

void PrivacyStateController::updateCancelMotion(uint32_t elapsedMs) {
    if (cancelMotionPhase_ == 0) {
        avatar_->motion().move(-120, 550, kAttentionMotionSpeed);
        cancelMotionPhase_ = 1;
    } else if (cancelMotionPhase_ == 1 && elapsedMs >= 200) {
        avatar_->motion().move(120, 550, kAttentionMotionSpeed);
        cancelMotionPhase_ = 2;
    } else if (cancelMotionPhase_ == 2 && elapsedMs >= 400) {
        avatar_->motion().move(0, 550, kAttentionMotionSpeed);
        cancelMotionPhase_ = 3;
    } else if (cancelMotionPhase_ == 3 && elapsedMs >= 650) {
        cancelling_ = false;
        enterState(PrivacyState::Standby);
    }
}

void PrivacyStateController::updateErrorMotion(uint32_t elapsedMs) {
    if (errorMotionPhase_ == 0) {
        avatar_->motion().move(-120, 550, kAttentionMotionSpeed);
        errorMotionPhase_ = 1;
    } else if (errorMotionPhase_ == 1 && elapsedMs >= 200) {
        avatar_->motion().move(120, 550, kAttentionMotionSpeed);
        errorMotionPhase_ = 2;
    } else if (errorMotionPhase_ == 2 && elapsedMs >= 400) {
        avatar_->motion().move(0, 550, kAttentionMotionSpeed);
        errorMotionPhase_ = 3;
    }

    if (elapsedMs >= 1500) enterState(PrivacyState::Standby);
}

void PrivacyStateController::updateLed() {
    const uint32_t now = millis();
    if (now - lastLedUpdateMs_ < kLedUpdateMs) return;
    lastLedUpdateMs_ = now;

    const StatePresentation& p = presentation();
    if (state_ == PrivacyState::Error) {
        const uint32_t elapsed = now - stateStartMs_;
        const bool on = elapsed < 150 || (elapsed >= 300 && elapsed < 450);
        avatar_->leds().setColor(on ? p.led : aiavatar::RgbColor{0, 0, 0});
        return;
    }
    if (!p.breatheLed) {
        avatar_->leds().setColor(p.led);
        return;
    }

    const float phase = static_cast<float>(now % kBreathingPeriodMs) / kBreathingPeriodMs;
    const float wave = (sinf(phase * 2.0f * static_cast<float>(M_PI) - static_cast<float>(M_PI) / 2.0f) + 1.0f) / 2.0f;
    avatar_->leds().setColor(scaleColor(p.led, 0.18f + 0.82f * wave));
}

void PrivacyStateController::enterState(PrivacyState state) {
    state_ = state;
    stateStartMs_ = millis();
    processingCancelArmed_ = false;
    completeMotionPhase_ = 0;
    errorMotionPhase_ = 0;

    if (state == PrivacyState::Standby) lastActivityMs_ = stateStartMs_;

    if (state == PrivacyState::Receiving) {
        requestStarted_ = false;
        finalReceived_ = false;
    }

    if (state != PrivacyState::Processing) finalReceived_ = false;

    const StatePresentation& p = presentation();
    avatar_->leds().stopAnimation();
    avatar_->leds().setColor(p.led);

    if (state == PrivacyState::Standby) {
        // Private deliberately points the camera away from the user. Turn back to
        // the last known face direction so the camera can immediately reacquire it.
        const int16_t standbyYaw =
            faceTracker_.hasSeenFace() ? faceTracker_.lastFaceYaw() : 0;
        faceTracker_.resetPose(standbyYaw, p.pitch);
        faceTracker_.setActive(true);
        avatar_->motion().move(standbyYaw, p.pitch, kAttentionMotionSpeed);
    } else if (state == PrivacyState::Responding) {
        // Resume tracking from the pose locked at the end of Standby.
        faceTracker_.setActive(true);
    } else {
        faceTracker_.setActive(false);
        const bool keepTrackedPose =
            state == PrivacyState::Receiving || state == PrivacyState::Processing;
        if (!keepTrackedPose) {
            const int16_t targetYaw = state == PrivacyState::Private ? privateAwayYaw_ : p.yaw;
            avatar_->motion().move(
                targetYaw,
                p.pitch,
                state == PrivacyState::Receiving ? kAttentionMotionSpeed : kNormalMotionSpeed
            );
        }
    }
    avatar_->face().setExpression(p.expression);
    avatar_->face().setEyesClosed(state == PrivacyState::Private);
    avatar_->face().setBlinkingEnabled(
        state == PrivacyState::Standby ||
        state == PrivacyState::Receiving ||
        state == PrivacyState::Responding
    );
    avatar_->display().setDirty();

    if (state == PrivacyState::Private) {
        privateInputReadyMs_ = stateStartMs_ + kPrivateInputGuardMs;
    }

    Serial.printf(
        "[Privacy] state=%s capture=%s processing=%d playing=%d\n",
        p.label,
        state == PrivacyState::Receiving ? "active" : "off",
        avatar_->isServerProcessing() ? 1 : 0,
        avatar_->speaker().isPlaying() ? 1 : 0
    );

}

void PrivacyStateController::enterPrivate() {
    cancelling_ = false;
    receiveStartedForPress_ = false;
    processingCancelArmed_ = false;
    if (faceTracker_.hasSeenFace()) {
        const int16_t faceYaw = faceTracker_.lastFaceYaw();
        if (faceYaw > 40) {
            privateAwayYaw_ = -300;
        } else if (faceYaw < -40) {
            privateAwayYaw_ = 300;
        }
        Serial.printf("[Privacy] faceYaw=%d privateAwayYaw=%d\n",
                      faceYaw, privateAwayYaw_);
    }
    enterState(PrivacyState::Private);
}

void PrivacyStateController::cancelProcessing() {
    avatar_->cancelInteraction();
    cancelling_ = true;
    cancelMotionPhase_ = 0;
    stateStartMs_ = millis();
    processingCancelArmed_ = false;
    avatar_->display().setDirty();
    Serial.println("[Privacy] processing cancelled by second tap");
}

void PrivacyStateController::onFinal() {
    if (requestStarted_) finalReceived_ = true;
}

void PrivacyStateController::onStart() {
    requestStarted_ = true;
    finalReceived_ = false;
}

void PrivacyStateController::onStartStatic(const char* requestText) {
    (void)requestText;
    if (s_instance) s_instance->onStart();
}

void PrivacyStateController::onFinalStatic(const char* responseText, const char* voiceText) {
    (void)responseText;
    (void)voiceText;
    if (s_instance) s_instance->onFinal();
}

void PrivacyStateController::onErrorStatic(const char* message) {
    Serial.printf("[Privacy] server error: %s\n", message ? message : "unknown");
    if (s_instance) s_instance->enterState(PrivacyState::Error);
}

void PrivacyStateController::drawStatusOverlayStatic(LGFX_Sprite* canvas) {
    if (s_instance) s_instance->drawStatusOverlay(canvas);
}

void PrivacyStateController::drawStatusOverlay(LGFX_Sprite* canvas) const {
    if (!canvas) return;
    const StatePresentation& p = presentation();
    const int barX = 10;
    const int barY = canvas->height() - 43;
    const int barW = canvas->width() - 20;
    const int barH = 35;

    canvas->fillRoundRect(barX, barY, barW, barH, 8, 0x1082);
    canvas->drawRoundRect(barX, barY, barW, barH, 8, p.textColor);
    canvas->setFont(nullptr);
    canvas->setTextDatum(middle_left);
    canvas->setTextSize(2);
    canvas->setTextColor(p.textColor, 0x1082);
    canvas->drawString(p.label, barX + 10, barY + barH / 2);

    const char* detail = p.detail;
    if (state_ == PrivacyState::Processing && processingCancelArmed_) {
        detail = "TAP AGAIN TO CANCEL";
    }
    canvas->setTextDatum(middle_right);
    canvas->setTextSize(1);
    canvas->drawString(detail, barX + barW - 10, barY + barH / 2);
}

const PrivacyStateController::StatePresentation& PrivacyStateController::presentation() const {
    return kPresentations[static_cast<uint8_t>(state_)];
}

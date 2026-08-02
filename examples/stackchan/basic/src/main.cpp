#include <Arduino.h>
#include <M5Unified.h>

#include "AIAvatarStackChan.h"
#include "PrivacyStateController.h"
#include "secrets.h"

static aiavatar::Config config;
static aiavatar::ResourceProvider resources;
static aiavatar::AIAvatar avatar;
static PrivacyStateController privacyState;

void setup()
{
    Serial.begin(115200);

    uint32_t serialStart = millis();

    while (!Serial && millis() - serialStart < 3000) {
        delay(10);
    }

    delay(300);

    Serial.println();
    Serial.println("[Main] Starting no-SD AIAvatar");

    // 初始化CoreS3
    auto m5Config = M5.config();
    M5.begin(m5Config);

    Serial.println("[Main] M5 initialized");

    Serial.printf(
        "[Main] Free heap: %u, PSRAM: %u\n",
        ESP.getFreeHeap(),
        ESP.getFreePsram()
    );

    /*
     * 无SD卡配置
     */

    // 设置Wi-Fi
    strlcpy(
        config.wifiSsid,
        WIFI_SSID,
        sizeof(config.wifiSsid)
    );

    strlcpy(
        config.wifiPass,
        WIFI_PASSWORD,
        sizeof(config.wifiPass)
    );

    // 设置电脑端AI服务器
    strlcpy(
        config.wsHost,
        SERVER_HOST,
        sizeof(config.wsHost)
    );

    config.wsPort = SERVER_PORT;

    strlcpy(
        config.wsPath,
        "/ws",
        sizeof(config.wsPath)
    );

    strlcpy(
        config.userId,
        "privacy-posture",
        sizeof(config.userId)
    );

    // Push-to-Talk参数
    config.pttHoldThresholdMs = 300;
    config.pttMaxSeconds = 20;
    config.pttMinSeconds = 0.3f;

    // 初始音量
    config.speakerVolume = 160;

    // 启用状态图标
    config.statusOverlayEnabled = true;

    // 快速启动
    config.fastStartup = true;

    /*
     * 如果读取电机位置时发生异常，
     * 禁止自动姿态同步可以降低突然跳动的风险。
     */
    config.stackChanAutoAngleSync = false;

    // 启用StackChan电机和身体硬件
    avatar.useStackChan();
    avatar.face().useClassicRobotFace();

    Serial.println("[Main] Starting AIAvatar");

    if (!avatar.begin(config, resources)) {
        Serial.println("[Main] AIAvatar initialization failed");

        while (true) {
            delay(1000);
        }
    }

    // Privacy-first default: only record while push-to-talk is held.
    avatar.setMicMuted(true);

    // Bind the embodied privacy presentation to real capture/processing/playback state.
    privacyState.begin(avatar, SERVER_HOST, SERVER_PORT);

    Serial.println("[Main] AIAvatar initialized");
}

void loop()
{
    avatar.update();
    privacyState.update();

    delay(1);
}

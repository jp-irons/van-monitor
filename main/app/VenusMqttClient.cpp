#include "VenusMqttClient.hpp"

#include "logger/Logger.hpp"

#include "esp_mac.h"
#include "nvs.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cstdlib>   // strtof

static logger::Logger log{app::VenusMqttClient::TAG};

namespace app {

// ── Destructor ────────────────────────────────────────────────────────────────

VenusMqttClient::~VenusMqttClient() {
    if (client_) {
        esp_mqtt_client_stop(client_);
        esp_mqtt_client_destroy(client_);
        client_ = nullptr;
    }
}

// ── start ─────────────────────────────────────────────────────────────────────

void VenusMqttClient::start() {
    if (started_) return;

    // ── Read NVS config ───────────────────────────────────────────────────────
    {
        nvs_handle_t h;
        if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
            log.info("no venus config in NVS — MQTT not started");
            return;
        }
        size_t len = sizeof(brokerIp_);
        nvs_get_str(h, "broker_ip", brokerIp_, &len);
        len = sizeof(portalId_);
        nvs_get_str(h, "portal_id", portalId_, &len);
        nvs_get_u16(h, "solar_inst1", &solarInst1_);
        nvs_get_u16(h, "solar_inst2", &solarInst2_);
        nvs_get_u8 (h, "tank_pub",    &tankPub_);
        nvs_close(h);
    }

    if (brokerIp_[0] == '\0') {
        log.info("broker_ip not configured — MQTT not started");
        return;
    }

    // ── Pre-compute topic strings ─────────────────────────────────────────────
    if (portalId_[0] != '\0') {
        snprintf(keepaliveTopic_,  sizeof(keepaliveTopic_),
                 "R/%s/keepalive",                    portalId_);
        snprintf(topicSoc_,        sizeof(topicSoc_),
                 "N/%s/system/0/Dc/Battery/Soc",      portalId_);
        snprintf(topicVoltage_,    sizeof(topicVoltage_),
                 "N/%s/system/0/Dc/Battery/Voltage",  portalId_);
        snprintf(topicCurrent_,    sizeof(topicCurrent_),
                 "N/%s/system/0/Dc/Battery/Current",  portalId_);
        snprintf(topicSolarW1_,     sizeof(topicSolarW1_),
                 "N/%s/solarcharger/%u/Yield/Power",  portalId_, solarInst1_);
        snprintf(topicSolarYield1_, sizeof(topicSolarYield1_),
                 "N/%s/solarcharger/%u/History/Daily/0/Yield", portalId_, solarInst1_);
        if (solarInst2_ != 0) {
            snprintf(topicSolarW2_,     sizeof(topicSolarW2_),
                     "N/%s/solarcharger/%u/Yield/Power",  portalId_, solarInst2_);
            snprintf(topicSolarYield2_, sizeof(topicSolarYield2_),
                     "N/%s/solarcharger/%u/History/Daily/0/Yield", portalId_, solarInst2_);
            log.info("solar charger 2 instance %u configured", solarInst2_);
        }
        log.info("portal_id=%s  keepalive: %s", portalId_, keepaliveTopic_);
    } else {
        log.warn("portal_id not configured — keepalive and subscriptions disabled");
    }

    // ── Own topics, keyed by the last 3 bytes of the Wi-Fi STA MAC ───────────
    {
        uint8_t mac[6] = {};
        esp_read_mac(mac, ESP_MAC_WIFI_STA);
        snprintf(topicWater_,  sizeof(topicWater_),
                 "vanmonitor/%02x%02x%02x/tank/water", mac[3], mac[4], mac[5]);
        snprintf(topicLevel_,  sizeof(topicLevel_),
                 "vanmonitor/%02x%02x%02x/level",      mac[3], mac[4], mac[5]);
        snprintf(topicStatus_, sizeof(topicStatus_),
                 "vanmonitor/%02x%02x%02x/status",     mac[3], mac[4], mac[5]);
        log.info("water → %s (%s)", topicWater_, tankPub_ ? "enabled" : "disabled");
        log.info("level → %s", topicLevel_);
    }

    // ── Init esp_mqtt_client ──────────────────────────────────────────────────
    char uri[80];
    snprintf(uri, sizeof(uri), "mqtt://%s:1883", brokerIp_);
    log.info("connecting to %s", uri);

    esp_mqtt_client_config_t cfg = {};
    cfg.broker.address.uri = uri;
    cfg.session.keepalive  = 60;   // MQTT protocol keepalive (seconds)

    // Broker publishes "offline" (retained) on our status topic if we drop.
    cfg.session.last_will.topic  = topicStatus_;
    cfg.session.last_will.msg    = "offline";
    cfg.session.last_will.qos    = 1;
    cfg.session.last_will.retain = 1;

    client_ = esp_mqtt_client_init(&cfg);
    if (!client_) {
        log.error("esp_mqtt_client_init failed");
        return;
    }

    esp_mqtt_client_register_event(client_, MQTT_EVENT_ANY,
                                   mqttEventHandler, this);
    esp_err_t err = esp_mqtt_client_start(client_);
    if (err != ESP_OK) {
        log.error("esp_mqtt_client_start failed: %s", esp_err_to_name(err));
        esp_mqtt_client_destroy(client_);
        client_ = nullptr;
        return;
    }

    started_ = true;
    log.info("MQTT client started");
}

// ── loop ──────────────────────────────────────────────────────────────────────

void VenusMqttClient::loop(uint32_t tick) {
    if (!client_ || !connected_.load()) return;
    if (keepaliveTopic_[0] == '\0') return;

    // Send immediately after each (re)connect, then on the normal interval.
    bool justConn = justConnected_.exchange(false);
    if (justConn || (tick - lastKeepaliveTick_ >= KEEPALIVE_TICKS)) {
        esp_mqtt_client_publish(client_, keepaliveTopic_, "", 0, 0, 0);
        lastKeepaliveTick_ = tick;
        log.info("keepalive → %s", keepaliveTopic_);
    }
}

// ── fillBattery ───────────────────────────────────────────────────────────────

void VenusMqttClient::fillBattery(display::BatteryData& out) const {
    // Individual float reads are single-instruction atomic on Xtensa LX7.
    // See threading note in VenusMqttClient.hpp.
    out.soc           = latestSoc_;
    out.voltage       = latestVoltage_;
    out.current       = latestCurrent_;
    out.solarW        = latestSolarW1_        + latestSolarW2_;
    out.solarYieldKwh = latestSolarYieldKwh1_ + latestSolarYieldKwh2_;
    out.loadW         = 0.0f;  // not yet subscribed
}

// ── publishWater ──────────────────────────────────────────────────────────────

void VenusMqttClient::publishWater(const display::WaterData& water,
                                   uint32_t tankLitres, bool hasReading,
                                   uint32_t tick) {
    if (!client_ || !connected_.load() || !tankPub_ || !hasReading) return;
    if (topicWater_[0] == '\0') return;

    const float pct     = std::clamp(water.pct, 0.0f, 100.0f);
    const uint32_t since = tick - lastWaterTick_;

    const bool due     = waterDue_.load();
    const bool periodic = since >= WATER_PERIOD_TICKS;
    const bool moved    = since >= WATER_MIN_GAP_TICKS &&
                          (pct - lastWaterPct_ >= WATER_DELTA_PCT ||
                           lastWaterPct_ - pct >= WATER_DELTA_PCT);
    if (!due && !periodic && !moved) return;

    const float capacityM3  = static_cast<float>(tankLitres) / 1000.0f;
    const float remainingM3 = std::max(0.0f, water.litres) / 1000.0f;

    char payload[96];
    int n = snprintf(payload, sizeof(payload),
                     "{\"Level\":%.1f,\"Remaining\":%.4f,\"Capacity\":%.3f}",
                     pct, remainingM3, capacityM3);

    int msgId = esp_mqtt_client_publish(client_, topicWater_, payload, n, 0, 0);
    if (msgId < 0) {
        log.warn("water publish failed");
        return;   // retry on the next tick
    }

    waterDue_      = false;
    lastWaterTick_ = tick;
    lastWaterPct_  = pct;
    log.debug("water → %s %s", topicWater_, payload);
}

// ── publishLevel ──────────────────────────────────────────────────────────────

void VenusMqttClient::publishLevel(bool valid, float pitch, float roll,
                                   bool enabled, uint32_t tick) {
    if (!client_ || !connected_.load() || !enabled || !valid) return;
    if (topicLevel_[0] == '\0') return;

    pitch = std::clamp(pitch, -90.0f, 90.0f);
    roll  = std::clamp(roll,  -90.0f, 90.0f);

    // No <cmath> here: its global ::log would clash with the file-scope logger.
    auto absf = [](float v) { return v < 0.0f ? -v : v; };

    const uint32_t since = tick - lastLevelTick_;
    const bool due      = levelDue_.load();
    const bool periodic = since >= LEVEL_PERIOD_TICKS;
    const bool moved    = since >= LEVEL_MIN_GAP_TICKS &&
                          (absf(pitch - lastPitch_) >= LEVEL_DELTA_DEG ||
                           absf(roll  - lastRoll_)  >= LEVEL_DELTA_DEG);
    if (!due && !periodic && !moved) return;

    char payload[48];
    int n = snprintf(payload, sizeof(payload),
                     "{\"pitch\":%.1f,\"roll\":%.1f}", pitch, roll);

    int msgId = esp_mqtt_client_publish(client_, topicLevel_, payload, n, 0, 0);
    if (msgId < 0) {
        log.warn("level publish failed");
        return;   // retry on the next tick
    }

    levelDue_      = false;
    lastLevelTick_ = tick;
    lastPitch_     = pitch;
    lastRoll_      = roll;
    log.debug("level → %s %s", topicLevel_, payload);
}

// ── MQTT event handler ────────────────────────────────────────────────────────

void VenusMqttClient::mqttEventHandler(void* args, esp_event_base_t /*base*/,
                                       int32_t eventId, void* eventData) {
    auto* self  = static_cast<VenusMqttClient*>(args);
    auto* event = static_cast<esp_mqtt_event_handle_t>(eventData);
    self->onEvent(event);
    (void)eventId;
}

void VenusMqttClient::onEvent(esp_mqtt_event_handle_t event) {
    switch (event->event_id) {

        case MQTT_EVENT_CONNECTED:
            log.info("connected to broker");
            connected_     = true;
            justConnected_ = true;   // signal loop() to send keepalive immediately
            waterDue_      = true;   // and publishWater() to send a fresh reading
            levelDue_      = true;   // and publishLevel() likewise

            if (topicStatus_[0] != '\0') {
                esp_mqtt_client_publish(client_, topicStatus_, "online", 0, 1, 1);
            }

            // Subscribe to battery / solar topics (only if portal_id was configured)
            if (topicSoc_[0] != '\0') {
                esp_mqtt_client_subscribe(client_, topicSoc_,        0);
                esp_mqtt_client_subscribe(client_, topicVoltage_,    0);
                esp_mqtt_client_subscribe(client_, topicCurrent_,    0);
                esp_mqtt_client_subscribe(client_, topicSolarW1_,     0);
                esp_mqtt_client_subscribe(client_, topicSolarYield1_, 0);
                if (solarInst2_ != 0) {
                    esp_mqtt_client_subscribe(client_, topicSolarW2_,     0);
                    esp_mqtt_client_subscribe(client_, topicSolarYield2_, 0);
                }
                log.info("subscribed to battery + solar topics (%s)",
                         solarInst2_ != 0 ? "2 chargers" : "1 charger");
            }
            break;

        case MQTT_EVENT_DATA: {
            if (event->topic_len == 0 || event->data_len == 0) break;

            float val;
            if (!parseVenusValue(event->data, event->data_len, val)) break;

            // Match incoming topic (NOT null-terminated — use topic_len)
            auto topicIs = [&](const char* t) -> bool {
                return static_cast<int>(strlen(t)) == event->topic_len &&
                       memcmp(t, event->topic, event->topic_len) == 0;
            };

            if      (topicIs(topicSoc_))         { latestSoc_            = val; }
            else if (topicIs(topicVoltage_))      { latestVoltage_        = val; }
            else if (topicIs(topicCurrent_))      { latestCurrent_        = val; }
            else if (topicIs(topicSolarW1_))      { latestSolarW1_        = val; }
            else if (topicIs(topicSolarYield1_))  { latestSolarYieldKwh1_ = val; }
            else if (topicIs(topicSolarW2_))      { latestSolarW2_        = val; }
            else if (topicIs(topicSolarYield2_))  { latestSolarYieldKwh2_ = val; }
            break;
        }

        case MQTT_EVENT_DISCONNECTED:
            log.warn("disconnected from broker");
            connected_ = false;
            break;

        case MQTT_EVENT_ERROR:
            log.warn("MQTT error — type %d", (int)event->error_handle->error_type);
            break;

        default:
            break;
    }
}

// ── parseVenusValue ───────────────────────────────────────────────────────────

// Venus OS publishes each topic as:  {"value": 85.2}  or  {"value": null}
// This helper extracts the float value without a full JSON parser.
// Returns false for null payloads or parse failures.
// Note: data is NOT null-terminated; use dlen for bounds checking.
bool VenusMqttClient::parseVenusValue(const char* data, int dlen, float& out) {
    // Find "value" key
    for (int i = 0; i <= dlen - 7; ++i) {
        if (memcmp(data + i, "\"value\"", 7) != 0) continue;

        const char* p   = data + i + 7;
        const char* end = data + dlen;

        // Skip ':' and whitespace
        while (p < end && (*p == ':' || *p == ' ')) ++p;
        if (p >= end) return false;

        // Reject null
        if (end - p >= 4 && memcmp(p, "null", 4) == 0) return false;

        // Copy to a null-terminated buffer for strtof
        char num[32];
        int  n = static_cast<int>(end - p);
        if (n > 31) n = 31;
        memcpy(num, p, n);
        num[n] = '\0';

        char* endp;
        out = strtof(num, &endp);
        return endp != num;
    }
    return false;
}

} // namespace app

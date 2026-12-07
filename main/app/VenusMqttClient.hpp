#pragma once

#include "DisplayContext.hpp"
#include "mqtt_client.h"

#include <atomic>
#include <cstdint>

namespace app {

/**
 * VenusMqttClient — manages the ESP-IDF MQTT connection to a Venus OS broker.
 *
 * Steps 2 + 3 of the Venus OS integration:
 *   - Reads broker_ip, portal_id, solar_inst1, and solar_inst2 from NVS
 *     namespace "venus".
 *   - Connects to mqtt://<broker_ip>:1883 (no auth — local network only).
 *   - Sends a keepalive publish to R/<portal_id>/keepalive immediately on
 *     connect and every ~55 s thereafter, which Venus OS requires before it
 *     will publish any data.
 *
 * Step 4 — subscriptions:
 *   On connect, subscribes to:
 *     N/<portal_id>/system/0/Dc/Battery/Soc           → latestSoc_
 *     N/<portal_id>/system/0/Dc/Battery/Voltage       → latestVoltage_
 *     N/<portal_id>/system/0/Dc/Battery/Current       → latestCurrent_
 *     N/<portal_id>/solarcharger/<inst1>/Yield/Power  → latestSolarW1_
 *     N/<portal_id>/solarcharger/<inst1>/Yield/User   → latestSolarYieldKwh1_
 *   If solar_inst2 is non-zero, also subscribes to:
 *     N/<portal_id>/solarcharger/<inst2>/Yield/Power  → latestSolarW2_
 *     N/<portal_id>/solarcharger/<inst2>/Yield/User   → latestSolarYieldKwh2_
 *   fillBattery() sums both chargers' values.
 *   Venus publishes each as {"value": <number>} or {"value": null}.
 *
 * Water level publish (to a Node-RED virtual tank on the GX):
 *   publishWater() sends to vanmonitor/<mac6>/tank/water, QoS 0, not retained:
 *     {"Level":62.4,"Remaining":0.125,"Capacity":0.200}
 *   Level is %, Remaining and Capacity are m³ (the virtual tank's own units
 *   and path names, so the flow passes the payload straight through).
 *   Sent immediately after each (re)connect, every 10 s, and early (at most
 *   once per second) when the level moves by 1 % or more.
 *   Disabled when NVS "venus"/"tank_pub" is 0 (default 1).
 * Level publish (van pitch / roll):
 *   publishLevel() sends to vanmonitor/<mac6>/level, QoS 0, not retained:
 *     {"pitch":1.2,"roll":-0.4}
 *   Degrees; pitch + = nose up, roll + = right side down.  Sent after each
 *   (re)connect, every 30 s, and early (at most once per second) when either
 *   value moves by 0.1° or more.  Enabled/disabled live from the web UI
 *   (NVS "level"/"level_pub", default on); nothing is sent until the
 *   mounting ("front") has been set, or while a two-point tilt calibration
 *   is in progress.
 *
 *   vanmonitor/<mac6>/status carries "online" (retained, on connect) and
 *   "offline" (retained last will, sent by the broker if the board drops).
 *
 * Threading:
 *   The esp_mqtt_client event handler runs on the MQTT internal task.
 *   Atomic booleans guard the connection flags.  The five latest* float members
 *   are written only from the MQTT task and read only from the main-loop task
 *   via fillBattery().  On Xtensa LX7, 32-bit aligned float accesses are
 *   single-instruction atomic at the hardware level, making torn reads
 *   impossible in practice.  These are slow-changing display values; a stale
 *   read for one 50 ms tick is harmless.
 *
 * Usage (ApplicationContext):
 *   start()           — call once after fw_.start() (NVS and WiFi stack ready).
 *   loop(tick)        — call every 50 ms from ApplicationContext::loop().
 *   fillBattery(out)  — call every loop tick to copy latest values into AppState.
 *   isConnected() / portalId() — read from pushSystemData_().
 */
class VenusMqttClient {
public:
    static constexpr const char* TAG = "VenusMqttClient";

    VenusMqttClient() = default;
    ~VenusMqttClient();

    /**
     * Read NVS config, build the broker URI, and start esp_mqtt_client.
     * No-op (silent) if broker_ip has never been configured.
     * Safe to call before WiFi is associated — the client retries automatically.
     */
    void start();

    /**
     * Keepalive pump — call every 50 ms from the main loop.
     * Sends R/<portal_id>/keepalive immediately after each (re)connect and
     * then at ~55 s intervals.  No-op if not connected or portal_id is empty.
     */
    void loop(uint32_t tick);

    /**
     * Copy the latest received battery values into out.
     * Safe to call every loop tick — returns zeroes until data arrives.
     * loadW is not yet subscribed; always set to 0.
     */
    void fillBattery(display::BatteryData& out) const;

    /**
     * Publish the water level for the Venus OS virtual tank — call every
     * loop tick after the sensor has been polled.  Rate-limits itself (see
     * class comment).  No-op when disconnected, disabled, or when
     * @p hasReading is false (sensor not yet sampled).
     */
    void publishWater(const display::WaterData& water, uint32_t tankLitres,
                      bool hasReading, uint32_t tick);

    /**
     * Publish van pitch / roll — call every loop tick.  Rate-limits itself
     * (see class comment).  No-op when disconnected, when @p enabled is
     * false, or when @p valid is false.
     */
    void publishLevel(bool valid, float pitch, float roll, bool enabled,
                      uint32_t tick);

    /** True when the MQTT connection to the broker is established. */
    bool isConnected() const { return connected_.load(); }

    /**
     * The portal ID read from NVS at start() time.
     * Returns an empty string if portal_id was not configured.
     * Lifetime: valid for the lifetime of this object.
     */
    const char* brokerIp() const { return brokerIp_; }
    const char* portalId() const { return portalId_; }

private:
    static constexpr const char* NVS_NS         = "venus";
    static constexpr uint32_t    KEEPALIVE_TICKS = 1100;  // ~55 s at 50 ms/tick
    static constexpr uint32_t    WATER_PERIOD_TICKS  = 200;  // 10 s at 50 ms/tick
    static constexpr uint32_t    WATER_MIN_GAP_TICKS = 20;   // 1 s between early sends
    static constexpr float       WATER_DELTA_PCT     = 1.0f; // early send threshold
    static constexpr uint32_t    LEVEL_PERIOD_TICKS  = 600;  // 30 s at 50 ms/tick
    static constexpr uint32_t    LEVEL_MIN_GAP_TICKS = 20;   // 1 s between early sends
    static constexpr float       LEVEL_DELTA_DEG     = 0.1f; // early send threshold

    static void  mqttEventHandler(void* args, esp_event_base_t base,
                                  int32_t eventId, void* eventData);
    void         onEvent(esp_mqtt_event_handle_t event);

    /** Extract the numeric "value" field from a Venus OS JSON payload.
     *  Returns false for null payloads or parse failures. */
    static bool  parseVenusValue(const char* data, int dlen, float& out);

    // ── MQTT client ───────────────────────────────────────────────────────
    esp_mqtt_client_handle_t client_        {nullptr};
    std::atomic<bool>        connected_     {false};
    std::atomic<bool>        justConnected_ {false};
    std::atomic<bool>        waterDue_      {false};  // send water at once after (re)connect
    std::atomic<bool>        levelDue_      {false};  // send level at once after (re)connect

    // ── NVS-persisted config (populated in start()) ───────────────────────
    char     brokerIp_   [64] = {};
    char     portalId_   [32] = {};
    uint16_t solarInst1_      = 288;
    uint16_t solarInst2_      = 0;    // 0 = not configured; second charger optional
    uint8_t  tankPub_         = 1;    // 0 = don't publish water level

    // ── Pre-computed topic strings (populated in start()) ─────────────────
    // Max length: "N/" (2) + portal_id (31) + "/solarcharger/" (14) + inst (5) +
    //             "/Yield/Power" (12) + NUL = 65 → use 68 for alignment
    char keepaliveTopic_   [48] = {};  // R/<portal_id>/keepalive
    char topicSoc_         [64] = {};  // N/<portal_id>/system/0/Dc/Battery/Soc
    char topicVoltage_     [64] = {};  // N/<portal_id>/system/0/Dc/Battery/Voltage
    char topicCurrent_     [64] = {};  // N/<portal_id>/system/0/Dc/Battery/Current
    char topicSolarW1_     [68] = {};  // N/<portal_id>/solarcharger/<solarInst1_>/Yield/Power
    char topicSolarYield1_ [80] = {};  // N/<portal_id>/solarcharger/<solarInst1_>/History/Daily/0/Yield
    char topicSolarW2_     [68] = {};  // N/<portal_id>/solarcharger/<solarInst2_>/Yield/Power
    char topicSolarYield2_ [80] = {};  // N/<portal_id>/solarcharger/<solarInst2_>/History/Daily/0/Yield
    char topicWater_       [40] = {};  // vanmonitor/<mac6>/tank/water
    char topicLevel_       [40] = {};  // vanmonitor/<mac6>/level
    char topicStatus_      [40] = {};  // vanmonitor/<mac6>/status

    // ── Latest received values (written by MQTT task, read by main loop) ──
    float latestSoc_           {0.0f};
    float latestVoltage_       {0.0f};
    float latestCurrent_       {0.0f};
    float latestSolarW1_       {0.0f};
    float latestSolarYieldKwh1_{0.0f};
    float latestSolarW2_       {0.0f};  // zero when inst2 not configured
    float latestSolarYieldKwh2_{0.0f};
    uint32_t lastKeepaliveTick_ {0};
    uint32_t lastWaterTick_     {0};
    float    lastWaterPct_      {-100.0f};
    uint32_t lastLevelTick_     {0};
    float    lastPitch_         {-1000.0f};
    float    lastRoll_          {-1000.0f};
    bool     started_           {false};
};

} // namespace app

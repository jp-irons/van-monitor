#pragma once

#include "common/Result.hpp"
#include "http/HttpHandler.hpp"
#include "http/HttpRequest.hpp"
#include "http/HttpResponse.hpp"

#include <atomic>
#include <cstdint>
#include <string_view>

namespace app {

/**
 * LevelConfigHandler — van-levelling mounting setting, plus the maths that
 * turns the board's screen-relative tilt into van pitch and roll.
 *
 * Handles GET and POST /app/api/level/config:
 *   {"front":1,"level_pub":true}
 *
 *   front — which way the level dot on the board's screen moves when the
 *           front of the van goes up:
 *             0 = not set (pitch/roll not computed, nothing published)
 *             1 = dot moves right    2 = dot moves left
 *             3 = dot moves down     4 = dot moves up
 *   level_pub — publish pitch/roll to vanmonitor/<mac6>/level (default true).
 *
 * Persisted to NVS namespace "level" (keys "front", "level_pub").  Unlike
 * the Venus config, changes take effect immediately: the values live in
 * atomics that the main loop reads every tick.
 *
 * Sign convention: pitch > 0 = nose up, roll > 0 = right side down.
 *
 * How roll is derived:
 *   ImuSensor reports tiltX (dot left/right) and tiltY (dot up/down) for
 *   whichever two sensor axes are horizontal, plus which axis is vertical
 *   and whether it points up.  The front choice fixes the van's forward
 *   direction F in sensor axes; with up U known, right = F × U, so the roll
 *   axis and its sign follow without a second setting.
 */
class LevelConfigHandler : public http::HttpHandler {
public:
    static constexpr const char* TAG = "LevelConfigHandler";

    static constexpr uint8_t FRONT_NOT_SET   = 0;
    static constexpr uint8_t FRONT_MAX       = 4;
    static constexpr uint8_t LEVEL_PUB_DEFAULT = 1;

    LevelConfigHandler() = default;
    ~LevelConfigHandler() = default;

    /** Load the saved setting from NVS — call once NVS is initialised. */
    void load();

    common::Result handle(http::HttpRequest& req, http::HttpResponse& res) override;

    uint8_t front()     const { return front_.load(); }
    bool    publishOn() const { return levelPub_.load() != 0; }

    /**
     * Convert calibrated screen-relative tilt to van pitch / roll (degrees).
     * @param mode    ImuSensor::lastMode() — 0/1/2 = X/Y/Z axis vertical
     * @param upSign  ImuSensor::upSign()   — +1 if that axis points up
     * @param front   1..4 as above
     * Returns false (outputs untouched) when front is not set or invalid.
     */
    static bool toVehicle(int mode, int upSign, float tiltX, float tiltY,
                          uint8_t front, float& pitch, float& roll);

private:
    static constexpr const char* NVS_NS = "level";

    common::Result handleGet(http::HttpResponse& res);
    common::Result handlePost(http::HttpRequest& req, http::HttpResponse& res);

    static bool extractUint(std::string_view body, const char* key, unsigned& out);
    static bool extractBool(std::string_view body, const char* key, bool& out);

    std::atomic<uint8_t> front_    {FRONT_NOT_SET};
    std::atomic<uint8_t> levelPub_ {LEVEL_PUB_DEFAULT};
};

} // namespace app

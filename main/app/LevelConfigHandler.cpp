#include "LevelConfigHandler.hpp"

#include "logger/Logger.hpp"

#include "nvs.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static logger::Logger log{app::LevelConfigHandler::TAG};

namespace app {

// ── Sensor-frame geometry ─────────────────────────────────────────────────────
//
// For each ImuSensor dominant-axis mode, the sensor direction whose "raised"
// component tiltX / tiltY measures, and the vertical axis.  Must match
// dominantMode() in ImuSensor.cpp:
//   mode 0 (X vertical): tiltX ~ +y   tiltY ~ -z
//   mode 1 (Y vertical): tiltX ~ +z   tiltY ~ -x
//   mode 2 (Z vertical): tiltX ~ +y   tiltY ~ -x

namespace {

struct Vec { int x, y, z; };

constexpr Vec kEX[3]   = { {0, 1, 0}, {0, 0, 1}, {0, 1, 0} };
constexpr Vec kEY[3]   = { {0, 0,-1}, {-1,0, 0}, {-1,0, 0} };
constexpr Vec kAxis[3] = { {1, 0, 0}, {0, 1, 0}, {0, 0, 1} };

constexpr Vec scale(Vec v, int s) { return {v.x * s, v.y * s, v.z * s}; }
constexpr int dot(Vec a, Vec b)   { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec cross(Vec a, Vec b) {
    return { a.y * b.z - a.z * b.y,
             a.z * b.x - a.x * b.z,
             a.x * b.y - a.y * b.x };
}

} // namespace

bool LevelConfigHandler::toVehicle(int mode, int upSign, float tiltX, float tiltY,
                                   uint8_t front, float& pitch, float& roll) {
    if (mode < 0 || mode > 2) return false;
    if (front == FRONT_NOT_SET || front > FRONT_MAX) return false;

    const Vec eX = kEX[mode];
    const Vec eY = kEY[mode];
    const Vec up = scale(kAxis[mode], upSign >= 0 ? 1 : -1);

    // Dot right = tiltX up, dot down = tiltY up (DashboardScreen draws the
    // dot at +tiltX, +tiltY in screen pixels).
    Vec F;
    switch (front) {
        case 1:  F = eX;            break;   // dot moves right
        case 2:  F = scale(eX, -1); break;   // dot moves left
        case 3:  F = eY;            break;   // dot moves down
        default: F = scale(eY, -1); break;   // dot moves up
    }

    // Nose up raises F.
    pitch = dot(F, eX) * tiltX + dot(F, eY) * tiltY;

    // Right side down lowers R = F × up.
    const Vec R = cross(F, up);
    roll = -(dot(R, eX) * tiltX + dot(R, eY) * tiltY);
    return true;
}

// ── NVS ───────────────────────────────────────────────────────────────────────

void LevelConfigHandler::load() {
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        log.info("no level config in NVS — front not set");
        return;
    }
    uint8_t f = FRONT_NOT_SET, p = LEVEL_PUB_DEFAULT;
    nvs_get_u8(h, "front",     &f);
    nvs_get_u8(h, "level_pub", &p);
    nvs_close(h);

    front_    = (f <= FRONT_MAX) ? f : FRONT_NOT_SET;
    levelPub_ = p ? 1 : 0;
    log.info("level config: front=%u level_pub=%u", front_.load(), levelPub_.load());
}

// ── HTTP ──────────────────────────────────────────────────────────────────────

common::Result LevelConfigHandler::handle(http::HttpRequest& req,
                                          http::HttpResponse& res) {
    if (req.method() == http::HttpMethod::Get)
        return handleGet(res);
    if (req.method() == http::HttpMethod::Post)
        return handlePost(req, res);
    return res.sendJsonError(405, "Method not allowed");
}

common::Result LevelConfigHandler::handleGet(http::HttpResponse& res) {
    char json[64];
    snprintf(json, sizeof(json), "{\"front\":%u,\"level_pub\":%s}",
             front_.load(), levelPub_.load() ? "true" : "false");
    return res.sendJson(json);
}

common::Result LevelConfigHandler::handlePost(http::HttpRequest& req,
                                              http::HttpResponse& res) {
    char bodyBuf[128] = {};
    std::string_view body = req.body();

    if (body.empty() && req.contentLength() > 0) {
        size_t toRead = std::min(req.contentLength(), sizeof(bodyBuf) - 1);
        int n = req.receiveChunk(bodyBuf, toRead);
        if (n <= 0) {
            log.warn("failed to read body (n=%d)", n);
            return res.sendJsonError(400, "Failed to read body");
        }
        body = std::string_view(bodyBuf, (size_t)n);
    }

    unsigned front  = front_.load();
    bool     pubOn  = levelPub_.load() != 0;
    extractUint(body, "front",     front);
    extractBool(body, "level_pub", pubOn);

    if (front > FRONT_MAX)
        return res.sendJsonError(400, "front must be 0-4");

    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK)
        return res.sendJsonError(500, "NVS open failed");

    esp_err_t err = nvs_set_u8(h, "front", static_cast<uint8_t>(front));
    if (err == ESP_OK) err = nvs_set_u8(h, "level_pub", pubOn ? 1 : 0);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);

    if (err != ESP_OK) {
        log.warn("NVS write failed: %s", esp_err_to_name(err));
        return res.sendJsonError(500, "NVS write failed");
    }

    front_    = static_cast<uint8_t>(front);
    levelPub_ = pubOn ? 1 : 0;
    log.info("saved: front=%u level_pub=%d", front, (int)pubOn);
    return res.sendJson("{\"ok\":true}");
}

// ── JSON helpers ──────────────────────────────────────────────────────────────

bool LevelConfigHandler::extractUint(std::string_view body, const char* key,
                                     unsigned& out) {
    char needle[32];
    snprintf(needle, sizeof(needle), "\"%s\":", key);
    auto pos = body.find(needle);
    if (pos == std::string_view::npos) return false;
    pos += strlen(needle);
    while (pos < body.size() && body[pos] == ' ') ++pos;

    unsigned v = 0;
    size_t   n = 0;
    while (pos < body.size() && body[pos] >= '0' && body[pos] <= '9' && n < 5) {
        v = v * 10 + (body[pos++] - '0');
        ++n;
    }
    if (n == 0) return false;
    out = v;
    return true;
}

bool LevelConfigHandler::extractBool(std::string_view body, const char* key,
                                     bool& out) {
    char needle[32];
    snprintf(needle, sizeof(needle), "\"%s\":", key);
    auto pos = body.find(needle);
    if (pos == std::string_view::npos) return false;
    pos += strlen(needle);
    while (pos < body.size() && body[pos] == ' ') ++pos;

    std::string_view rest = body.substr(pos);
    if (rest.substr(0, 4) == "true")  { out = true;  return true; }
    if (rest.substr(0, 5) == "false") { out = false; return true; }
    return false;
}

} // namespace app

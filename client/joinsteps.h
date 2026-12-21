// joinsteps.h: the join screen's steps and the server's banner on it, without the game.
//
// The join screen (ui_kit.h, joinScreen) shows where a join is in four steps: CONNECT (the handshake and a slot), CHECKS
// (what the server's scripts ask while the player waits: a queue, a whitelist, a Discord pass), RESOURCES (download and
// start) and WORLD (the map and the character). A refusal marks the step it came at.
//
// Over them goes the server's banner, the picture its owner set with load_server_banner (docs/HOSTING.md) and that the
// server lists show: ui.h asks the server's info.json (TCP, the same port number) whether it has one ("bannerVersion"),
// then /banner.png, and checks it here with the server's own rules (server/src/http.rs, check_banner) before the
// game is given it. joinsteps_test.cpp checks this part.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace joinsteps {

enum State { TODO, NOW, DONE, FAILED };
constexpr int kSteps = 4;

inline const char* name(int step) {
    static const char* const names[kSteps] = {"CONNECT", "CHECKS", "RESOURCES", "WORLD"};
    return step >= 0 && step < kSteps ? names[step] : "";
}

// The step of a join screen phase (JoinScreenView::phase: 0 connecting, 1 the server's checks, 2 downloading, 3 starting,
// 4 spawning); -1 for anything else (5, refused).
inline int stepOf(int phase) {
    switch (phase) {
        case 0: return 0;
        case 1: return 1;
        case 2:
        case 3: return 2;
        case 4: return 3;
        default: return -1;
    }
}

// Each step's state. `phase` 5 is a refusal: `before`, the phase it came after, is FAILED (the first step when it is
// not known).
inline std::array<State, kSteps> states(int phase, int before = -1) {
    std::array<State, kSteps> s{};
    const bool refused = phase == 5;
    int at = refused ? stepOf(before) : stepOf(phase);
    if (at < 0) at = 0;
    for (int i = 0; i < kSteps; ++i) s[i] = i < at ? DONE : (i == at ? (refused ? FAILED : NOW) : TODO);
    return s;
}

// ---- the banner ------------------------------------------------------------------------------------------------
// The same limits as server/src/http.rs (BANNER_MAX_BYTES, BANNER_WIDTH, BANNER_HEIGHT).
constexpr size_t kBannerMaxBytes = 512 * 1024;
constexpr uint32_t kBannerMinW = 480, kBannerMaxW = 1920, kBannerMinH = 120, kBannerMaxH = 600;

// A PNG's width and height, from its signature and first chunk.
inline bool pngSize(const std::string& png, uint32_t& w, uint32_t& h) {
    static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if (png.size() < 24) return false;
    for (int i = 0; i < 8; ++i)
        if (static_cast<unsigned char>(png[i]) != sig[i]) return false;
    if (png.compare(12, 4, "IHDR") != 0) return false;
    auto side = [&](size_t at) {
        uint32_t v = 0;
        for (size_t i = 0; i < 4; ++i) v = v << 8 | static_cast<unsigned char>(png[at + i]);
        return v;
    };
    w = side(16);
    h = side(20);
    return true;
}

// Whether these bytes are a banner the server could have taken: a PNG of at most kBannerMaxBytes, 480 to 1920 pixels
// wide, 120 to 600 high, and at least twice as wide as high. `w` and `h`: its size.
inline bool bannerOk(const std::string& png, uint32_t& w, uint32_t& h) {
    if (png.size() > kBannerMaxBytes || !pngSize(png, w, h)) return false;
    return w >= kBannerMinW && w <= kBannerMaxW && h >= kBannerMinH && h <= kBannerMaxH && w >= 2 * h;
}

// info.json's "bannerVersion" (the start of the picture's SHA-256 in hex), or "" when the server has no banner. Only
// hex digits, at most 16: it names the file the picture is saved in.
inline std::string bannerVersion(const std::string& json) {
    const std::string key = "\"bannerVersion\":\"";
    size_t at = json.find(key);
    if (at == std::string::npos) return "";
    std::string v;
    for (at += key.size(); at < json.size() && json[at] != '"'; ++at) {
        char c = json[at];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')) || v.size() >= 16) return "";
        v += c;
    }
    return at < json.size() ? v : "";
}

// The body of an HTTP/1.x answer with status 200 ("" and false for any other).
inline bool httpBody(const std::string& response, std::string& body) {
    if (response.compare(0, 5, "HTTP/") != 0) return false;
    size_t sp = response.find(' ');
    if (sp == std::string::npos || response.compare(sp + 1, 3, "200") != 0) return false;
    size_t end = response.find("\r\n\r\n");
    if (end == std::string::npos) return false;
    body = response.substr(end + 4);
    return true;
}

// The banner's height on the join screen for a panel `width` wide: the whole width, but no higher than `most`; a
// higher one is drawn narrower, centred (`drawnW`).
inline float bannerHeight(float width, uint32_t w, uint32_t h, float most, float& drawnW) {
    drawnW = 0;
    if (!w || !h || width <= 0) return 0;
    float bh = width * static_cast<float>(h) / static_cast<float>(w);
    drawnW = width;
    if (bh > most) {
        drawnW = most * static_cast<float>(w) / static_cast<float>(h);
        bh = most;
    }
    return bh;
}

}  // namespace joinsteps

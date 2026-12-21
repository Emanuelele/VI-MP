// joinsteps_test: the join screen's steps and the banner checks (joinsteps.h), without the game.
#include "joinsteps.h"

#include <cmath>
#include <cstdio>

static int g_fail = 0;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++g_fail;                                               \
        }                                                           \
    } while (0)

using namespace joinsteps;

static std::string png(uint32_t w, uint32_t h, size_t extra = 0) {
    std::string s("\x89PNG\r\n\x1a\n", 8);
    s += std::string("\0\0\0\x0d", 4);
    s += "IHDR";
    for (uint32_t v : {w, h})
        for (int i = 3; i >= 0; --i) s += static_cast<char>((v >> (8 * i)) & 0xFF);
    s += std::string(5 + extra, '\0');
    return s;
}

int main() {
    // Steps: each phase has its step; the ones before are done.
    CHECK(stepOf(0) == 0 && stepOf(1) == 1 && stepOf(2) == 2 && stepOf(3) == 2 && stepOf(4) == 3 && stepOf(5) == -1);
    auto s = states(0);
    CHECK(s[0] == NOW && s[1] == TODO && s[3] == TODO);
    s = states(3);
    CHECK(s[0] == DONE && s[1] == DONE && s[2] == NOW && s[3] == TODO);
    s = states(4);
    CHECK(s[2] == DONE && s[3] == NOW);
    // A refusal marks the step it came at: a whitelist (the server's checks), or the door when that is not known.
    s = states(5, 1);
    CHECK(s[0] == DONE && s[1] == FAILED && s[2] == TODO);
    s = states(5);
    CHECK(s[0] == FAILED && s[1] == TODO);
    CHECK(std::string(name(2)) == "RESOURCES" && std::string(name(9)).empty());

    // The banner: the server's rules.
    uint32_t w = 0, h = 0;
    CHECK(bannerOk(png(1280, 400), w, h) && w == 1280 && h == 400);
    CHECK(bannerOk(png(480, 120), w, h));
    CHECK(bannerOk(png(1200, 600), w, h));   // exactly twice as wide
    CHECK(!bannerOk(png(1000, 600), w, h));  // less than twice as wide
    CHECK(!bannerOk(png(400, 120), w, h));   // too narrow
    CHECK(!bannerOk(png(1920, 100), w, h));  // too low
    CHECK(!bannerOk(png(2048, 600), w, h));  // too wide
    CHECK(!bannerOk(png(1280, 400, kBannerMaxBytes), w, h));  // too big
    std::string jpeg = png(1280, 400);
    jpeg[1] = 'X';
    CHECK(!bannerOk(jpeg, w, h));
    CHECK(!bannerOk("short", w, h));

    // info.json.
    CHECK(bannerVersion(R"({"hostname":"x","bannerVersion":"0a1b2c3d4e5f","iconVersion":"ff"})") == "0a1b2c3d4e5f");
    CHECK(bannerVersion(R"({"hostname":"x"})").empty());
    CHECK(bannerVersion(R"({"bannerVersion":"../../x"})").empty());  // not a file name of ours
    CHECK(bannerVersion(R"({"bannerVersion":"0123456789abcdef0"})").empty());
    CHECK(bannerVersion(R"({"bannerVersion":"abc)").empty());  // cut off

    // HTTP answers.
    std::string body;
    CHECK(httpBody("HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nhi", body) && body == "hi");
    CHECK(!httpBody("HTTP/1.1 404 Not Found\r\n\r\nno", body));
    CHECK(!httpBody("HTTP/1.1 200 OK\r\nContent-Length: 2", body));  // no end of the headers
    CHECK(!httpBody("hello", body));

    // Its height on the panel: the whole width, or narrower when it would be too high.
    float dw = 0;
    CHECK(std::fabs(bannerHeight(780, 1280, 400, 260, dw) - 243.75f) < 0.01f && dw == 780);
    CHECK(bannerHeight(780, 1200, 600, 260, dw) == 260 && std::fabs(dw - 520) < 0.01f);
    CHECK(bannerHeight(780, 0, 0, 260, dw) == 0 && dw == 0);

    std::printf(g_fail ? "joinsteps_test: %d failed\n" : "joinsteps_test: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}

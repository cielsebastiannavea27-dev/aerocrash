#pragma once
#include <string>
#include <vector>
#include <stb_easy_font.h>
#include "renderer.hpp"

namespace ac {
// 2D overlay in pixel coordinates (origin top-left).
struct UI {
    std::vector<Vertex> v;
    float w = 1, h = 1, mx = 0, my = 0;
    bool click = false;
    void quad(const glm::vec2 (&p)[4], glm::vec3 c, float a) {
        for (int i : {0, 1, 2, 0, 2, 3})
            v.push_back({{p[i].x / w * 2 - 1, 1 - p[i].y / h * 2, 0}, c, {a, 0}});
    }
    void box(float x, float y, float bw, float bh, glm::vec3 c, float a) {
        quad({{x, y}, {x + bw, y}, {x + bw, y + bh}, {x, y + bh}}, c, a);
    }
    void text(float x, float y, const std::string& s, float size = 2, glm::vec3 c = glm::vec3(1)) {
        if (fontReady) { // smooth TrueType with a soft drop shadow
            const float k = size * 10.5f / 42.f;
            for (int pass = 0; pass < 2; ++pass) {
                float px = 0, py = 0;
                const float off = pass ? 0.f : 1.5f;
                const glm::vec3 col = pass ? c : glm::vec3(0);
                for (const char ch : s) {
                    if (ch == '\n') { px = 0; py += 12 * size / k; continue; }
                    if (ch < 32 || ch > 126) continue;
                    stbtt_aligned_quad q;
                    stbtt_GetBakedQuad(fontChars, 1024, 1024, ch - 32, &px, &py, &q, 1);
                    const float xs[4]{q.x0, q.x1, q.x1, q.x0}, ys[4]{q.y0, q.y0, q.y1, q.y1};
                    const float us[4]{q.s0, q.s1, q.s1, q.s0}, ts[4]{q.t0, q.t0, q.t1, q.t1};
                    for (int i : {0, 1, 2, 0, 2, 3})
                        v.push_back({{(x + off + xs[i] * k) / w * 2 - 1, 1 - (y + off + size * 7.5f + ys[i] * k) / h * 2, 0}, col, {us[i], ts[i] + 2}});
                }
            }
            return;
        }
        static char buf[60000];
        std::string copy = s;
        const int n = stb_easy_font_print(0, 0, copy.data(), nullptr, buf, sizeof buf);
        for (int q = 0; q < n; ++q) {
            glm::vec2 p[4];
            for (int i = 0; i < 4; ++i) {
                const float* f = reinterpret_cast<const float*>(buf + (q * 4 + i) * 16);
                p[i] = {x + f[0] * size, y + f[1] * size};
            }
            quad(p, c, 1);
        }
    }
    void tri(glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec3 col, float alpha = 1) { quad({a, b, c, c}, col, alpha); }
    void line(float x0, float y0, float x1, float y1, float t, glm::vec3 c) {
        const glm::vec2 a(x0, y0), b(x1, y1), d = b - a;
        const glm::vec2 n = glm::vec2(-d.y, d.x) * (t * .5f / std::max(glm::length(d), .001f));
        quad({a + n, b + n, b - n, a - n}, c, 1);
    }
    void disc(float cx, float cy, float r, glm::vec3 c, float a = 1) {
        for (int i = 0; i < 28; ++i) {
            const float p = i * .2244f, q = p + .2244f;
            tri({cx, cy}, {cx + r * std::cos(p), cy + r * std::sin(p)}, {cx + r * std::cos(q), cy + r * std::sin(q)}, c, a);
        }
    }
    // round cockpit dial: 270 degree sweep, needle and digital readout
    void dial(float cx, float cy, const char* title, double value, double lo, double hi, const std::string& read, double warn = 1e18) {
        disc(cx, cy, 50, {.45f, .48f, .52f});
        disc(cx, cy, 47, {.015f, .02f, .03f});
        for (int i = 0; i <= 10; ++i) {
            const float a = 2.356f + 4.712f * i / 10;
            const bool red = lo + (hi - lo) * i / 10 >= warn;
            line(cx + 37 * std::cos(a), cy + 37 * std::sin(a), cx + 45 * std::cos(a), cy + 45 * std::sin(a), i % 5 ? 1.5f : 3.f,
                 red ? glm::vec3(1, .25f, .2f) : glm::vec3(.9f));
        }
        const float a = 2.356f + 4.712f * float(std::clamp((value - lo) / (hi - lo), 0.0, 1.0));
        text(cx - 17, cy - 23, title, 1.2f, {.16f, .92f, .55f});
        line(cx, cy, cx + 40 * std::cos(a), cy + 40 * std::sin(a), 3, {.96f, .2f, .26f});
        disc(cx, cy, 5, {.7f, .72f, .75f});
        text(cx - 17, cy + 18, read, 1.6f);
    }
    void icon(const std::string& label, float x, float y) { // small symbol chosen from the button's words
        const glm::vec3 c(1, .76f, .25f);
        auto has = [&](const char* w) { return label.find(w) != std::string::npos; };
        if (has("FLY")) { tri({x + 18, y + 9}, {x, y + 2}, {x + 4, y + 9}, c); tri({x + 18, y + 9}, {x + 4, y + 9}, {x, y + 16}, c); }
        else if (has("MAYDAY") || has("detaches")) { tri({x + 9, y}, {x + 19, y + 17}, {x - 1, y + 17}, c); box(x + 8, y + 6, 2, 6, {0, 0, 0}, 1); box(x + 8, y + 13, 2, 2, {0, 0, 0}, 1); }
        else if (has("EVACUATE") || has("BOARD")) { for (int i = 0; i < 2; ++i) { disc(x + 4 + i * 10, y + 4, 3.5f, c); box(x + 1 + i * 10, y + 9, 7, 9, c, 1); } }
        else if (has("BUS") || has("STAIRS") || has("JETWAY") || has("PUSHBACK")) { box(x, y + 4, 19, 9, c, 1); disc(x + 4, y + 15, 3, c); disc(x + 15, y + 15, 3, c); }
        else if (has("ATC")) { for (int i = 0; i < 3; ++i) box(x + i * 7, y + 12 - i * 5, 4, 6 + i * 5, c, 1); }
        else if (has("REPLAY")) { tri({x + 2, y + 2}, {x + 17, y + 9}, {x + 2, y + 16}, c); }
        else if (has("REPORT") || has("FDR") || has("CVR")) { box(x + 2, y, 14, 18, c, 1); for (int i = 0; i < 4; ++i) box(x + 5, y + 4 + i * 3.5f, 8, 1.5f, {0, 0, 0}, 1); }
        else if (has("CLOSE") || has("EXIT")) { line(x + 2, y + 2, x + 16, y + 16, 3, c); line(x + 16, y + 2, x + 2, y + 16, 3, c); }
        else if (has("airport") || has("Island") || has("valley") || has("Desert")) { disc(x + 9, y + 6, 6, c); tri({x + 3, y + 8}, {x + 15, y + 8}, {x + 9, y + 18}, c); disc(x + 9, y + 6, 2.5f, {0, 0, 0}); }
    }
    bool button(float x, float y, float bw, const std::string& label, bool selected) {
        const bool over = mx >= x && mx <= x + bw && my >= y && my <= y + 34;
        box(x + 2, y + 3, bw, 34, {0, 0, 0}, .35f); // drop shadow
        const glm::vec3 base = selected ? glm::vec3(.02f, .42f, .72f) : over ? glm::vec3(.13f, .22f, .34f) : glm::vec3(.06f, .1f, .17f);
        box(x, y, bw, 34, base, .94f);
        box(x, y, bw, 15, base * 1.45f, .45f); // glass highlight
        box(x, y, 4, 34, selected || over ? glm::vec3(1, .68f, .1f) : glm::vec3(.2f, .55f, .8f), 1);
        if (over) box(x, y + 32, bw, 2, {.16f, .92f, .55f}, 1);
        const bool room = !label.empty() && label.size() * 11 + 48 < bw;
        if (room) icon(label, x + 12, y + 8);
        text(x + (room ? 38 : 13), y + 8, label, label.size() * 11 + 20 > bw ? 1.6f : 2.f);
        return over && click;
    }
};
}

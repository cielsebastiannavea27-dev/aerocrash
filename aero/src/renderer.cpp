#define STB_TRUETYPE_IMPLEMENTATION
#include <array>
#include <map>
#include <algorithm>
#include <fstream>
#include <iterator>
#include "renderer.hpp"
#include "shaders.hpp"
#include "terrain.hpp"
#include <GLFW/glfw3.h>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#ifdef _WIN32
#define AC_API __stdcall
#else
#define AC_API
#endif
#define GLFUNCS(X) \
    X(unsigned, CreateShader, (unsigned)) X(void, ShaderSource, (unsigned, int, const char* const*, const int*)) \
    X(void, CompileShader, (unsigned)) X(unsigned, CreateProgram, ()) X(void, AttachShader, (unsigned, unsigned)) \
    X(void, LinkProgram, (unsigned)) X(void, GetProgramiv, (unsigned, unsigned, int*)) X(void, UseProgram, (unsigned)) \
    X(int, GetUniformLocation, (unsigned, const char*)) X(void, UniformMatrix4fv, (int, int, unsigned char, const float*)) \
    X(void, Uniform1i, (int, int)) X(void, Uniform3f, (int, float, float, float)) X(void, GenVertexArrays, (int, unsigned*)) X(void, BindVertexArray, (unsigned)) \
    X(void, GenBuffers, (int, unsigned*)) X(void, BindBuffer, (unsigned, unsigned)) \
    X(void, BufferData, (unsigned, std::ptrdiff_t, const void*, unsigned)) X(void, EnableVertexAttribArray, (unsigned)) \
    X(void, VertexAttribPointer, (unsigned, int, unsigned, unsigned char, int, const void*)) X(void, GenerateMipmap, (unsigned)) \
    X(void, GenFramebuffers, (int, unsigned*)) X(void, BindFramebuffer, (unsigned, unsigned)) \
    X(void, FramebufferTexture2D, (unsigned, unsigned, unsigned, unsigned, int)) X(void, ActiveTexture, (unsigned))
#define DECL(r, n, a) static r (AC_API* p##n) a;
GLFUNCS(DECL)

namespace ac {
namespace {
using Ring = std::vector<V3>;
struct Tri { V3 p; glm::vec2 uv; };
const glm::vec4 WING(0, .5f, .5f, .5f), BLUE(.5f, .5f, .25f, .25f), WHITE(.5f, .75f, .25f, .25f),
    METAL(.75f, .5f, .25f, .25f), DARK(.75f, .75f, .25f, .25f), BODY(0, 0, 1, .5f);

// Stitch rings into a surface; r = atlas rectangle (u, v, width, height).
void loft(std::vector<Tri>& out, const std::vector<Ring>& rings, glm::vec4 r) {
    for (size_t i = 0; i + 1 < rings.size(); ++i) {
        const size_t n = rings[i].size();
        for (size_t j = 0; j < n; ++j) {
            auto at = [&](size_t a, size_t b) {
                const glm::vec2 t(float(a) / (rings.size() - 1), float(b) / n);
                return Tri{rings[a][b % n], glm::vec2(r.x, r.y) + glm::vec2(r.z, r.w) * (t * .98f + .01f)};
            };
            for (const Tri& t : {at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j), at(i + 1, j + 1), at(i, j + 1)})
                out.push_back(t);
        }
    }
}
// Circle around the x axis (axis 0) or z axis (axis 2), starting at the top.
Ring circle(V3 c, double r, int axis = 0, int n = 24) {
    Ring out;
    for (int i = 0; i < n; ++i) {
        const double a = 2 * PI * i / n, s = r * std::sin(a), y = r * std::cos(a);
        out.push_back(c + (axis == 0 ? V3(0, y, s) : V3(s, y, 0)));
    }
    return out;
}
// Tapered airfoil surface from root to tip; thick = thickness direction.
void foil(std::vector<Tri>& out, V3 root, V3 tip, double c0, double c1, V3 thick, glm::vec4 r) {
    std::vector<Ring> rings;
    for (int i = 0; i <= 14; ++i) {
        const double t = i / 14.0, c = glm::mix(c0, c1, t);
        const V3 m = glm::mix(root, tip, t);
        Ring ring;
        for (int j = 0; j < 20; ++j) {
            const double a = 2 * PI * j / 20, x = 0.5 * std::cos(a);
            ring.push_back(m + V3(c * x, 0, 0) + thick * (c * 0.06 * std::sin(a) * (0.8 + x)));
        }
        rings.push_back(ring);
    }
    loft(out, rings, r);
}

unsigned makeTexture(int size, const auto& colour) {
    std::vector<unsigned char> px;
    px.reserve(size * size * 3);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            const float noise = (((x * 73856093u) ^ (y * 19349663u)) % 17) / 255.0f;
            const glm::vec3 c = glm::clamp(colour(x, y) + noise - 0.03f, 0.0f, 1.0f);
            for (int k = 0; k < 3; ++k) px.push_back(static_cast<unsigned char>(c[k] * 255));
        }
    unsigned id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, size, size, 0, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    pGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    return id;
}

// Atlas: top half fuselage (u nose->tail, v around from top), bottom half parts.
glm::vec3 livery(int x, int y) {
    const float u = x / 1024.0f, v = y / 1024.0f;
    const glm::vec3 white(.93f, .94f, .95f), blue(.04f, .16f, .42f), glass(.06f, .09f, .13f);
    if (v < .5f) {
        const float f = v * 2;
        if (u > .045f && u < .095f && (f < .17f || f > .83f) && std::abs(f - .5f) < .497f && x % 17 > 1) return glass;
        const bool row = std::abs(f - .23f) < .014f || std::abs(f - .77f) < .014f;
        if (row && u > .17f && u < .82f && x % 13 > 6) return glass;
        if ((std::abs(u - .13f) < .013f || std::abs(u - .84f) < .013f) && std::abs(std::abs(f - .5f) - .27f) < .06f &&
            (std::abs(std::abs(u - (u < .5f ? .13f : .84f)) - .011f) < .002f))
            return glm::vec3(.45f);
        if (std::abs(f - .5f) < .15f) return blue;
        if (std::abs(f - .5f) < .17f) return glm::vec3(.75f, .08f, .1f);
        return (x % 64 == 0 || y % 64 == 0) ? white * .86f : white;
    }
    if (u < .5f) return (x % 96 < 2 || y % 48 < 2) ? glm::vec3(.5f) : glm::vec3(.68f, .7f, .73f);
    if (u < .75f) return v < .75f ? blue : white;
    if (v < .75f) return (y % 40 < 2) ? glm::vec3(.55f) : glm::vec3(.76f, .77f, .79f);
    return glm::vec3(.07f);
}
}

bool Renderer::init() {
#define LOAD(r, n, a) p##n = reinterpret_cast<r (AC_API*) a>(glfwGetProcAddress("gl" #n)); if (!p##n) return false;
    GLFUNCS(LOAD)
    const char* vs = "#version 450 core\nlayout(location=0) in vec3 p;layout(location=1) in vec3 n;layout(location=2) in vec2 t;"
        "uniform mat4 m;uniform int flat2d;out vec3 P,N;out vec2 T;void main(){P=p;N=n;T=t;gl_Position=(flat2d==1||flat2d==4||flat2d==5)?vec4(p,1):m*vec4(p,1);}";
    const char* fs = FRAGMENT;
    prog = pCreateProgram();
    for (auto [type, src] : {std::pair{0x8B31u, vs}, std::pair{0x8B30u, fs}}) {
        const unsigned sh = pCreateShader(type);
        pShaderSource(sh, 1, &src, nullptr);
        pCompileShader(sh);
        pAttachShader(prog, sh);
    }
    pLinkProgram(prog);
    int ok = 0;
    pGetProgramiv(prog, 0x8B82, &ok);
    if (!ok) return false;
    pGenVertexArrays(1, &vao);
    pBindVertexArray(vao);
    pGenBuffers(1, &vbo);
    pBindBuffer(0x8892, vbo);
    const int sizes[3]{3, 3, 2};
    for (unsigned i = 0; i < 3; ++i) {
        pEnableVertexAttribArray(i);
        pVertexAttribPointer(i, sizes[i], GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<const void*>(i * sizeof(glm::vec3)));
    }
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    tex[0] = makeTexture(1024, livery);
    tex[1] = makeTexture(256, [](int x, int y) {
        return glm::vec3(.22f, .36f, .15f) * (1.0f + .12f * std::sin(x * .098f) * std::sin(y * .147f));
    });
    tex[3] = makeTexture(256, [](int x, int y) {
        const bool glass = x % 64 > 5 && x % 64 < 59 && y % 64 > 12 && y % 64 < 56;
        if (y % 64 < 5) return glm::vec3(.82f, .8f, .76f);
        if (glass && (x % 64 == 32 || x % 64 == 33 || y % 64 == 40)) return glm::vec3(.25f);
        if (glass && ((x / 64) * 7 + (y / 64) * 3) % 5 != 0) return glm::mix(glm::vec3(.08f, .14f, .24f), glm::vec3(.5f, .66f, .82f), ((x % 64) + (y % 64)) / 128.0f);
        if (!glass) return glm::vec3(.66f, .64f, .6f);
        return ((x / 64) * 7 + (y / 64) * 3) % 5 == 0 ? glm::vec3(.95f, .8f, .5f) : glm::vec3(.16f, .24f, .34f);
    });
    { // RGBA: leaf clump on the left half, bark on the right
        std::vector<unsigned char> px(512 * 256 * 4, 0);
        auto put = [&](int x, int y, int cr, int cg, int cb) {
            unsigned char* q = &px[(y * 512 + x) * 4];
            q[0] = cr; q[1] = cg; q[2] = cb; q[3] = 255;
        };
        for (int y = 0; y < 256; ++y)
            for (int x = 0; x < 512; ++x) { // background colour avoids dark fringes
                unsigned char* q = &px[(y * 512 + x) * 4];
                q[0] = 60; q[1] = 90; q[2] = 35;
                if (x >= 256) { const int g = (x * 13 % 29) + (y * 7 % 11); put(x, y, 70 + g, 52 + g, 36 + g / 2); }
            }
        std::srand(7);
        for (int leaf = 0; leaf < 750; ++leaf) {
            const float a = std::rand() % 628 / 100.f, d = std::sqrt(std::rand() % 1000 / 1000.f) * 112;
            const float cx = 128 + d * std::cos(a), cy = 128 + d * std::sin(a), t = std::rand() % 628 / 100.f;
            const int tone = std::rand() % 60;
            for (int y = -11; y <= 11; ++y)
                for (int x = -11; x <= 11; ++x) {
                    const float u = x * std::cos(t) + y * std::sin(t), w = y * std::cos(t) - x * std::sin(t);
                    if (u * u / 100 + w * w / 20 < 1) put(int(cx) + x, int(cy) + y, 40 + tone, 75 + tone + (std::abs(w) < 1 ? 25 : 0), 22 + tone / 3);
                }
        }
        glGenTextures(1, &tex[4]);
        glBindTexture(GL_TEXTURE_2D, tex[4]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 512, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        pGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    }
    tex[2] = makeTexture(256, [](int x, int y) { return glm::vec3((x * 7 + y * 13) % 11 < 2 ? .2f : .24f); });

    return true;
}

bool Renderer::setModel(const Airframe& frame, const char* file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    auto u32 = [&] { std::uint32_t x = 0; in.read(reinterpret_cast<char*>(&x), 4); return x; };
    for (const Group& g : groups) glDeleteTextures(1, &g.texture);
    groups.clear();
    skin.clear();
    std::vector<Tri> m;
    for (std::uint32_t n = u32(); n > 0 && in; --n) {
        const auto w = u32(), h = u32(), count = u32();
        std::vector<char> pixels(size_t(w) * h * 3);
        in.read(pixels.data(), pixels.size());
        std::vector<float> d(size_t(count) * 5);
        in.read(reinterpret_cast<char*>(d.data()), d.size() * 4);
        unsigned id = 0;
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
        pGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        groups.push_back({id, m.size(), count});
        const size_t first = m.size();
        auto split = [&](auto&& self, Tri a, Tri b, Tri c, int depth) -> void {
            const double ab = glm::distance(a.p, b.p), bc = glm::distance(b.p, c.p), ca = glm::distance(c.p, a.p);
            if (depth == 0 || std::max({ab, bc, ca}) < 1.6 * frame.scale) {
                for (const Tri& t : {a, b, c}) m.push_back(t);
                return;
            }
            if (bc >= ab && bc >= ca) { const Tri t = a; a = b; b = c; c = t; }
            else if (ca >= ab && ca >= bc) { const Tri t = c; c = b; b = a; a = t; }
            const Tri mid{(a.p + b.p) * 0.5, (a.uv + b.uv) * 0.5f};
            self(self, a, mid, c, depth - 1);
            self(self, mid, b, c, depth - 1);
        };
        auto vert = [&](size_t i) { return Tri{V3(d[i * 5], d[i * 5 + 1], d[i * 5 + 2]), {d[i * 5 + 3], d[i * 5 + 4]}}; };
        for (size_t i = 0; i + 2 < count; i += 3) split(split, vert(i), vert(i + 1), vert(i + 2), 5);
        groups.back().first = first;
        groups.back().count = m.size() - first;
    }
    if (!in) return false;
    broken.reset(m.size() / 3);
    generation = -1;
    for (size_t q = 0; q < m.size(); ++q) {
        const Tri& t = m[q];
        const size_t f = q - q % 3;
        const Segment seg = segmentOf((m[f].p + m[f + 1].p + m[f + 2].p) / (3.0 * frame.scale)); // bind each vertex to four nearby, non-coplanar nodes
        std::vector<std::pair<double, int>> near;
        for (int i = 0; i < int(frame.nodes.size()); ++i)
            if (segmentOf(frame.nodes[i].rest / frame.scale) == seg)
                near.push_back({glm::distance(frame.nodes[i].rest, t.p), i});
        std::sort(near.begin(), near.end());
        Skin k{{near[0].second}, {}, t.p, t.uv};
        const V3 o = frame.nodes[k.id[0]].rest;
        V3 e[3];
        int count = 0;
        for (size_t i = 1; i < near.size() && count < 3; ++i) {
            const V3 d = frame.nodes[near[i].second].rest - o, u = glm::normalize(d);
            if (count == 1 && glm::length(glm::cross(glm::normalize(e[0]), u)) < .5) continue;
            if (count == 2 && std::abs(glm::dot(glm::normalize(glm::cross(e[0], e[1])), u)) < .5) continue;
            e[count] = d;
            k.id[++count] = near[i].second;
        }
        const V3 c = glm::inverse(glm::dmat3(e[0], e[1], e[2])) * (t.p - o);
        k.w[0] = float(1 - c.x - c.y - c.z);
        k.w[1] = float(c.x); k.w[2] = float(c.y); k.w[3] = float(c.z);
        skin.push_back(k);
    }
    double tip = 1;
    for (const Skin& v : skin) tip = std::max(tip, std::abs(v.rest.z));
    const double size = frame.scale;
    auto part = [&](const Skin& v) { // 1 = wing, 2 = tailplane
        const double z = std::abs(v.rest.z) / size;
        if (v.rest.x < -11 * size) return z > 1.2 && v.rest.y < 3 * size ? 2 : 0;
        return z > 3 && v.rest.y < 1.5 * size ? 1 : 0;
    };
    std::vector<std::pair<double, double>> edge(400, {1e9, -1e9});
    auto bin = [&](const Skin& v, int kind) { return std::min(399, kind * 100 + int(std::abs(v.rest.z) / (size * 1.5))); };
    for (const Skin& v : skin)
        if (const int kind = part(v)) {
            auto& e = edge[bin(v, kind)];
            e = {std::min(e.first, v.rest.x), std::max(e.second, v.rest.x)};
        }
    for (Skin& v : skin)
        if (const int kind = part(v)) {
            const auto& e = edge[bin(v, kind)];
            const double hinge = e.first + .26 * (e.second - e.first), span = std::abs(v.rest.z) / tip;
            if (v.rest.x >= hinge || (kind == 1 && (span < .6 || span > .93))) continue;
            v.surface = kind == 2 ? 2 : (v.rest.z > 0 ? 1 : 3);
            v.dist = float(std::min(hinge - v.rest.x, 2.0 * size));
        }
    // Moving parts are picked a whole triangle at a time, so each one separates cleanly.
    // 4 rudder, 5 flap, 6 spoiler, 7 slat, 8 thrust reverser sleeve
    double fin[64], top[96], low[96], back[96], front[96];
    std::fill(fin, fin + 64, 1e9); std::fill(top, top + 96, -1e9); std::fill(low, low + 96, 1e9);
    std::fill(back, back + 96, 1e9); std::fill(front, front + 96, -1e9);
    auto zb = [&](const Skin& v) { return std::min(95, int(std::abs(v.rest.z) / (size * .5))); };
    auto yb = [&](const Skin& v) { return std::clamp(int(v.rest.y / size * 2), 0, 63); };
    for (const Skin& v : skin) {
        if (v.rest.x < -11 * size && std::abs(v.rest.z) < .6 * size && v.rest.y > 3 * size) fin[yb(v)] = std::min(fin[yb(v)], v.rest.x);
        const int i = zb(v);
        if (std::abs(v.rest.z) > 3.2 * size && v.rest.x > -11 * size) { top[i] = std::max(top[i], v.rest.y); low[i] = std::min(low[i], v.rest.y); }
    }
    for (const Skin& v : skin) {
        const int i = zb(v);
        if (std::abs(v.rest.z) > 3.2 * size && v.rest.x > -11 * size && top[i] - low[i] > 1.3 * size && v.rest.y < low[i] + .45 * size) {
            back[i] = std::min(back[i], v.rest.x); front[i] = std::max(front[i], v.rest.x);
        }
    }
    {
        std::unordered_map<long long, int> seen;
        for (Skin& k : skin) {
            const auto q = [&](double a) { return static_cast<long long>(std::llround(a * 50)) & 0x1FFFFF; };
            k.weld = seen.try_emplace(q(k.rest.x) | q(k.rest.y) << 21 | q(k.rest.z) << 42, int(seen.size())).first->second;
        }
        welds = int(seen.size());
    }
    fans.clear();
    for (int i = 0; i < 96; ++i) {
        if (!(front[i] > back[i])) continue;
        int j = i;
        double nose = -1e9, floor = 1e9;
        for (; j < 96 && front[j] > back[j]; ++j) { nose = std::max(nose, front[j]); floor = std::min(floor, low[j]); }
        const double radius = std::clamp((j - i) * .25, .55, 1.6) * size, z = (i + j) * .25 * size;
        for (double side : {-1.0, 1.0}) fans.push_back({nose + .05, floor + radius, side * z, radius * .85});
        i = j;
    }
    for (size_t t = 0; t + 2 < skin.size(); t += 3) {
        Skin c = skin[t];
        c.rest = (skin[t].rest + skin[t + 1].rest + skin[t + 2].rest) / 3.0;
        const int i = zb(c);
        int kind = 0;
        double hingeX = 0;
        if (c.rest.x < -11 * size && std::abs(c.rest.z) < .6 * size && c.rest.y > 3 * size) {
            if (c.rest.x < fin[yb(c)] + 1.5 * size) { kind = 4; hingeX = fin[yb(c)] + 1.5 * size; }
        } else if (front[i] > back[i] && top[i] - low[i] > 1.3 * size && c.rest.y < top[i] - .55 * size && c.rest.x <= front[i] && c.rest.x < back[i] + .45 * (front[i] - back[i]) && c.rest.x >= back[i] - .2 * size) {
            kind = 8;
        } else if (part(c) == 1) {
            const auto& e = edge[bin(c, 1)];
            const double chord = e.second - e.first, span = std::abs(c.rest.z) / tip;
            if (span < .6 && c.rest.x < e.first + .24 * chord) { kind = 5; hingeX = e.first + .24 * chord; }
            else if (span > .18 && span < .6 && c.rest.x < e.first + .44 * chord && c.rest.y > (top[i] + low[i]) * .5 - .1 * size) { kind = 6; hingeX = e.first + .44 * chord; }
            else if (span > .2 && c.rest.x > e.second - .12 * chord) kind = 7;
        }
        if (kind)
            for (size_t j = t; j < t + 3; ++j) { skin[j].surface = kind; skin[j].dist = float(std::clamp(hingeX - skin[j].rest.x, 0.0, 2.5 * size)); }
    }
    return true;
}

bool Renderer::loadTraffic(const char* file) { // static copy of a real model
    std::ifstream in(file, std::ios::binary);
    auto u32 = [&] { std::uint32_t x = 0; in.read(reinterpret_cast<char*>(&x), 4); return x; };
    Mesh mesh;
    for (std::uint32_t n = u32(); n > 0 && in; --n) {
        const auto w = u32(), h = u32(), count = u32();
        std::vector<char> pixels(size_t(w) * h * 3);
        in.read(pixels.data(), pixels.size());
        std::vector<float> d(size_t(count) * 5);
        in.read(reinterpret_cast<char*>(d.data()), d.size() * 4);
        unsigned id = 0;
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
        pGenerateMipmap(GL_TEXTURE_2D);
        std::vector<Vertex> v;
        for (size_t i = 0; i + 2 < count; i += 3) {
            glm::vec3 p[3];
            for (int a = 0; a < 3; ++a) p[a] = {d[(i + a) * 5], d[(i + a) * 5 + 1], d[(i + a) * 5 + 2]};
            const glm::vec3 nrm = glm::cross(p[1] - p[0], p[2] - p[0]);
            for (int a = 0; a < 3; ++a) v.push_back({p[a], nrm, {d[(i + a) * 5 + 3], d[(i + a) * 5 + 4]}});
        }
        mesh.parts.push_back({id, std::move(v)});
    }
    fleet.push_back(std::move(mesh));
    return bool(in);
}

void Renderer::submit(const std::vector<Vertex>& v, int texture) {
    // solid, depth-tested geometry is remembered and casts shadows next frame
    if (!noCast && glIsEnabled(GL_DEPTH_TEST) && !glIsEnabled(GL_BLEND)) casters.push_back({tex[texture], v});
    glBindTexture(GL_TEXTURE_2D, tex[texture]);
    pBufferData(0x8892, std::ptrdiff_t(v.size() * sizeof(Vertex)), v.data(), 0x88E0);
    glDrawArrays(GL_TRIANGLES, 0, int(v.size()));
}

void Renderer::draw(int w, int h, const Airframe& frame, const State& s, const LandingGear& gear,
                    V3 eye, V3 target, bool mouse, glm::vec2 stick, Effects& fx, const std::vector<Vertex>& ui, V3 camUp, const World* world, const std::vector<Vertex>* cockpit, V3 head) {
    if (!shadowFbo) {
        // flight-deck style font taken from Windows itself; the old pixel font is the fallback
        for (const char* path : {ASSET_DIR "ui.otf", "C:/Windows/Fonts/bahnschrift.ttf", "C:/Windows/Fonts/segoeuib.ttf", "C:/Windows/Fonts/arialbd.ttf"}) {
            std::ifstream in(path, std::ios::binary);
            if (!in) continue;
            const std::vector<unsigned char> ttf((std::istreambuf_iterator<char>(in)), {});
            std::vector<unsigned char> atlas(1024 * 1024);
            if (stbtt_BakeFontBitmap(ttf.data(), 0, 42, atlas.data(), 1024, 1024, 32, 96, fontChars) <= 0) continue;
            unsigned id = 0;
            pActiveTexture(0x84C2);
            glGenTextures(1, &id);
            glBindTexture(GL_TEXTURE_2D, id);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            glTexImage2D(GL_TEXTURE_2D, 0, 0x8229, 1024, 1024, 0, 0x1903, GL_UNSIGNED_BYTE, atlas.data());
            pGenerateMipmap(GL_TEXTURE_2D); // keeps small text smooth
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, 0x2703);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            pActiveTexture(0x84C0);
            {
                stbtt_fontinfo info;
                stbtt_InitFont(&info, ttf.data(), 0);
                const float scale = stbtt_ScaleForPixelHeight(&info, 32);
                for (int c = 0; c < 96; ++c) {
                    int gw = 0, gh = 0, ox = 0, oy = 0, advance = 0, bearing = 0;
                    stbtt_GetCodepointHMetrics(&info, c + 32, &advance, &bearing);
                    glyphStep[c] = advance * scale;
                    unsigned char* bits = stbtt_GetCodepointBitmap(&info, 0, scale, c + 32, &gw, &gh, &ox, &oy);
                    for (int y = 0; bits && y < gh; ++y)
                        for (int x = 0; x < gw; ++x) {
                            if (bits[y * gw + x] < 110) continue;
                            int end = x;
                            while (end < gw && bits[y * gw + end] >= 110) ++end;
                            glyphRuns[c].push_back({float(ox + x), float(oy + y), float(ox + end), float(oy + y + 1)});
                            x = end;
                        }
                    if (bits) stbtt_FreeBitmap(bits, nullptr);
                }
            }
            fontReady = true;
            break;
        }
        glGenTextures(1, &shadowTex);
        pActiveTexture(0x84C1);
        glBindTexture(GL_TEXTURE_2D, shadowTex);
        glTexImage2D(GL_TEXTURE_2D, 0, 0x81A6, 3072, 3072, 0, 0x1902, GL_FLOAT, nullptr);
        for (auto [name, value] : {std::pair{GL_TEXTURE_MIN_FILTER, GL_LINEAR}, std::pair{GL_TEXTURE_MAG_FILTER, GL_LINEAR}})
            glTexParameteri(GL_TEXTURE_2D, name, value);
        glTexParameteri(GL_TEXTURE_2D, 0x884C, 0x884E); // depth comparison
        pActiveTexture(0x84C0);
        pGenFramebuffers(1, &shadowFbo);
        pBindFramebuffer(0x8D40, shadowFbo);
        pFramebufferTexture2D(0x8D40, 0x8D00, GL_TEXTURE_2D, shadowTex, 0);
        glDrawBuffer(GL_NONE);
    }
    const glm::vec3 centre(lastTarget - lastEye), sun = glm::normalize(glm::vec3(.4f, .55f, .3f));
    const glm::mat4 lightM = glm::ortho(-90.f, 90.f, -90.f, 90.f, 1.f, 800.f) * glm::lookAt(centre + sun * 400.f, centre, glm::vec3(0, 1, 0));
    pUseProgram(prog);
    pBindFramebuffer(0x8D40, shadowFbo);
    glViewport(0, 0, 3072, 3072);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT);
    pUniform1i(pGetUniformLocation(prog, "shadowMap"), 1);
    pUniform1i(pGetUniformLocation(prog, "fontTex"), 2);
    pUniform1i(pGetUniformLocation(prog, "flat2d"), 8);
    pUniformMatrix4fv(pGetUniformLocation(prog, "m"), 1, GL_FALSE, glm::value_ptr(lightM));
    for (const auto& [texture, mesh] : casters) {
        glBindTexture(GL_TEXTURE_2D, texture);
        pBufferData(0x8892, std::ptrdiff_t(mesh.size() * sizeof(Vertex)), mesh.data(), 0x88E0);
        glDrawArrays(GL_TRIANGLES, 0, int(mesh.size()));
    }
    casters.clear();
    pBindFramebuffer(0x8D40, 0);
    pUniformMatrix4fv(pGetUniformLocation(prog, "lightM"), 1, GL_FALSE, glm::value_ptr(lightM));
    const glm::vec3 shift(eye - lastEye);
    pUniform3f(pGetUniformLocation(prog, "shift"), shift.x, shift.y, shift.z);
    lastEye = eye; lastTarget = target;
    glViewport(0, 0, w, h);
    glEnable(GL_DEPTH_TEST);
    glClearColor(.62f, .74f, .88f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    pUseProgram(prog);
    const glm::mat4 m = glm::perspective(glm::radians(cockpit ? 72.0f : 55.0f), h ? float(w) / h : 1.f, 2.f, 20000.f) *
                        glm::lookAt(glm::vec3(0), glm::vec3(target - eye), glm::vec3(camUp));
    pUniformMatrix4fv(pGetUniformLocation(prog, "m"), 1, GL_FALSE, glm::value_ptr(m));
    const int flat = pGetUniformLocation(prog, "flat2d");
    std::vector<Vertex> v;
    const glm::mat4 inv = glm::inverse(m); // sky
    for (auto c : {glm::vec2(-1, -1), {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}}) {
        const glm::vec4 far = inv * glm::vec4(c, 1, 1);
        v.push_back({{c, 0}, glm::vec3(far) / far.w, {0, 0}});
    }
    glDisable(GL_DEPTH_TEST);
    pUniform1i(flat, 4);
    pUniform3f(pGetUniformLocation(prog, "cam"), float(eye.x), float(eye.y), float(eye.z));
    pUniform1i(pGetUniformLocation(prog, "dusk"), world && world->map == 3);
    pUniform1i(pGetUniformLocation(prog, "biome"), world ? world->map : 0);
    submit(v, 0); v.clear();
    glEnable(GL_DEPTH_TEST);
    pUniform1i(flat, 0);
    auto quad = [&](V3 lo, V3 hi, glm::vec2 a, glm::vec2 b) { // flat ground rectangle
        const V3 p[4]{lo, {hi.x, lo.y, lo.z}, hi, {lo.x, lo.y, hi.z}};
        const glm::vec2 t[4]{a, {b.x, a.y}, b, {a.x, b.y}};
        for (int i : {0, 1, 2, 0, 2, 3}) v.push_back({glm::vec3(p[i] - eye), {0, 1, 0}, t[i]});
    };
    { // terrain grid: fine near the camera, coarse far away
        constexpr int R = 70, W = 2 * R + 1;
        auto off = [](int i) { const double a = std::abs(i); return std::copysign(2.5 * a + .0003 * a * a * a * a, double(i)); };
        const double gx = std::floor(eye.x / 5) * 5, gz = std::floor(eye.z / 5) * 5;
        std::vector<Vertex> g(W * W);
        for (int i = -R; i <= R; ++i)
            for (int j = -R; j <= R; ++j) {
                const double x = gx + off(i), z = gz + off(j);
                float dmg = 0;
                const double y = terrain.height(x, z, &dmg);
                const glm::vec3 n = glm::normalize(glm::vec3(terrain.height(x - 1, z) - terrain.height(x + 1, z), 2,
                                                             terrain.height(x, z - 1) - terrain.height(x, z + 1)));
                g[(i + R) * W + j + R] = {glm::vec3(V3(x, y, z) - eye), n, {dmg, 0}};
            }
        for (int i = 0; i < 2 * R; ++i)
            for (int j = 0; j < 2 * R; ++j) {
                const int a = i * W + j, b = a + W;
                for (int k : {a, b, b + 1, a, b + 1, a + 1}) v.push_back(g[k]);
            }
        pUniform1i(flat, 6);
        noCast = true; submit(v, 0); v.clear(); noCast = false;
        if (eye.y - terrain.height(eye.x, eye.z) < 90) { // grass tufts around the camera
            const int cx = int(std::floor(eye.x / 1.3)), cz = int(std::floor(eye.z / 1.3));
            for (int i = cx - 50; i <= cx + 50; ++i)
                for (int j = cz - 50; j <= cz + 50; ++j) {
                    const unsigned h = unsigned(i) * 73856093u ^ unsigned(j) * 19349663u;
                    const double x = i * 1.3 + (h % 97) / 97.0, z = j * 1.3 + (h / 97 % 89) / 89.0;
                    if (std::abs(z) < 24 && x > -302 && x < 2702) continue;
                    if (z > 56 && z < 160 && x > -205 && x < 2705) continue; // taxiway and apron
                    float dmg = 0;
                    const double y = terrain.height(x, z, &dmg);
                    if (dmg > .1f) continue;
                    if (z < -99 && z > -141) continue;
                    if (world && (world->map == 4 || world->map == 7)) continue; // no grass on snow or rock
                    const glm::vec3 base(V3(x, y, z) - eye), col = glm::vec3(.2f, .33f, .09f) * (.75f + (h % 11) * .055f);
                    const float tall = .12f + (h / 7 % 101) / 101.f * ((h % 13 == 0) ? .8f : .42f); // random height, some long clumps
                    // wind: steady bend plus gusts rolling downwind
                    const double along = x * std::cos(windDir) + z * std::sin(windDir);
                    const float gust = float(.7 + .3 * std::sin(fx.time * (1.5 + windSpeed * .12) - along * .22) + .18 * std::sin(fx.time * 5.3 + (h % 63)));
                    const float bend = std::min(1.3f, float(windSpeed) * .055f * gust);
                    const glm::vec3 blow(std::cos(windDir) * std::sin(bend), 0, std::sin(windDir) * std::sin(bend));
                    for (int k = 0; k < 4; ++k) {
                        const float a = k * 1.6f + h % 6, t = tall * (.65f + (h >> k) % 5 * .09f);
                        const glm::vec3 side(.028f * std::cos(a), 0, .028f * std::sin(a));
                        const glm::vec3 lean = glm::vec3(side.z * 3.5f, t * std::cos(bend), -side.x * 3.5f) + blow * t;
                        v.push_back({base - side, col * .65f, {1, 0}});
                        v.push_back({base + side, col * .65f, {1, 0}});
                        v.push_back({base + lean, col * 1.45f, {1, 0}});
                    }
                }
            pUniform1i(flat, 2);
            submit(v, 0); v.clear();
        }
        pUniform1i(flat, 0);
    }
    if (world) {
        std::vector<Vertex> walls, plain;
        world->draw(walls, plain, eye);
        submit(walls, 3);
        pUniform1i(flat, 2);
        for (auto& q : plain) q.uv = {1, 0};
        submit(plain, 0);
        pUniform1i(flat, 0);
        std::vector<Vertex> leaves, shade;
        for (size_t i = 0; i + 2 < world->wood.size(); i += 3) { // cull whole triangles
            if (glm::distance(world->wood[i], eye) > 3000) continue;
            for (size_t j = i; j < i + 3; ++j)
            {
                V3 q = world->wood[j]; // crowns sway, trunks stay planted
                const size_t id = j / 126; // every tree has 21 cards
                if (id < world->falls.size() && world->falls[id].broken && q.y > 1.6) { // topple above the snap
                    const auto& fall = world->falls[id];
                    const V3 pivot = world->trees[id] + V3(0, 1.6, 0), dir(fall.x, 0, fall.z);
                    const V3 d = q - pivot;
                    const double along = glm::dot(d, dir), sn = std::sin(fall.angle), cs = std::cos(fall.angle);
                    q = pivot + (d - dir * along - V3(0, d.y, 0)) + dir * (along * cs + d.y * sn) + V3(0, d.y * cs - along * sn, 0);
                    q.y = std::max(q.y, .2);
                }
                const double lift = std::clamp(q.y - terrain.hills(q.x, q.z) - 2.0, 0.0, 14.0);
                const double swing = lift * windSpeed * .004 * (1 + .6 * std::sin(fx.time * 2.2 + q.x * .11 + q.z * .07));
                q.x += std::cos(windDir) * swing; q.z += std::sin(windDir) * swing;
                leaves.push_back({glm::vec3(q - eye), glm::vec3(world->woodN[j]), world->woodUV[j]});
            }
        }
        for (const V3& t : world->trees) // soft shadow under each tree
            for (int i = 0; i < 8; ++i) {
                const V3 c = t + V3(-5, .02, -3.5);
                for (const V3& q : {c, c + V3(4.5 * std::cos(i * .785), 0, 4.5 * std::sin(i * .785)), c + V3(4.5 * std::cos((i + 1) * .785), 0, 4.5 * std::sin((i + 1) * .785))})
                    shade.push_back({glm::vec3(q - eye), {0, 1, 0}, {0, 0}});
            }
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        pUniform1i(flat, 3);
        glDisable(GL_BLEND); // tree shadows now come from the shadow map
        glEnable(0x809E); // alpha-to-coverage for smooth leaf edges
        pUniform1i(flat, 7);
        submit(leaves, 4);
        glDisable(0x809E);
        pUniform1i(flat, 0);
    }
    std::vector<V3> p(skin.size());
    for (size_t i = 0; i < skin.size(); ++i) {
        p[i] = V3(0);
        for (int j = 0; j < 4; ++j) p[i] += frame.nodes[skin[i].id[j]].pos * double(skin[i].w[j]);
        if (skin[i].surface && !frame.wrecked) { // hinge the trailing edge
            const int kind = skin[i].surface;
            const double d = skin[i].dist, k = frame.scale;
            V3 move(0);
            if (kind < 4) move.y = d * (kind == 2 ? elevator * .4f : aileron * .4f * (kind == 1 ? 1.f : -1.f));
            else if (kind == 4) move.z = d * rudder * .45;
            else if (kind == 5) move = V3(-.9 * k * flap, -(d * .55 + .2 * k) * flap, 0);
            else if (kind == 6) move.y = d * spoiler * .9;
            else if (kind == 7) move = V3(.45 * k * flap, -.3 * k * flap, 0);
            else move.x = -1.25 * k * reverse;
            p[i] += s.att * move;
        }
    }
    submit(v, 0); v.clear();
    if (generation != fx.generation) { broken.reset(skin.size() / 3); generation = fx.generation; lastTime = fx.time; }
    if (!fx.hits.empty()) { // spread the work: one fracture per frame avoids freezes
        broken.hit(fx.hits.front(), p, frame.scale);
        fx.hits.erase(fx.hits.begin());
        if (fx.hits.size() > 4) fx.hits.resize(4);
    }
    broken.step(std::clamp(fx.time - lastTime, 0.0, 0.05), fx);
    lastTime = fx.time;
    std::vector<Vertex> all;
    pUniform1i(pGetUniformLocation(prog, "burn"), int(charLevel * 100));
    pUniform1i(pGetUniformLocation(prog, "liv"), livery);
    std::vector<int> ids;
    std::vector<glm::vec3> sum(welds);
    for (const Group& g : groups) {
    for (size_t i = g.first; i + 2 < g.first + g.count; i += 3) {
        if (broken.gone[i / 3]) continue;
        bool torn = false; // drop triangles stretched across a fracture
        for (int a = 0; a < 3; ++a) {
            const int b = (a + 1) % 3;
            torn |= glm::distance(p[i + a], p[i + b]) > glm::distance(skin[i + a].rest, skin[i + b].rest) * 1.8 + .3;
        }
        if (torn) continue;
        const glm::vec3 n = glm::cross(glm::vec3(p[i + 1] - p[i]), glm::vec3(p[i + 2] - p[i]));
        if (glm::dot(n, n) < 1e-10f) continue;
        for (int a = 0; a < 3; ++a) { v.push_back({glm::vec3(p[i + a] - eye), n, skin[i + a].uv}); ids.push_back(skin[i + a].weld); }
    }
    for (const Chunk& c : broken.chunks) {
        for (size_t t = 0; t < c.source.size(); ++t) {
            const size_t i = c.source[t];
            if (i < g.first || i >= g.first + g.count) continue;
            V3 q[3];
            for (int a = 0; a < 3; ++a) q[a] = c.pos + c.rot * c.local[t * 3 + a];
            const glm::vec3 n = glm::cross(glm::vec3(q[1] - q[0]), glm::vec3(q[2] - q[0]));
            if (glm::dot(n, n) < 1e-10f) continue;
            for (int a = 0; a < 3; ++a) v.push_back({glm::vec3(q[a] - eye), n, skin[i + a].uv});
            if (c.source.size() < 12) { // small fragments get thickness: inner skin and torn edges
                const V3 d = V3(glm::normalize(n)) * -0.14;
                for (int a : {0, 2, 1}) v.push_back({glm::vec3(q[a] + d - eye), -n, skin[i + a].uv});
                for (int a = 0; a < 3; ++a) {
                    const int b = (a + 1) % 3;
                    const glm::vec3 e = glm::cross(glm::vec3(q[b] - q[a]), glm::vec3(d));
                    const V3 corner[6]{q[a], q[b], q[b] + d, q[a], q[b] + d, q[a] + d};
                    for (const V3& p3 : corner) v.push_back({glm::vec3(p3 - eye), e, skin[i + a].uv});
                }
            }
        }
    }
    pUniform1i(pGetUniformLocation(prog, "burn"), 0);
    pUniform1i(pGetUniformLocation(prog, "liv"), 0);
    if (!cockpit) {
    glBindTexture(GL_TEXTURE_2D, g.texture);
    pBufferData(0x8892, std::ptrdiff_t(v.size() * sizeof(Vertex)), v.data(), 0x88E0);
    glDrawArrays(GL_TRIANGLES, 0, int(v.size()));
    }
    all.insert(all.end(), v.begin(), v.end());
    v.clear(); ids.clear();
    }
        // smooth curved skin; sharp edges (over about 55 degrees) stay crisp
        std::fill(sum.begin(), sum.end(), glm::vec3(0));
        for (size_t i = 0; i < ids.size(); ++i) sum[ids[i]] += v[i].n;
        for (size_t i = 0; i < ids.size(); ++i) {
            const glm::vec3 all = sum[ids[i]];
            if (glm::dot(all, v[i].n) > .57f * glm::length(all) * glm::length(v[i].n) && glm::length(all) > 1e-6f) v[i].n = all;
        }
    submit(v, 0);
    all.insert(all.end(), v.begin(), v.end());
    v = std::move(all);
    // Shadow: flatten the aircraft onto the ground along the sun direction
    for (auto& q : v) {
        const double y = q.p.y + eye.y;
        q.p.x -= float(y * .4 / .55);
        q.p.z -= float(y * .3 / .55);
        q.p.y = float(.06 - eye.y);
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_EQUAL, 0, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
    v.clear(); // old flat aircraft shadow replaced by the shadow map
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    pUniform1i(flat, 0);
    for (const Instance& t : traffic) {
        if (t.model >= int(fleet.size()) || glm::distance(t.pos, eye) > 6000) continue;
        const glm::mat3 rot = glm::mat3_cast(glm::quat(glm::angleAxis(-t.heading, V3(0, 1, 0))));
        const glm::vec3 at(t.pos - eye);
        for (const auto& part : fleet[t.model].parts) {
            std::vector<Vertex> moved = part.second;
            for (Vertex& q : moved) { q.p = rot * q.p + at; q.n = rot * q.n; }
            glBindTexture(GL_TEXTURE_2D, part.first);
            pBufferData(0x8892, std::ptrdiff_t(moved.size() * sizeof(Vertex)), moved.data(), 0x88E0);
            glDrawArrays(GL_TRIANGLES, 0, int(moved.size()));
        }
    }
    pUniform1i(flat, 2);
    submit(props, 0);
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);
    // Particles: tumbling shards, soft camera-facing fire and smoke
    const glm::vec3 look = glm::normalize(glm::vec3(target - eye));
    const glm::vec3 rt = glm::normalize(glm::cross(look, {0, 1, 0})), up = glm::cross(rt, look);
    for (int pass = 0; pass < 2; ++pass) {
    for (const Particle& q : fx.list) {
        if (q.kind == Kind::Fire || q.kind == Kind::Smoke || q.kind == Kind::Dust || q.kind == Kind::Foam) continue; // ray-marched below
        if ((q.kind == Kind::Ember) != (pass == 1)) continue;
        const glm::vec3 c(q.pos - eye);
        const float t = float(q.age / q.life), size = float(q.size);
        if (q.kind == Kind::Glass || q.kind == Kind::Metal) {
            const float a = float(q.age) * 9 + size * 40, glint = std::pow(std::abs(std::sin(a * 1.7f)), 8.f);
            const glm::vec3 col = q.kind == Kind::Glass ? glm::vec3(.55f, .75f, .85f) + glint * .45f : glm::vec3(.35f + glint * .3f);
            for (float k : {0.f, 2.3f, 3.9f})
                v.push_back({c + (rt * std::cos(a + k) + up * std::sin(a + k) * std::cos(a * .6f)) * size, col, {.95f, 0}});
            continue;
        }
        const bool ember = q.kind == Kind::Ember, fire = q.kind == Kind::Fire || ember;
        const float flick = .8f + .2f * std::sin(float(q.age) * 37 + size * 91), rad = size * (ember ? 1.f : fire ? (1 + t) * flick : 1 + 3 * t), alpha = (fire ? .85f : .5f) * (1 - t);
        const glm::vec3 col = fire ? glm::mix(glm::vec3(1, .85f, .35f), glm::vec3(.8f, .15f, .02f), t) : (q.kind == Kind::Foam ? glm::vec3(.92f) : q.kind == Kind::Dust ? glm::vec3(.52f, .43f, .3f) : glm::vec3(.07f + .34f * t));
        // smoke is a billow of several soft lobes instead of one black disc
        const int lobes = ember ? 1 : fire ? 4 : 5;
        for (int l = 0; l < lobes; ++l)
        for (int k = 0; k < 8; ++k) {
            const float turn = l * 1.57f + size * 7 + float(q.age) * .25f, off = l ? rad * .55f : 0.f;
            const glm::vec3 mid = c + (rt * std::cos(turn) + up * std::sin(turn)) * off;
            const float lr = fire ? rad * (l ? .55f - l * .08f : 1.f) : rad * (l ? .6f : .75f), la = fire ? alpha : alpha * .55f;
            const glm::vec3 shade = !fire ? col * (l == 1 ? 1.35f : (l == 3 ? .7f : 1.f)) : (l == 1 ? glm::mix(col, glm::vec3(1, .97f, .7f), .7f) : col);
            // flames: a hot core plus tongues licking upward
            const glm::vec3 heart = fire && l ? c + glm::vec3(rt) * (rad * .3f * std::sin(float(q.age) * 11 + l * 2)) + glm::vec3(0, rad * .45f * l, 0) : mid;
            const float a = k * .7854f, b = a + .7854f;
            v.push_back({heart, shade, {la, 0}});
            v.push_back({heart + (rt * std::cos(a) + up * std::sin(a)) * lr, shade, {0, 0}});
            v.push_back({heart + (rt * std::cos(b) + up * std::sin(b)) * lr, shade, {0, 0}});
        }
    }
    pUniform1i(flat, 2);
    glBlendFunc(GL_SRC_ALPHA, pass ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA);
    submit(v, 0); v.clear();
    }
    {   // ---- volumetric fire, smoke, dust and foam, built live from the particle simulation ----
        struct Cloud { glm::vec3 centre{0}; float weight = 0, heat = 0, radius = 0; int kind = 0, count = 0; };
        std::map<std::array<int, 4>, Cloud> grid;
        for (float cell = 5.f; ; cell *= 1.45f) { // coarser cells when there is a lot going on
            grid.clear();
            for (const Particle& q : fx.list) {
                const bool fire = q.kind == Kind::Fire;
                if (!fire && q.kind != Kind::Smoke && q.kind != Kind::Dust && q.kind != Kind::Foam) continue;
                const float t = float(q.age / q.life), rad = float(q.size) * (fire ? 1 + t : 1 + 3 * t), w = (1 - t) * rad;
                const int kind = q.kind == Kind::Dust ? 1 : q.kind == Kind::Foam ? 2 : 0;
                const glm::vec3 at(q.pos - eye);
                Cloud& c = grid[{int(std::floor(q.pos.x / cell)), int(std::floor(q.pos.y / cell)), int(std::floor(q.pos.z / cell)), kind}];
                c.centre += at * w; c.weight += w; c.kind = kind; ++c.count;
                c.heat += fire ? w * (1 - t * .6f) : 0;
                c.radius = std::max(c.radius, rad + cell * .45f);
            }
            if (grid.size() <= 90 || cell > 40) break;
        }
        std::vector<Cloud> clouds;
        for (auto& [key, c] : grid)
            if (c.weight > .01f) { c.centre /= c.weight; c.heat /= c.weight; clouds.push_back(c); }
        std::sort(clouds.begin(), clouds.end(), [](const Cloud& a, const Cloud& b) { return glm::dot(a.centre, a.centre) > glm::dot(b.centre, b.centre); });
        for (const Cloud& c : clouds) {
            const float d = glm::length(c.centre), r = std::min(c.radius, 26.f);
            if (d < .01f) continue;
            const float near = std::max(d - r, 1.f), half = r * std::max(near / d, .15f) * 1.9f + (d < r * 1.4f ? r : 0.f);
            const glm::vec3 to = c.centre / d, side = glm::normalize(glm::cross(to, glm::vec3(0, 1, .001f))), top = glm::cross(side, to);
            const float dens = std::clamp(c.weight / (r * 2.2f), .25f, 1.f);
            const float code = c.kind * 1000.f + std::floor(dens * 99) + .02f + std::clamp(c.heat, 0.f, 1.f) * .9f;
            const glm::vec3 m = to * near;
            const glm::vec3 k[4]{m - side * half - top * half, m + side * half - top * half, m + side * half + top * half, m - side * half + top * half};
            for (int i : {0, 1, 2, 0, 2, 3}) v.push_back({k[i], c.centre, {r, code}});
        }
        pUniform1i(flat, 9);
        pUniform1i(pGetUniformLocation(prog, "ticks"), int(fx.time * 1000) % 1000000);
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        submit(v, 0); v.clear();
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);

    if (cockpit) { // drawn last, in the aircraft's own coordinates
        glClear(GL_DEPTH_BUFFER_BIT);
        const glm::mat4 cm = glm::perspective(glm::radians(72.0f), h ? float(w) / h : 1.f, .03f, 20.f) *
                             glm::lookAt(glm::vec3(0), glm::vec3(head), glm::vec3(0, 1, 0));
        pUniformMatrix4fv(pGetUniformLocation(prog, "m"), 1, GL_FALSE, glm::value_ptr(cm));
        pUniform1i(flat, 2);
        submit(*cockpit, 0);
    }
    if (mouse) { // stick position indicator
        glDisable(GL_DEPTH_TEST);
        pUniform1i(flat, 1);
        const float ay = .7f, ax = w ? .7f * h / w : .7f;
        const glm::vec2 white(.625f, .87f);
        auto dot = [&](float x, float y, float r) {
            const float rx = r * ax / ay;
            for (auto c : {glm::vec2(-rx, -r), {rx, -r}, {rx, r}, {-rx, -r}, {rx, r}, {-rx, r}})
                v.push_back({{x + c.x, y + c.y, 0}, {0, 0, 1}, white});
        };
        dot(0, 0, .006f);
        dot(stick.x * ax, -stick.y * ay, .016f);
        submit(v, 0);
    }
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    pUniform1i(flat, 5);
    submit(ui, 0);
    glDisable(GL_BLEND);
}
}

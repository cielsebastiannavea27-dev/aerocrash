#pragma once
#include <stb_truetype.h>
#include <vector>
#include <glm/glm.hpp>
#include "landing_gear_tires.hpp"
#include "softbody_fracture.hpp"
#include "fracture.hpp"
#include "world.hpp"

namespace ac {
// Skin vertex: affine coordinates inside a tetrahedron of airframe nodes.
struct Skin { int id[4]; float w[4]; V3 rest; glm::vec2 uv; int surface = 0; float dist = 0;     int weld = 0; // vertices sharing a position, for smooth shading
    };

inline stbtt_bakedchar fontChars[96]; // TrueType glyph atlas
inline bool fontReady = false;
inline std::vector<glm::vec4> glyphRuns[96]; // thin strips per letter, for text on 3D cockpit screens
inline float glyphStep[96];
class Renderer {
public:
    int welds = 0;
    std::vector<glm::dvec4> fans; // engine face centre and radius, body frame
    int livery = 0;
    float aileron = 0, elevator = 0, rudder = 0, flap = 0, spoiler = 0, reverse = 0;
    struct Instance { int model; V3 pos; double heading; };
    std::vector<Instance> traffic;
    bool loadTraffic(const char* file);
    struct Mesh { std::vector<std::pair<unsigned, std::vector<Vertex>>> parts; };
    std::vector<Mesh> fleet;
    std::vector<Vertex> props; // camera-relative solid geometry from the game
    bool init();
    bool setModel(const Airframe& frame, const char* file);
    void draw(int w, int h, const Airframe& frame, const State& s, const LandingGear& gear,
              V3 eye, V3 target, bool mouse, glm::vec2 stick, Effects& fx, const std::vector<Vertex>& ui, V3 camUp = V3(0, 1, 0), const World* world = nullptr,
              const std::vector<Vertex>* cockpit = nullptr, V3 look = V3(1, 0, 0));
private:
    std::vector<Skin> skin;
    Fracture broken;
    int generation = -1;
    double lastTime = 0;
    unsigned shadowTex = 0, shadowFbo = 0;
    bool noCast = false;
    V3 lastEye{0}, lastTarget{0};
    std::vector<std::pair<unsigned, std::vector<Vertex>>> casters;
    struct Group { unsigned texture; size_t first, count; };
    std::vector<Group> groups;
    unsigned prog = 0, vao = 0, vbo = 0, tex[5]{};
    void submit(const std::vector<Vertex>& v, int texture);
};
}

#include <GLFW/glfw3.h>
#include <cstdio>
#include <fstream>
#include <string>
#include "crew.hpp"
#include <thread>
#include "aero_panels.hpp"
#include "ui.hpp"
#include "audio.hpp"
#include "cockpit.hpp"
#include "failures.hpp"
#include "terrain.hpp"
#include "props.hpp"
#include "manifest.hpp"
#include "attitude.hpp"
#include "cvr.hpp"
#include "voice.hpp"

static double wheelTurns = 0;

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
// Writes crash_log.txt if the game dies, so the fault can be traced.
static LONG WINAPI logCrash(EXCEPTION_POINTERS* e) {
    if (FILE* f = std::fopen("crash_log.txt", "w")) {
        const auto at = reinterpret_cast<unsigned long long>(e->ExceptionRecord->ExceptionAddress);
        std::fprintf(f, "code %08lx offset %llx\n", e->ExceptionRecord->ExceptionCode,
                     at - reinterpret_cast<unsigned long long>(GetModuleHandleA(nullptr)));
        std::fclose(f);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

int main() {
#ifdef _WIN32
    SetUnhandledExceptionFilter(logCrash);
#endif
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_SAMPLES, 8);
    GLFWwindow* win = glfwCreateWindow(1280, 720, "AERO-CRASH", nullptr, nullptr);
    if (!win) { std::fputs("OpenGL 4.5 required\n", stderr); return 1; }
    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);
    glfwSetScrollCallback(win, [](GLFWwindow*, double, double y) { wheelTurns += y; });
    ac::Renderer renderer;
    if (!renderer.init()) return 1;

    ac::Aircraft plane;
    ac::RigidBody body;
    ac::Airframe frame;
    ac::LandingGear gear;
    ac::Controls ctl;
    ac::Effects fx;
    ac::UI ui;
    int choice = 0, start = 1;
    double mu = 0.8, brake = 0, last = glfwGetTime(), acc = 0;
    bool menu = true, parked = true, paused = false, mouse = false, held[512]{}, clickWas = false;

    int camera = 0;
    double yaw = 0, tilt = 0.22, zoom = 1.0, lastX = 0, lastY = 0;
    const char* cameras[] = {"CHASE", "COCKPIT", "WING", "TOWER"};
    ac::World world;
    ac::Audio audio;
    audio.start();
    std::vector<ac::State> record; // flight recorder, 30 Hz
    std::vector<std::string> cvr;
    size_t play = 0;
    bool replaying = false, recordedCrash = false;
    double tick = 0, flightTime = 0;
    bool failed[25]{}, panel = false;
    double failTime[25]{}, warned[7]{}, noteUntil = 0;
    std::string note;
    auto notify = [&](const std::string& text) { note = text; noteUntil = glfwGetTime() + 3.5; };
    ac::Recorder radio;
    auto warn = [&](int id, const char* text) {
        if (glfwGetTime() - warned[id] < 2.5 || audio.request >= 0) return;
        warned[id] = glfwGetTime();
        audio.request = id;
        notify(text);
        radio.warning(id);
    };
    radio.reset(cvr);
    auto say = [&](const std::string& text) {
        const std::string line = "[" + std::to_string(int(flightTime)) + "s] " + text;
        if (cvr.empty() || cvr.back().find(text) == std::string::npos) cvr.push_back(line);
    };
    std::jthread writer; // saves the logs in the background so impact does not stall
    auto save = [&] {
        writer = std::jthread([record, cvr] {
        std::ofstream f("fdr_flight_log.csv"), c("cvr_transcript.txt");
        f << "time_s,x_m,alt_m,z_m,speed_ms,vs_ms,roll_rate,pitch_rate,yaw_rate,pitch_deg,bank_deg,heading_deg,g_load\n";
        for (size_t i = 0; i < record.size(); ++i) {
            const ac::State& r = record[i];
            f << i / 30.0 << ',' << r.pos.x << ',' << r.pos.y << ',' << r.pos.z << ',' << glm::length(r.vel) << ','
              << r.vel.y << ',' << r.omega.x << ',' << r.omega.z << ',' << r.omega.y;
            const ac::V3 fw = r.att * ac::V3(1, 0, 0), rt = r.att * ac::V3(0, 0, 1);
            const double g = i ? 1.0 + (r.vel.y - record[i - 1].vel.y) * 30.0 / 9.81 : 1.0;
            f << ',' << std::asin(std::clamp(fw.y, -1.0, 1.0)) * 57.3 << ',' << -std::asin(std::clamp(rt.y, -1.0, 1.0)) * 57.3 << ','
              << std::fmod(std::atan2(fw.z, fw.x) * 57.3 + 450.0, 360.0) << ',' << g << '\n';
        }
        for (const auto& line : cvr) c << line << '\n';
        });
    };
    ac::Life life;
    ac::Manifest people;
    for (const char* id : {"b738", "a320", "b788"}) renderer.loadTraffic((std::string(ASSET_DIR) + id + ".acm").c_str());
    std::string crashType;
    auto crash = [&] {
        const double sink = std::max(-body.s.vel.y, 0.0), pace = glm::length(body.s.vel);
        crashType = body.s.pos.y - ac::terrain.height(body.s.pos.x, body.s.pos.z) > 40 ? "IN-FLIGHT BREAKUP"
                    : sink > 25 ? "HIGH-SPEED GROUND IMPACT" : !gear.down ? "BELLY LANDING" : sink > 5 ? "HARD LANDING" : "RUNWAY OR OBSTACLE COLLISION";
        cvr.push_back("[" + std::to_string(int(flightTime)) + "s] RECORDER END - " + crashType + ", " + std::to_string(int(pace * 1.944)) + " kt, " +
                      std::to_string(int(sink * 196.9)) + " ft/min");
        people.build(ac::FLEET[choice].id, std::max(-body.s.vel.y, 0.0), glm::length(body.s.vel), std::hypot(body.s.vel.x, body.s.vel.z) > 40);
        std::srand(1234); // same breakup in the replay
        frame.wreck(body.s);
        audio.boom = 1.0f;
        radio.impact(flightTime);
        life.crash(frame.centroid(), body.s.vel);
        if (!replaying) { recordedCrash = true; save(); }
    };
    ac::Pen pen;
    bool power = true, apu = true, engineOn[2]{true, true};
    double gearExt = 1, wheelSpin = 0, scrape = 0;
    int viewer = 0; // 0 none, 1 flight data, 2 voice transcript
    auto reset = [&](int mode) {
        world.build(world.map);
        plane.health[0] = plane.health[1] = 1;
        std::fill(std::begin(failed), std::end(failed), false);
        ac::terrain.clear();
        if (!replaying) { ac::terrain.ox = ac::Effects::rnd(0, 40000); ac::terrain.oz = ac::Effects::rnd(0, 40000); }
        record.clear(); cvr.clear();
        radio.reset(cvr);
        ac::stopVoices(); flightTime = 0; replaying = recordedCrash = false;
        start = mode;
        const ac::Spec& sp = ac::FLEET[choice];
        const double k = ac::scaleOf(sp), mf = sp.mass / 65000.0;
        body = {};
        body.mass = sp.mass;
        body.inertia *= mf * k * k;
        gear = {};
        gear.k = k;
        gear.mf = mf;
        ctl = {};
        fx.clear();
        frame.reset();
        parked = mode == 1;
        double pitch = 3.3;
        if (mode == 1) {
            body.s.pos = {0, 3.52 * k, 0};
            body.s.vel = ac::V3(0);
            pitch = 0;
            ctl.throttle = 0;
            ctl.flaps = 0.5;
        } else if (mode == 2) {
            body.s.pos = {-5256, 295.5, 0};
            body.s.vel = ac::V3(72.0 * std::cos(ac::rad(3)), -72.0 * std::sin(ac::rad(3)), 0);
            pitch = 2.0;
            ctl.throttle = 0.22;
            ctl.flaps = 1.0;
        } else gear.down = false;
        body.s.att = glm::angleAxis(ac::rad(pitch), ac::V3(0, 0, 1));
        plane.spool[0] = plane.spool[1] = ctl.throttle;
        power = apu = engineOn[0] = engineOn[1] = mode != 4;
        if (mode == 4) { // cold and dark at gate 2, nose towards the terminal
            body.s.pos = {570, 3.52 * k, 112};
            body.s.vel = ac::V3(0);
            body.s.att = glm::angleAxis(ac::rad(-90), ac::V3(0, 1, 0));
            ctl.throttle = 0;
            ctl.flaps = 0;
            gear.down = true;
            parked = true;
            plane.spool[0] = plane.spool[1] = 0;
        }
        life.reset();
        viewer = 0;
        gearExt = gear.down ? 1 : 0;
        frame.follow(body.s, 0, 0.004);
    };
    struct Variant { const char* type; const char* file; const char* name; double length; };
    static const Variant variants[] = {{"b773", "b773_300er", "Boeing 777-300ER", 73.9}, {"b773", "b773_300", "Boeing 777-300", 73.9},
        {"b773", "b773_200", "Boeing 777-200", 63.7}, {"b773", "b773_200er", "Boeing 777-200ER", 63.7}, {"b773", "b773_200lr", "Boeing 777-200LR", 63.7},
        {"crj900", "crj900_900", "Bombardier CRJ900", 36.2}, {"crj900", "crj900_700", "Bombardier CRJ700", 32.3}, {"crj900", "crj900_1000", "Bombardier CRJ1000", 39.1},
        {"b752", "b752", "Boeing 757-200 Classic", 47.3}, {"b752", "b752_200", "Boeing 757-200 Detailed", 47.3},
        {"atr42", "atr42", "ATR 42-600", 22.7}, {"atr42", "atr42_72", "ATR 72-500", 27.2}};
    static int picked[10]{};
    std::string variantName;
    auto select = [&](int i) {
        choice = i;
        plane = ac::Aircraft(ac::FLEET[i]);
        std::vector<const Variant*> family;
        for (const auto& v : variants) if (std::string(v.type) == ac::FLEET[i].id) family.push_back(&v);
        ac::Spec shaped = ac::FLEET[i];
        std::string model = ac::FLEET[i].id;
        variantName.clear();
        if (!family.empty()) {
            const Variant& v = *family[picked[i] % family.size()];
            shaped.length = v.length; model = v.file; variantName = v.name;
        }
        frame = ac::Airframe(ac::scaleOf(shaped));
        const std::string file = std::string(ASSET_DIR) + model + ".acm";
        if (!renderer.setModel(frame, file.c_str())) std::fprintf(stderr, "Missing model %s\n", file.c_str());
        reset(1);
        const std::string id = ac::FLEET[i].id;
        const char* set = ac::FLEET[i].airbus ? "airbus" : id == "b738" ? "b737" : id == "b744" ? "b747" : (id == "crj900" || id == "atr42") ? "crj" : "b777";
        audio.stop();
        audio.load(std::string(ASSET_DIR) + "sounds/" + set + "/");
        audio.start();
    };
    select(0);

    auto key = [&](int k) { return glfwGetKey(win, k) == GLFW_PRESS; };
    auto pressed = [&](int k) { const bool now = key(k), hit = now && !held[k]; held[k] = now; return hit; };
    auto axis = [&](int pos, int neg) { return double(key(pos)) - double(key(neg)); };
    constexpr double DT = 1.0 / 240.0;

    static bool help = false, report = false, wasSpeaking = false;
    static double crashSpeed = 0, crashSink = 0, nextSmoke = 0, nextBreak = 0, crashClock = 0;
    static std::vector<std::remove_reference_t<decltype(fx.hits)>::value_type> lastHit;
    static int seekTo = -1, failTab = 0;
    static bool leaveReplay = false, maydayCall = false;
    static double push = 0;
    while (!glfwWindowShouldClose(win)) {
        glfwPollEvents();
        const double now = glfwGetTime(), elapsed = std::min(now - last, 0.05);
        last = now;
        int w, h, ww, wh;
        glfwGetFramebufferSize(win, &w, &h);
        glfwGetWindowSize(win, &ww, &wh);
        if (w == 0 || h == 0) continue;
        double mx, my;
        glfwGetCursorPos(win, &mx, &my);
        const bool down = glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
        ui.v.clear();
        ui.w = float(ww);
        ui.h = float(wh);
        ui.mx = float(mx);
        ui.my = float(my);
        ui.click = down && !clickWas;
        clickWas = down;
        const double k = frame.scale;
        ac::V3 eye, target, camUp(0, 1, 0);
        // Right-drag always looks around; left-drag too when it is not the brake or a menu click
        const bool rightDown = glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
        if (rightDown || (down && !mouse && !(menu && mx < 370) && !(panel && mx > ww - 560))) {
            yaw += (mx - lastX) * 0.006;
            tilt = std::clamp(tilt + (my - lastY) * 0.005, -0.05, 1.45);
        }
        lastX = mx;
        lastY = my;
        if (!mouse || menu || key(GLFW_KEY_LEFT_CONTROL)) {
            zoom = std::clamp(zoom * std::pow(0.88, wheelTurns), 0.3, 6.0);
            wheelTurns = 0;
        }
        auto orbit = [&](double heading) { // offset from the plane for the dragged angle and zoom
            const double a = heading + yaw, d = 65.0 * k * zoom;
            return ac::V3(std::cos(a) * std::cos(tilt), std::sin(tilt), std::sin(a) * std::cos(tilt)) * d;
        };
        glm::vec2 stick(0);
        std::vector<ac::Vertex> deck;
        ac::V3 head(1, 0, 0);

        if (menu) {
            ui.box(30, 30, 330, ui.h - 60, {.02f, .04f, .08f}, .7f);
            ui.box(30, 30, 420, 66, {.07f, .075f, .09f}, .9f);
            ui.box(30, 94, 420, 3, {.96f, .2f, .26f}, 1);
            ui.box(30, 30, 5, ui.h - 60, {.96f, .2f, .26f}, 1);
            ui.text(55, 42, "AERO-CRASH", 4.2f);
            ui.text(57, 80, "FLIGHT AND CRASH SIMULATOR", 1.2f, {.16f, .92f, .55f});
            if (!variantName.empty()) {
                ui.text(ui.w - 260, 398, "FAMILY VARIANT", 1.6f, {.96f, .2f, .26f});
                if (ui.button(ui.w - 290, 421, 260, variantName + "   >", false)) { ++picked[choice]; select(choice); }
            }
            ui.text(390, 42, "v41", 2);
            ui.text(55, 105, "AIRCRAFT", 2, {.5f, .75f, 1});
            for (int i = 0; i < 10; ++i)
                {
                    static const char* names[10] = {"Boeing 737-800", "Airbus A320-200", "Boeing 777-300", "Boeing 747-400", "Airbus A380-800",
                        "ATR 42-600", "Boeing 787-8", "Airbus A330-300", "Boeing 757-200", "Bombardier CRJ900"};
                    if (ui.button(55 + (i % 2) * 194.f, 130 + (i / 2) * 40.f, 188, names[i], i == choice) && i != choice) select(i);
                }
            const ac::Spec& info = ac::FLEET[choice];
            static const char* full[10] = {"Boeing 737-800 Next Generation", "Airbus A320-200", "Boeing 777-300 \"Triple Seven\"",
                "Boeing 747-400 Jumbo Jet", "Airbus A380-800 Superjumbo", "Avions de Transport Regional 42-600", "Boeing 787-8 Dreamliner",
                "Airbus A330-300", "Boeing 757-200", "Bombardier Canadair Regional Jet 900"};
            ui.text(55, 335, full[choice], 1.8f);
            char specs[120];
            std::snprintf(specs, sizeof specs, "MTOW %.0f t   span %.1f m   %d engines", info.mtow / 1000, info.span, info.engines);
            ui.text(55, 362, specs, 1.3f);
            ui.text(55, 376, ac::deckName(info.id), 1.05f);
            ui.text(55, 385, "START", 2, {.5f, .75f, 1});
            const char* starts[] = {"Runway", "Final", "In air", "Gate"};
            for (int i = 0; i < 4; ++i)
                if (ui.button(55 + i * 71.f, 410, 68, starts[i], start == i + 1)) reset(i + 1);
            const char* surface = mu > 0.5 ? "Surface: dry" : (mu > 0.2 ? "Surface: wet" : "Surface: ice");
            if (ui.button(55, 460, 280, surface, false)) mu = mu > 0.5 ? 0.45 : (mu > 0.2 ? 0.1 : 0.8);
            ui.text(ui.w - 290, 14, "DESTINATIONS", 1.6f, {.16f, .92f, .55f});
            static const glm::vec3 air[8] = {{.35f,.62f,.95f}, {.2f,.75f,.95f}, {.5f,.7f,.9f}, {.95f,.45f,.3f}, {.75f,.85f,.95f}, {.6f,.65f,.85f}, {.3f,.35f,.6f}, {.95f,.6f,.35f}};
            static const glm::vec3 land[8] = {{.3f,.55f,.2f}, {.05f,.4f,.6f}, {.25f,.4f,.25f}, {.6f,.4f,.2f}, {.9f,.93f,.97f}, {.85f,.4f,.08f}, {.2f,.2f,.25f}, {.65f,.22f,.1f}};
            for (int i = 0; i < 8; ++i) { // each destination gets a little postcard
                const float x = ui.w - 290, y = 40 + i * 43.f;
                if (ui.button(x + 56, y, 204, ac::MAPS[i], world.map == i)) { world.map = i; reset(start); }
                ui.box(x, y, 50, 22, air[i], 1);
                ui.box(x, y + 22, 50, 12, land[i], 1);
                ui.disc(x + 37, y + 9, 5, {1, .95f, .85f});
                ui.tri({x, y + 24}, {x + 16, y + 11}, {x + 32, y + 24}, land[i] * .75f);
            }
            {   // living header: rolling runway lights, blinking nav lights, a plane crossing the title bar
                const float t = float(glfwGetTime());
                for (int i = 0; i < 12; ++i) ui.box(34 + std::fmod(i * 35.f + t * 60, 405.f), 98, 16, 3, {1, 1, 1}, .75f);
                const bool blink = std::fmod(t, 1.f) < .5f;
                ui.disc(422, 80, 5, blink ? glm::vec3(1, .15f, .2f) : glm::vec3(.3f, .05f, .07f));
                ui.disc(438, 80, 5, blink ? glm::vec3(.05f, .25f, .14f) : glm::vec3(.2f, 1, .55f));
                const float px = 40 + std::fmod(t * 90, 370.f), py = 17 + 3 * std::sin(t * 2);
                ui.box(px - 50, py - 1, 36, 2, {1, 1, 1}, .35f);
                ui.tri({px + 14, py}, {px - 14, py - 3}, {px - 14, py + 3}, {1, 1, 1});
                ui.tri({px + 2, py}, {px - 9, py - 12}, {px - 5, py}, {.96f, .2f, .26f});
                ui.tri({px + 2, py}, {px - 9, py + 12}, {px - 5, py}, {.96f, .2f, .26f});
                const float glow = 4 + 3 * std::sin(t * 4); // pulsing take-off button
                ui.box(55 - glow, 520 - glow, 280 + glow * 2, 34 + glow * 2, {.96f, .2f, .26f}, .3f);
            }
            if (ui.button(55, 520, 280, "FLY", true) || pressed(GLFW_KEY_ENTER)) {
                reset(start);
                menu = false;
                acc = 0;
            }
            ui.text(55, 575, "Arrows pitch/roll   W/S throttle\nA/D rudder   P park brake\nB brake  G gear  N flaps  F failures\n"
                             "M mouse  X break  R restart\nC camera  drag look  scroll zoom\nCtrl+scroll zooms in mouse mode\nESC menu", 1.6f);
            target = frame.centroid();
            eye = target + orbit(0.6);
            eye.y = std::max(eye.y, 2.0);
            // shift the view so the aircraft sits to the right of the panel
            target += glm::normalize(glm::cross(ac::V3(0, 1, 0), target - eye)) * (14.0 * k);
        } else {
            if (pressed(GLFW_KEY_ESCAPE)) { menu = true; reset(start == 3 ? 1 : start); }
            if (pressed(GLFW_KEY_R)) reset(start);
            if (pressed(GLFW_KEY_F)) panel = !panel;
            if (pressed(GLFW_KEY_P)) parked = !parked;
            if (pressed(GLFW_KEY_G) && !failed[16] && !gear.onGround()) gear.down = !gear.down;
            static bool reverseOn = false, speedbrake = false, autopilot = false, autobrake = false;
            static double holdAlt = 0;
            if (flightTime < .2) reverseOn = speedbrake = autopilot = autobrake = false; // fresh flight
            if (pressed(GLFW_KEY_T)) reverseOn = !reverseOn;
            if (pressed(GLFW_KEY_Z)) speedbrake = !speedbrake;
            if (pressed(GLFW_KEY_U)) autobrake = !autobrake;
            if (pressed(GLFW_KEY_O)) { autopilot = !autopilot; holdAlt = body.s.pos.y; }
            if (key(GLFW_KEY_9)) ctl.trim = std::max(-1.0, ctl.trim - .4 * (1.0 / 60));
            if (key(GLFW_KEY_0)) ctl.trim = std::min(1.0, ctl.trim + .4 * (1.0 / 60));
            auto toward = [&](double v, double goal, double rate) { return v + std::clamp(goal - v, -rate * (1.0 / 60), rate * (1.0 / 60)); };
            ctl.reverse = toward(ctl.reverse, reverseOn && gear.onGround() && !frame.wrecked ? 1.0 : 0.0, .6);
            ctl.spoiler = toward(ctl.spoiler, speedbrake ? 1.0 : 0.0, 1.2);
            {
                char t[200];
                std::snprintf(t, sizeof t, "REV %s (T)  SPOILERS %s (Z)  AP %s (O)  AUTOBRAKE %s (U)  TRIM %+.2f (9/0)", reverseOn ? "ON" : "off",
                              speedbrake ? "ON" : "off", autopilot ? "ON" : "off", autobrake ? "ON" : "off", ctl.trim);
                ui.text(20, ui.h - 218, t, 1.6f);
            }
            if (pressed(GLFW_KEY_N)) ctl.flaps = ctl.flaps >= 1.0 ? 0.0 : ctl.flaps + 0.5;
            if (pressed(GLFW_KEY_E)) ctl.leftEngineFailed = !ctl.leftEngineFailed;
            if (pressed(GLFW_KEY_SPACE)) paused = !paused;
            if (pressed(GLFW_KEY_M)) { mouse = !mouse; glfwSetCursorPos(win, ww / 2.0, wh / 2.0); mx = ww / 2.0; my = wh / 2.0; }
            if (pressed(GLFW_KEY_X) && !frame.wrecked) { frame.snapWings(); crash(); }
            if (pressed(GLFW_KEY_V) && record.size() > 30) { // replay
                const auto saved = record; const auto talk = cvr; const bool crashed = recordedCrash;
                const double ox = ac::terrain.ox, oz = ac::terrain.oz; // replay over the same ground
                reset(start);
                ac::terrain.ox = ox; ac::terrain.oz = oz;
                record = saved; cvr = talk; recordedCrash = crashed; replaying = true; play = 0; parked = false;
            }
            if (leaveReplay) { leaveReplay = false; reset(start); }
            if (seekTo >= 0 && replaying) { // jump on the timeline
                const auto saved = record; const auto talk = cvr; const bool crashed = recordedCrash;
                const double ox = ac::terrain.ox, oz = ac::terrain.oz;
                reset(start);
                ac::terrain.ox = ox; ac::terrain.oz = oz;
                record = saved; cvr = talk; recordedCrash = crashed; replaying = true; parked = false;
                play = std::min<size_t>(seekTo, record.empty() ? 0 : record.size() - 1);
                if (!record.empty()) { body.s = record[play]; frame.follow(body.s, 1, 1.0 / 240); }
            }
            seekTo = -1;
            // keyboard alternative to dragging: J L I K look, - = zoom
            yaw += axis(GLFW_KEY_L, GLFW_KEY_J) * elapsed * 1.6;
            tilt = std::clamp(tilt + axis(GLFW_KEY_I, GLFW_KEY_K) * elapsed, -0.05, 1.45);
            zoom = std::clamp(zoom * std::pow(2.5, axis(GLFW_KEY_MINUS, GLFW_KEY_EQUAL) * elapsed), 0.3, 6.0);
            ctl.elevator = axis(GLFW_KEY_DOWN, GLFW_KEY_UP);
            ctl.aileron = axis(GLFW_KEY_RIGHT, GLFW_KEY_LEFT);
            ctl.rudder = axis(GLFW_KEY_D, GLFW_KEY_A);
            ctl.throttle = std::clamp(ctl.throttle + axis(GLFW_KEY_W, GLFW_KEY_S) * elapsed * 0.4, 0.0, 1.0);
            brake = (parked || key(GLFW_KEY_B)) ? 1.0 : 0.0;
            if (autobrake && gear.onGround() && ctl.throttle < .15) brake = std::max(brake, .6);
            if (autopilot && !gear.onGround()) { // holds height and keeps the wings level
                ctl.elevator = std::clamp((holdAlt - body.s.pos.y) * .004 - body.s.vel.y * .05, -.5, .5);
                ctl.aileron = std::clamp((body.s.att * ac::V3(0, 0, 1)).y * 2.0, -.5, .5);
            }
            if (mouse) {
                const double range = wh * 0.35;
                stick = glm::vec2(std::clamp((mx - ww / 2.0) / range, -1.0, 1.0), std::clamp((my - wh / 2.0) / range, -1.0, 1.0));
                ctl.aileron = std::clamp(ctl.aileron + stick.x, -1.0, 1.0);
                ctl.elevator = std::clamp(ctl.elevator + stick.y, -1.0, 1.0);
                ctl.throttle = std::clamp(ctl.throttle + wheelTurns * 0.05, 0.0, 1.0);
                if (down) brake = 1.0;
            }
            if (!paused) acc += elapsed;
            for (; acc >= DT; acc -= DT) {
                flightTime += DT;
                if (!frame.wrecked && !replaying)
                    radio.tick(flightTime, glm::length(body.s.vel) * 1.94384, (body.s.pos.y - ac::terrain.height(body.s.pos.x, body.s.pos.z) - 4.3 * frame.scale) * 3.28084,
                               body.s.vel.y * 196.85, gear.onGround(), gear.down, ctl.throttle);
                fx.update(DT, frame);
                world.update(DT, frame.centroid(), fx);
                if (frame.wrecked) { frame.step(DT); world.collide(frame, fx); continue; }
                if (push > 0) { // the tug moves the aircraft, not the engines
                    push -= 1.8 * DT;
                    body.s.pos -= body.s.att * ac::V3(1.8 * DT, 0, 0);
                    body.s.vel = ac::V3(0);
                    frame.follow(body.s, 1, DT);
                    continue;
                }
                if (replaying) {
                    tick += DT;
                    if (play < record.size()) {
                        body.s = record[play];
                        if (tick >= 1.0 / 30) { tick = 0; ++play; }
                        frame.follow(body.s, 1, DT);
                    } else if (recordedCrash) crash();
                    continue;
                }
                // ---- active failures modify what the pilot commands ----
                auto since = [&](int i) { return flightTime - failTime[i]; };
                ac::Controls c = ctl;
                double brk = brake;
                if (failed[6]) c.throttle = .6;
                if (failed[7]) c.elevator = .25;
                if (failed[8]) c.aileron = .25;
                if (failed[9]) c.rudder = 0;
                if (failed[10]) c.rudder = 1;
                if (failed[11]) c.elevator *= .3;
                if (failed[12]) c.trim = -std::min(since(12) * .08, 1.0);
                if (failed[13]) c.flaps = .5;
                if (failed[17]) brk = 0;
                if (failed[18]) { c.elevator *= .25; c.aileron *= .25; c.rudder *= .25; }
                if (failed[23]) gear.broken[0] = true;
                plane.updateEngines(DT, c);
                for (int e = 0; e < 2; ++e)
                    if (!engineOn[e]) plane.spool[e] = 0;
                for (int e = 0; e < 2; ++e) {
                    if (failed[e] || failed[2] || (failed[3 + e] && since(3 + e) > 25) || (failed[22] && since(22) > 60))
                        plane.spool[e] *= 1 - DT * .8;
                    if (failed[3 + e] && ac::Effects::rnd(0, 1) < DT * 25) {
                        const ac::V3 at = body.s.pos + body.s.att * (ac::V3(0, -2, e ? 5 : -5) * frame.scale);
                        fx.add(ac::Kind::Fire, at, body.s.vel * .7, .5, 1.6);
                        fx.add(ac::Kind::Smoke, at, body.s.vel * .4, 3, 2);
                    }
                    if (failed[19 + e]) plane.health[e] = .65;
                }
                if (failed[5] && std::fmod(since(5), 2.0) < .5) plane.spool[0] *= 1 - DT * 4;
                body.step(DT, [&](const ac::State& s) {
                    ac::Loads L = plane.loads(s, c);
                    gear.add(L, s, c.rudder, brk, mu);
                    const double v = glm::length(s.vel), q = .6 * v * v, size = ac::FLEET[choice].area, k = frame.scale;
                    const ac::V3 drag = glm::conjugate(s.att) * s.vel * (v > 1 ? -q * size / v : 0.0);
                    if (failed[14]) L.momentBody.x += q * size * k * .25;
                    if (failed[15]) { L.forceBody += drag * .05; L.forceBody.y -= q * size * .15; }
                    if (failed[21]) { L.forceBody += drag * .02; L.momentBody.y += q * size * k * .12; }
                    return L;
                });
                gear.update(DT, body.s, brk, mu);
                frame.follow(body.s, body.loadFactor, DT);
                if ((tick += DT) >= 1.0 / 30) {
                    tick = 0;
                    record.push_back(body.s);
                    if (record.size() > 3600) record.erase(record.begin());
                }
                {
                    const double agl = body.s.pos.y - ac::terrain.height(body.s.pos.x, body.s.pos.z);
                    const ac::V3 va = glm::conjugate(body.s.att) * body.s.vel, rt = body.s.att * ac::V3(0, 0, 1);
                    const ac::V3 ahead = body.s.pos + body.s.vel * 12.0;
                    if (!gear.onGround() && va.x > 20 && std::atan2(-va.y, va.x) > ac::rad(14)) warn(0, "STALL");
                    else if (body.s.vel.y < -18 && agl < 350) warn(1, "PULL UP");
                    else if (body.s.vel.y < -9 && agl < 250) warn(2, "SINK RATE");
                    else if (agl > 40 && ac::terrain.height(ahead.x, ahead.z) > ahead.y - 30) warn(3, "TERRAIN");
                    else if (std::abs(rt.y) > .7) warn(4, "BANK ANGLE");
                    else if (glm::length(body.s.vel) > 180) warn(5, "OVERSPEED");
                }
                // A wing strike damages that side and you keep flying; anything worse is a crash
                int struck = world.collide(frame, fx);
                double tailDepth = 0;
                bool other = false;
                for (const auto& n : frame.nodes) {
                    const double depth = ac::terrain.height(n.pos.x, n.pos.z) - n.pos.y;
                    if (depth < 0) continue;
                    if (n.rest.x / frame.scale < -8 && std::abs(n.rest.z / frame.scale) < 4) tailDepth = std::max(tailDepth, depth);
                    else other = true;
                }
                if (tailDepth > 0 && !other && body.s.vel.y > -5) {
                    body.s.pos.y += tailDepth;
                    body.s.vel.y = std::max(body.s.vel.y, 0.0);
                    body.s.omega.z = std::min(body.s.omega.z, -0.01);
                    const ac::V3 at = body.s.pos + body.s.att * (ac::V3(-14, -1.9, 0) * frame.scale);
                    for (int i = 0; i < 2; ++i)
                        fx.add(ac::Kind::Fire, at + ac::Effects::spray(.4), body.s.vel * .6 + ac::Effects::spray(7), .25, .3);
                    if (ac::Effects::rnd(0, 1) < .15) fx.add(ac::Kind::Smoke, at, ac::Effects::spray(3), 2, 1.4);
                    ac::terrain.add(at.x, at.z, 1.2, .08);
                    if (flightTime - scrape > 3) {
                        radio.tailstrike();
                        notify("TAIL STRIKE");
                        audio.request = 6;
                    }
                    scrape = flightTime;
                    frame.follow(body.s, body.loadFactor, 0);
                }
                for (const auto& n : frame.nodes)
                    if (n.pos.y < ac::terrain.height(n.pos.x, n.pos.z) - .01) {
                        const double z = n.rest.z / frame.scale;
                        if (std::abs(z) < 8 || body.s.vel.y < -6) { struck = 0; break; }
                        struck = z < 0 ? 1 : 2;
                    }
                const bool broke = frame.overstressed(body.loadFactor);
                if (struck > 0 && plane.health[struck - 1] == 1) {
                    plane.health[struck - 1] = 0.65;
                    say(struck == 1 ? "LEFT WING DAMAGE, ENGINE FAIL" : "RIGHT WING DAMAGE, ENGINE FAIL");
                    fx.hits.push_back({frame.nodes[0].pos + body.s.att * ac::V3(-20, 0, struck == 1 ? -14 : 14) * frame.scale, body.s.vel, 9, ac::CENTER});
                    audio.boom = 0.5f;
                    body.s.vel.y = std::max(body.s.vel.y, 4.0);
                }
                if (broke) frame.snapWings();
                if (broke || struck == 0) crash();
            }
            target = frame.wrecked ? frame.centroid() : body.s.pos;
            ac::V3 fwd = body.s.att * ac::V3(1, 0, 0);
            fwd.y = 0;
            fwd = glm::length(fwd) > 1e-3 ? glm::normalize(fwd) : ac::V3(1, 0, 0);
            if (pressed(GLFW_KEY_C)) { camera = (camera + 1) % 4; yaw = 0; tilt = 0.22; zoom = 1.0; }
            const double heading = std::atan2(fwd.z, fwd.x);
            eye = target + orbit(heading + ac::PI);
            if ((camera == 1 || camera == 2) && !frame.wrecked) {
                // fixed to the airframe; dragging turns the head
                const ac::V3 seat = camera == 1 ? ac::V3(20.5, 1.6, 0) : ac::V3(6, 2.5, 19);
                const double a = yaw + (camera == 2 ? -0.35 : 0.0), e = 0.22 - tilt - (camera == 2 ? 0.12 : 0.15);
                eye = body.s.pos + body.s.att * (seat * k);
                target = eye + body.s.att * ac::V3(std::cos(a) * std::cos(e), std::sin(e), std::sin(a) * std::cos(e)) * 100.0;
                camUp = body.s.att * ac::V3(0, 1, 0);
                if (camera == 1) {
                    head = ac::V3(std::cos(a) * std::cos(e), std::sin(e), std::sin(a) * std::cos(e));
                    deck = ac::buildCockpit(ac::FLEET[choice], body.s, ctl, gear.down);
                }
            } else if (camera == 3) { // control tower beside the runway, zoom narrows in
                eye = ac::V3(600, 45, 220);
                target = frame.wrecked ? frame.centroid() : body.s.pos;
                const ac::V3 to = target - eye;
                eye = target - to * std::min(1.0, zoom * 0.5);
            }
            eye.y = std::max(eye.y, 2.0);

            // Flight display
            if (replaying && record.size() > 1) {
                const float x = ui.w / 2 - 350, y = 70, len = 700, done = float(std::min(play, record.size())) / record.size();
                ui.text(x, y - 26, "REPLAY  " + std::to_string(play / 30) + "s / " + std::to_string(record.size() / 30) + "s   click the bar to jump", 2, {.16f, .92f, .55f});
                ui.box(x, y, len, 16, {.1f, .1f, .12f}, .9f);
                ui.box(x, y, len * done, 16, {.96f, .2f, .26f}, 1);
                if (ui.button(x + len + 14, y - 8, 170, "EXIT REPLAY", false)) leaveReplay = true;
                double cx, cy; int ww2, wh2;
                glfwGetCursorPos(win, &cx, &cy); glfwGetWindowSize(win, &ww2, &wh2);
                const float ux = float(cx) * ui.w / ww2, uy = float(cy) * ui.h / wh2;
                static bool held = false;
                const bool press = glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
                if (press && !held && ux >= x && ux <= x + len && uy >= y - 6 && uy <= y + 22) seekTo = int((ux - x) / len * record.size());
                held = press;
            }
            if (!frame.wrecked && !replaying && !gear.onGround()) {
                if (ui.button(20, 90, 190, "MAYDAY (Q)", false) || pressed(GLFW_KEY_Q)) { // crew do not know the cause
                    static const char* calls[] = {"Mayday mayday mayday, something is very wrong, standby!", "Mayday! We heard a bang, I don't know what it was!",
                        "Mayday mayday, we are having control problems, we need the runway!", "Mayday, mayday... she's not responding, we're coming down!"};
                    radio.say("CAPT", calls[std::rand() % 4]);
                    notify("MAYDAY DECLARED");
                    maydayCall = true;
                }
            }
            for (size_t i = cvr.size() > 4 ? cvr.size() - 4 : 0, row = 0; i < cvr.size(); ++i, ++row)
                ui.text(20, 90 + row * 20.f, "CVR " + cvr[i], 1.7f);
            ui.text(20, ui.h - 172, "V replay   FDR log saves on crash   J L I K look   - = zoom", 1.5f);
            const ac::V3 nose = body.s.att * ac::V3(1, 0, 0), right = body.s.att * ac::V3(0, 0, 1), up = body.s.att * ac::V3(0, 1, 0);
            const double pitch = std::asin(std::clamp(nose.y, -1.0, 1.0)) * 180 / ac::PI;
            const double roll = std::atan2(-right.y, up.y);
            const int hdg = (int(std::atan2(nose.z, nose.x) * 180 / ac::PI) + 450) % 360;
            char t[256];
            if (glfwGetTime() < noteUntil) {
                ui.box(ui.w / 2 - 190, 100, 380, 40, {.75f, .12f, .08f}, .85f);
                ui.text(ui.w / 2 - 175, 112, note);
            }
            if (panel) {
                ui.box(ui.w - 560, 20, 540, 455, {.02f, .04f, .08f}, .88f);
                ui.text(ui.w - 545, 32, "FAILURES  (F closes, click to toggle)", 2);
                static const char* tabs[] = {"ENGINES", "CONTROLS", "GEAR", "STRUCTURE"};
                static const std::vector<int> groups[] = {{0, 1, 2, 3, 4, 5, 6, 22}, {7, 8, 9, 10, 11, 12, 13, 14, 15, 18}, {16, 17, 23}, {19, 20, 21, 24}};
                for (int g = 0; g < 4; ++g)
                    if (ui.button(ui.w - 545 + g * 130.f, 62, 124, tabs[g], failTab == g)) failTab = g;
                if (failTab == 3 && !frame.wrecked) { // fuselage detachment
                    if (ui.button(ui.w - 545, 300, 252, "Tail section detaches", false)) { frame.detach(-9 * frame.scale); crash(); }
                    if (ui.button(ui.w - 283, 300, 252, "Nose section detaches", false)) { frame.detach(9 * frame.scale); crash(); }
                }
                for (size_t n = 0; n < groups[failTab].size(); ++n) {
                    const int i = groups[failTab][n];
                    const float x = ui.w - 545 + (n % 2) * 262.f, y = 102 + (n / 2) * 34.f;
                    const bool hit = ui.button(x, y, 252, "", failed[i]);
                    ui.text(x + 8, y + 10, ac::FAILURES[i], 1.5f);
                    if (!hit) continue;
                    failed[i] = !failed[i];
                    failTime[i] = flightTime;
                    if (!failed[i] && (i == 19 || i == 20)) plane.health[i - 19] = 1;
                    notify(std::string(failed[i] ? "FAILURE: " : "CLEARED: ") + ac::FAILURES[i]);
                    say(note);
                    if (failed[i]) radio.failure(i, ac::FAILURES[i]);
                    if (failed[i]) audio.request = 6;
                }
            }
            if (!power) ui.text(20, ui.h - 40, "AIRCRAFT COLD AND DARK", 2, {.16f, .92f, .55f});
            if (start == 4 && !(engineOn[0] && engineOn[1])) {
                ui.box(20, 190, 270, 190, {.02f, .04f, .08f}, .85f);
                ui.text(32, 200, "COLD START CHECKLIST", 1.8f);
                if (ui.button(32, 225, 245, "1. Battery ON", power)) power = true;
                if (ui.button(32, 262, 245, "2. APU START", apu) && power) apu = true;
                if (ui.button(32, 299, 245, "3. Engine 1 START", engineOn[0]) && apu) engineOn[0] = true;
                if (ui.button(32, 336, 245, "4. Engine 2 START", engineOn[1]) && apu) engineOn[1] = true;
            }
            if (frame.wrecked) {
                if (ui.button(ui.w / 2 - 190, ui.h - 110, 185, "VIEW FDR", viewer == 1)) viewer = viewer == 1 ? 0 : 1;
                if (ui.button(ui.w / 2 + 200, ui.h - 110, 185, "FDR GRAPHS", viewer == 3)) viewer = viewer == 3 ? 0 : 3;
                if (ui.button(ui.w / 2 + 5, ui.h - 110, 185, "VIEW CVR", viewer == 2)) viewer = viewer == 2 ? 0 : 2;
            }
            if (viewer) {
                const float x0 = ui.w / 2 - 360, y0 = 160;
                if (viewer != 1) ui.box(x0, y0, 720, 400, {.02f, .03f, .06f}, .93f);
                if (viewer == 2) {
                    ui.text(x0 + 15, y0 + 12, "COCKPIT VOICE RECORDER", 2);
                    if (ui.button(x0 + 500, y0 + 6, 100, "PLAY", ac::voicesPlaying())) ac::playVoices(cvr);
                    if (ui.button(x0 + 610, y0 + 6, 95, "STOP", false)) ac::stopVoices();
                    for (size_t i = cvr.size() > 17 ? cvr.size() - 17 : 0, row = 0; i < cvr.size(); ++i, ++row)
                        ui.text(x0 + 15, y0 + 45 + row * 20.f, cvr[i], 1.6f);
                } else if (viewer == 1) {
                    people.draw(ui, ui.w / 2 - 480, 110);
                } else {
                    ui.text(x0 + 15, y0 + 12, "FLIGHT DATA RECORDER - last 60 s", 2);
                    const size_t n = std::min<size_t>(record.size(), 1800), first = record.size() - n;
                    const char* names[3] = {"ALTITUDE ft", "AIRSPEED kt", "VERTICAL SPEED fpm"};
                    for (int g = 0; g < 3 && n > 3; ++g) {
                        auto value = [&](size_t i) {
                            const ac::State& r = record[first + i];
                            return g == 0 ? r.pos.y * 3.28084 : (g == 1 ? glm::length(r.vel) * 1.94384 : r.vel.y * 196.85);
                        };
                        double lo = value(0), hi = value(0);
                        for (size_t i = 1; i < n; ++i) { lo = std::min(lo, value(i)); hi = std::max(hi, value(i)); }
                        const float top = y0 + 55 + g * 115.f;
                        char label[80];
                        std::snprintf(label, sizeof label, "%s   min %.0f   max %.0f", names[g], lo, hi);
                        ui.text(x0 + 15, top - 12, label, 1.4f);
                        for (size_t i = 0; i < n; i += 4)
                            ui.box(x0 + 15 + 690.f * i / n, top + 90 - float((value(i) - lo) / std::max(hi - lo, 1.0)) * 85, 2.5f, 2.5f,
                                   g == 0 ? glm::vec3(.3f, .9f, 1) : (g == 1 ? glm::vec3(.4f, 1, .4f) : glm::vec3(1, .7f, .2f)), 1);
                    }
                }
            }
            if (power && !failed[24] && (camera != 1 || frame.wrecked)) { // the cockpit has its own instruments
            ui.box(20, ui.h - 150, 420, 130, {.02f, .04f, .08f}, .75f);
            std::snprintf(t, sizeof t, "SPEED %4.0f kt     ALT %6.0f ft\nV/S %6.0f fpm    HDG %03d\nTHR %3.0f%%   FLAPS %3.0f%%   G %.1f\nGEAR %s   %s",
                          glm::length(body.s.vel) * 1.94384, body.s.pos.y * 3.28084, body.s.vel.y * 196.85, hdg,
                          ctl.throttle * 100, ctl.flaps * 100, body.loadFactor, gear.down ? "DOWN" : "UP", parked ? "PARK BRAKE (P)" : "");
            ui.text(35, ui.h - 135, t);
            ui.text(20, 20, std::string("CAMERA: ") + cameras[camera] + "  (C)  drag to look, scroll to zoom", 2);
            // attitude indicator
            const glm::vec2 mid(ui.w - 120, ui.h - 120);
            const float rad = 95;
            ui.box(mid.x - rad - 9, mid.y - rad - 9, 2 * rad + 18, 2 * rad + 18, {.22f, .23f, .25f}, 1);
            ui.box(mid.x - rad - 3, mid.y - rad - 3, 2 * rad + 6, 2 * rad + 6, {.015f, .015f, .015f}, 1);
            ac::drawAttitude(pitch, roll,
                [&](glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec3 col, int) {
                    ui.quad({mid + a * rad, mid + b * rad, mid + c * rad, mid + c * rad}, col, 1);
                },
                [&](glm::vec2 p, const std::string& str, int) {
                    const glm::vec2 q = mid + p * rad;
                    if (std::abs(p.x) < .85f && std::abs(p.y) < .7f) ui.text(q.x - str.size() * 4.f, q.y - 5, str, 1.3f);
                });
            }
            if (pressed(GLFW_KEY_H)) help = !help;
            if (frame.wrecked) {
                if (ui.button(ui.w / 2 - 190, ui.h - 150, 285, "CRASH REPORT (Tab)", report) || pressed(GLFW_KEY_TAB)) report = !report;
                if (ui.button(ui.w / 2 + 100, ui.h - 150, 285, "EVACUATE", life.out > 0)) life.evacuate(frame.centroid(), people.count[1] + people.count[2]);
                if (life.out) ui.text(ui.w / 2 - 190, ui.h - 172, "Out of the wreck: " + std::to_string(life.out) + " of " + std::to_string(life.out + life.toLeave), 2);
            }
            if (report && frame.wrecked) {
                const float x = ui.w / 2 - 430, y = 90;
                ui.box(x, y, 860, 450, {.03f, .04f, .06f}, .96f);
                ui.text(x + 20, y + 18, crashSink > 30 ? "Unsurvivable impact" : (crashSink > 10 ? "Severe crash" : "Hard crash"), 3.2f);
                char t[260];
                std::snprintf(t, sizeof t, "IMPACT SPEED  %.0f knots\nCOMING DOWN AT  %.0f ft/min\nFIRE  %s\n\nUNHURT  %d\nHURT  %d\nDIED  %d",
                              crashSpeed * 1.944, crashSink * 196.9, fx.burning > 0 ? "yes" : "no", people.count[1], people.count[2], people.count[3]);
                ui.text(x + 20, y + 70, t, 1.9f);
                ui.text(x + 440, y + 70, crashType, 1.9f, {.16f, .92f, .55f});
                ui.text(x + 20, y + 225, "LAST ENTRIES ON THE RECORDER", 1.8f, {.16f, .92f, .55f});
                for (size_t i = cvr.size() > 9 ? cvr.size() - 9 : 0, row = 0; i < cvr.size(); ++i, ++row) ui.text(x + 20, y + 252 + row * 20.f, cvr[i], 1.5f);
                if (ui.button(x + 740, y + 14, 100, "CLOSE", false)) report = false;
            }
            if (help) {
                ui.box(ui.w / 2 - 300, 120, 600, 390, {.03f, .04f, .06f}, .96f);
                ui.text(ui.w / 2 - 275, 140, "CONTROLS  (H closes)\n\nArrows  pitch and roll\nW / S  throttle\nA / D  rudder\nB  brake    P  park brake\nG  gear    N  flaps\nE  left engine fail    F  failures\nX  break up    V  replay\nC  camera    drag look    scroll zoom\nJ L I K  look    - =  zoom\nM  mouse flying    Space  pause\nT reverse   Z spoilers   O autopilot\nU autobrake   9 0 trim\n[ ] wind  , . wind direction\nTab crash report    R  restart    Esc  menu", 1.9f);
            }
            if (frame.wrecked) ui.text(ui.w / 2 - 190, ui.h - 60, "CRASHED - R restart, ESC menu", 2.5f);
        }
        eye.y = std::max(eye.y, ac::terrain.height(eye.x, eye.z) + 2.0);
        for (const auto& b : world.city.blocks) // keep the camera out of buildings
            if (eye.x > b.origin.x - 2 && eye.z > b.origin.z - 2 && eye.x < b.origin.x + b.nx * b.cell.x + 2 && eye.z < b.origin.z + b.nz * b.cell.z + 2)
                eye.y = std::max(eye.y, b.top() + 4);
        wheelTurns = 0;
        // gear animation, traffic, helicopter, dummies and scenery
        const double frameTime = menu || !paused ? elapsed : 0.0;
        gearExt = std::clamp(gearExt + (gear.down ? 1 : -1) * frameTime / 4.0, 0.0, 1.0);
        if (gear.onGround()) wheelSpin += glm::length(body.s.vel) / .6 * frameTime;
        if (!frame.wrecked) { ac::charLevel = 0; report = false; crashClock = 0; crashSpeed = glm::length(body.s.vel); crashSink = std::max(-body.s.vel.y, 0.0); }
        else {
            crashClock += frameTime;
            if (!fx.hits.empty()) lastHit = {fx.hits.front()};
            if (fx.burning > 0) {
                ac::charLevel = std::min(1.0, ac::charLevel + frameTime / 60.0);
                if ((nextSmoke -= frameTime) <= 0) { nextSmoke = .18; fx.add(ac::Kind::Smoke, frame.centroid() + ac::Effects::spray(4), ac::V3(1.5, 9, .5), 9, 3.5); }
                // burnt structure keeps giving way
                if (crashClock < 45 && (nextBreak -= frameTime) <= 0 && !lastHit.empty()) {
                    nextBreak = 4; auto hit = lastHit.front(); hit.pos = frame.nodes[std::rand() % frame.nodes.size()].pos; fx.hits.push_back(hit);
                }
            }
        }
        life.update(frameTime, frame.wrecked, frame.centroid(), body.s.vel);
        if (!menu && !frame.wrecked)
            for (auto& t : life.traffic)
                if (t.alive && glm::distance(t.pos, body.s.pos) < 24 * frame.scale + 12) { // collision
                    t.alive = false;
                    for (int i = 0; i < 70; ++i)
                        fx.add(i % 3 ? ac::Kind::Fire : ac::Kind::Metal, t.pos + ac::Effects::spray(8), ac::Effects::spray(22), ac::Effects::rnd(1, 4), ac::Effects::rnd(.6, 4));
                    frame.snapWings();
                    say("MID-AIR COLLISION");
                    crash();
                }
        pen.v.clear();
        pen.eye = eye;
        ac::drawAirport(pen);
        life.map = world.map;
        life.draw(pen);
        if (world.map == 0) ac::drawTraffic(pen, glfwGetTime());
        renderer.traffic.clear();
        for (int i = 0; i < 3; ++i) {
            const auto& t = life.traffic[i];
            if (!t.alive) continue;
            renderer.traffic.push_back({i, t.pos, t.heading});
            if (i > 0 && t.pos.y < 40) { // taxiing and landing aircraft have their gear down
                ac::State g;
                g.pos = t.pos;
                g.att = glm::angleAxis(-t.heading, ac::V3(0, 1, 0));
                ac::drawGear(pen, i == 1 ? "a320" : "b788", g, ac::LandingGear{}, 1, glfwGetTime() * 12);
            }
        }
        for (size_t i = 0; i < world.trucks.size(); ++i) {
            const auto& car = world.cars[i];
            const ac::V3 t = world.trucks[i];
            ac::drawTruck(pen, t, t + ac::V3(std::cos(car.heading), 0, std::sin(car.heading)), flightTime, i < 3 ? 0 : int(i) - 2, car.pitch, car.roll, car.bob);
        }
        for (double x = -300; x < 2700; x += 50) { // service road for the emergency vehicles
            pen.box({x + 25, .03, 100}, {25, .03, 6}, {.12f, .12f, .13f}, ac::Q(1, 0, 0, 0));
            pen.box({x + 10, .07, 100}, {6, .02, .15}, {.85f, .75f, .1f}, ac::Q(1, 0, 0, 0));
        }
        if (!frame.wrecked && deck.empty())
            ac::drawGear(pen, ac::FLEET[choice].id, body.s, gear, gearExt, wheelSpin);
        renderer.props = pen.v;
        renderer.aileron = float(ctl.aileron);
        renderer.elevator = float(ctl.elevator);
        renderer.rudder = float(ctl.rudder);
        renderer.flap += std::clamp(float(ctl.flaps) - renderer.flap, -.01f, .01f);
        renderer.spoiler = float(ctl.spoiler);
        renderer.reverse = float(ctl.reverse);
        audio.cockpit = ac::voicesPlaying();
        audio.bell = !menu && !frame.wrecked && (failed[3] || failed[4]) ? 1.0f : 0.0f;
        audio.horn = !menu && !frame.wrecked && !gear.onGround() && !gear.down && ctl.throttle < .35 && body.s.pos.y < 300 ? 1.0f : 0.0f;
        audio.engine = audio.cockpit || menu || frame.wrecked || !(engineOn[0] || engineOn[1]) ? 0.0f : float((plane.spool[0] + plane.spool[1]) / 2);
        audio.wind = menu ? 0.0f : float(std::min(glm::length(body.s.vel) / 150, 1.0));
        if (!menu) {
            if (key(GLFW_KEY_RIGHT_BRACKET)) ac::windSpeed = std::min(35.0, ac::windSpeed + 8 * frameTime);
            if (key(GLFW_KEY_LEFT_BRACKET)) ac::windSpeed = std::max(0.0, ac::windSpeed - 8 * frameTime);
            if (key(GLFW_KEY_PERIOD)) ac::windDir += 1.2 * frameTime;
            if (key(GLFW_KEY_COMMA)) ac::windDir -= 1.2 * frameTime;
            char t[120];
            std::snprintf(t, sizeof t, "WIND %.0f kt  from %03d   [ ] strength   , . direction", ac::windSpeed * 1.944,
                          (int(std::fmod(ac::windDir * 57.2958 + 270, 360.0)) + 360) % 360);
            ui.text(20, ui.h - 195, t, 1.6f);
        }
        for (auto& p : fx.list)
            if (p.kind == ac::Kind::Smoke) p.pos += ac::V3(std::cos(ac::windDir), 0, std::sin(ac::windDir)) * (ac::windSpeed * frameTime);
        audio.siren = !menu && world.sirens() ? float(std::clamp(1.3 - glm::distance(eye, world.trucks[0]) / 500, .15, 1.0)) : 0.0f;
        if (fx.boom) { audio.boom = 1.0f; fx.boom = false; }
        if (frame.wrecked && life.crashTime > 5 && ac::Effects::rnd(0, 1) < .8) { // helicopter rotor wash
            const double low = ac::terrain.height(life.heli.x, life.heli.z);
            if (life.heli.y - low < 70) {
                const double a = ac::Effects::rnd(0, 6.283);
                const ac::V3 out(std::cos(a), 0, std::sin(a));
                fx.add(ac::Kind::Dust, ac::V3(life.heli.x, low + .5, life.heli.z) + out * 4.0, out * ac::Effects::rnd(9, 18) + ac::V3(0, 1, 0), 1.6, .9);
            }
        }
        {
            struct Spill { ac::V3 at; double size, turn; bool lit; };
            static std::vector<Spill> spills;
            static double leak = 0, spillTime = 0, grinding = 0;
            if (!frame.wrecked) { spills.clear(); spillTime = 0; grinding = 0; }
            else if (!menu) {
                spillTime += frameTime;
                if (spillTime < 25 && (leak -= frameTime) <= 0 && spills.size() < 60 && !frame.nodes.empty()) { // ruptured tanks
                    leak = .4;
                    ac::V3 at = frame.nodes[std::rand() % frame.nodes.size()].pos;
                    at.y = ac::terrain.height(at.x, at.z);
                    spills.push_back({at, .5, ac::Effects::rnd(0, 3), false});
                }
                for (auto& s : spills) {
                    s.size = std::min(3.6, s.size + frameTime * .35);
                    if (!s.lit && fx.burning > 0 && spillTime > 4 && ac::Effects::rnd(0, 1) < frameTime * .04) s.lit = true;
                    if (s.lit && fx.burning > 0 && ac::Effects::rnd(0, 1) < frameTime * 5)
                        fx.add(ac::Kind::Fire, s.at + ac::V3(ac::Effects::rnd(-s.size, s.size), .3, ac::Effects::rnd(-s.size, s.size)), ac::V3(0, 4, 0), .8, 1.3);
                }
            }
            grinding = std::max(0.0, grinding - frameTime * 3);
            if (!menu && !frame.scrapes.empty()) {
                grinding = 1;
                for (const auto& p : frame.scrapes) {
                    fx.add(ac::Kind::Ember, p + ac::V3(0, .15, 0), ac::Effects::spray(9) + ac::V3(0, 5, 0), .7, .12);
                    if (ac::Effects::rnd(0, 1) < .15) fx.add(ac::Kind::Dust, p, ac::Effects::spray(3) + ac::V3(0, 2, 0), 1.2, 1.1);
                }
            }
            audio.scrape = menu ? 0.0f : float(grinding * .5);
            if (frame.snapped) { frame.snapped = false; audio.boom = std::max(audio.boom.load(), .35f); }
            if (world.treeSnapped) { world.treeSnapped = false; audio.boom = std::max(audio.boom.load(), .3f); }
            for (const auto& s : spills) {
                const glm::vec3 wet = s.lit ? glm::vec3(.03f, .02f, .015f) : glm::vec3(.16f, .1f, .035f);
                pen.box(s.at + ac::V3(0, .05, 0), {s.size, .02, s.size * .55}, wet, glm::angleAxis(s.turn, ac::V3(0, 1, 0)));
                pen.box(s.at + ac::V3(0, .06, 0), {s.size * .6, .02, s.size * .8}, wet, glm::angleAxis(s.turn + .9, ac::V3(0, 1, 0)));
            }
        }
        {
            static const char* paint[] = {"factory", "ocean blue", "crimson", "forest", "sunflower", "midnight"};
            if (pressed(GLFW_KEY_Y)) renderer.livery = (renderer.livery + 1) % 6;
            ui.text(20, ui.h - 240, std::string("LIVERY ") + paint[renderer.livery] + " (Y)", 1.6f);
            // spinning fans and propellers
            static double spin = 0;
            const bool prop = std::string(ac::FLEET[choice].id) == "atr42";
            if (!menu) spin += frameTime * (3 + ctl.throttle * 38);
            if (!frame.wrecked)
                for (const auto& f : renderer.fans) {
                    const ac::V3 hub = body.s.pos + body.s.att * ac::V3(f.x, f.y, f.z);
                    const double radius = prop ? f.w * 2.1 : f.w;
                    const int blades = prop ? 6 : 16;
                    for (int b = 0; b < blades; ++b) {
                        const auto q = body.s.att * glm::angleAxis(spin + b * 6.283185 / blades, ac::V3(1, 0, 0));
                        pen.box(hub + q * ac::V3(prop ? .2 : 0, radius * .52, 0), {.04, radius * .48, radius * (prop ? .06 : .09)},
                                b ? glm::vec3(.16f, .17f, .19f) : glm::vec3(.8f), q);
                    }
                    pen.box(hub + body.s.att * ac::V3(.15, 0, 0), {.25, radius * .16, radius * .16}, glm::vec3(.6f, .62f, .65f), body.s.att);
                }
            // a broken gear leg comes off as loose wheels that bounce and roll
            struct Loose { ac::V3 p, v; double roll; };
            static std::vector<Loose> loose;
            static bool was[3]{};
            if (flightTime < .2) { loose.clear(); was[0] = was[1] = was[2] = false; }
            for (int i = 0; i < 3; ++i) {
                if (gear.broken[i] && !was[i] && flightTime > .2) {
                    const ac::V3 at = body.s.pos + body.s.att * gear.wheel(i);
                    for (int n = 0; n < 2; ++n)
                        loose.push_back({at + ac::V3(0, 1, 0), body.s.vel * .8 + ac::Effects::spray(7) + ac::V3(0, 5, 0), 0});
                    for (int n = 0; n < 30; ++n) fx.add(ac::Kind::Ember, at, ac::Effects::spray(12) + ac::V3(0, 6, 0), 1, .15);
                    audio.boom = std::max(audio.boom.load(), .6f);
                }
                was[i] = gear.broken[i];
            }
            for (auto& w : loose) {
                if (!menu) {
                    w.v.y -= 9.8 * frameTime;
                    w.p += w.v * double(frameTime);
                    const double floor = ac::terrain.height(w.p.x, w.p.z) + .55;
                    if (w.p.y < floor) { w.p.y = floor; w.v.y = std::abs(w.v.y) > 2 ? -w.v.y * .45 : 0; w.v.x *= .985; w.v.z *= .985; }
                    w.roll += glm::length(w.v * ac::V3(1, 0, 1)) * frameTime / .55;
                }
                const auto q = glm::angleAxis(std::atan2(-w.v.z, w.v.x), ac::V3(0, 1, 0)) * glm::angleAxis(-w.roll, ac::V3(0, 0, 1));
                for (int n = 0; n < 3; ++n)
                    pen.box(w.p, {.52, .2, .2}, glm::vec3(.05f), q * glm::angleAxis(n * 1.047, ac::V3(0, 0, 1)));
                pen.box(w.p, {.16, .16, .24}, glm::vec3(.7f), q);
            }
        }
        {   // ---- ground operations and air traffic control ----
            static std::string line;
            static double lineLeft = 0, pushWait = 0, jet = 0, stairs = 0, bus = 0, boardClock = 0;
            static bool jetOn = false, stairsOn = false, busOn = false, boarding = false, flown = false, cleared = false;
            static int onBoard = 0;
            auto atc = [&](const std::string& text) { line = "ATC: " + text; lineLeft = 6; radio.say("ATC", text); };
            if (flightTime < .2) { push = pushWait = jet = stairs = bus = lineLeft = 0; jetOn = stairsOn = busOn = boarding = flown = cleared = false; onBoard = 0; }
            const bool live = !menu && !frame.wrecked && !replaying;
            const bool stopped = live && gear.onGround() && glm::length(body.s.vel) < 1.5;
            if (live) {
                const double agl = body.s.pos.y - ac::terrain.height(body.s.pos.x, body.s.pos.z);
                if (!flown && !gear.onGround() && agl > 60) { flown = true; atc("Radar contact. Climb at your discretion."); }
                if (flown && !cleared && gear.down && body.s.vel.y < -2 && agl < 250) { cleared = true; atc("Cleared to land, wind is as displayed."); }
                if (maydayCall) { maydayCall = false; atc("Roger mayday. All runways are yours, emergency crews are standing by."); }
            }
            if (stopped) {
                const float x = 20, y = 130;
                if (ui.button(x, y, 190, "ATC CLEARANCE", false)) atc("Cleared as filed. Wind calm, report ready for taxi.");
                if (ui.button(x, y + 36, 190, "PUSHBACK", push > 0) && push <= 0 && pushWait <= 0) {
                    if (jetOn || stairsOn || boarding) atc("Negative, remove the jetway and stairs first.");
                    else { radio.say("CAPT", "Ground, request pushback."); pushWait = 3; }
                }
                if (ui.button(x, y + 72, 190, "JETWAY", jetOn) && push <= 0) jetOn = !jetOn;
                if (ui.button(x, y + 108, 190, "AIRSTAIRS", stairsOn) && push <= 0) stairsOn = !stairsOn;
                if (ui.button(x, y + 144, 190, "AIRPORT BUS", busOn) && push <= 0) busOn = !busOn;
                if (ui.button(x, y + 180, 190, "BOARD PASSENGERS", boarding)) {
                    if (jet > .99 || stairs > .99) boarding = !boarding;
                    else atc("Boarding needs the jetway or the stairs in place.");
                }
                ui.text(x, y + 220, "ON BOARD " + std::to_string(onBoard) + " / 150", 1.6f);
            } else { jetOn = stairsOn = busOn = boarding = false; }
            if (pushWait > 0 && (pushWait -= frameTime) <= 0) { atc("Pushback approved. Brakes off."); push = 35; parked = false; }
            auto slide = [&](double& v, bool on) { v = std::clamp(v + (on ? .25 : -.4) * frameTime, 0.0, 1.0); };
            slide(jet, jetOn); slide(stairs, stairsOn); slide(bus, busOn);
            const double k = frame.scale;
            const ac::V3 door = body.s.pos + body.s.att * ac::V3(10 * k, -1.0 * k, -2.3 * k);
            const ac::V3 out = body.s.att * ac::V3(0, 0, -1), ahead = body.s.att * ac::V3(1, 0, 0);
            const double ground = ac::terrain.height(door.x, door.z);
            if (jet > 0) {
                const double gap = (1 - jet) * 14;
                pen.box(door + out * (8 + gap), {1.3, 1.3, 7}, {.72f, .75f, .8f}, body.s.att);
                pen.box(door + out * (1.2 + gap), {1.6, 1.5, .4}, {.15f, .15f, .17f}, body.s.att);
                pen.box(ac::V3(0, (ground - door.y) * .5 - .6, 0) + door + out * (13 + gap), {.3, (door.y - ground) * .5 - .5, .3}, {.3f, .3f, .33f}, body.s.att);
            }
            auto wheels = [&](ac::V3 c, double len) {
                for (double a : {-len, len}) pen.box(c + ahead * a + ac::V3(0, .5, 0), {.5, .5, 1.3}, glm::vec3(.05f), body.s.att);
            };
            if (stairs > 0) { // on the rear door
                const ac::V3 rear = door - ahead * (18 * k) + out * ((1 - stairs) * 30);
                for (int n = 0; n < 10; ++n) {
                    const ac::V3 step(rear.x + out.x * (.6 + n * .55), door.y - (door.y - ground - 1.2) * n / 10.0, rear.z + out.z * (.6 + n * .55));
                    pen.box(step, {.9, .12, .32}, glm::vec3(.85f), body.s.att);
                }
                const ac::V3 base = ac::V3(rear.x, ground, rear.z) + out * 3.5;
                pen.box(base + ac::V3(0, .9, 0), {1.1, .45, 2.8}, {.95f, .75f, .05f}, body.s.att);
                wheels(base, .8);
            }
            if (bus > 0) {
                ac::V3 c = door + out * 24 - ahead * (10 + (1 - bus) * 80);
                c.y = ac::terrain.height(c.x, c.z);
                pen.box(c + ac::V3(0, 1.9, 0), {6, 1.3, 1.4}, {.9f, .92f, .95f}, body.s.att);
                pen.box(c + ac::V3(0, 2.3, 0), {5.6, .55, 1.43}, {.1f, .2f, .3f}, body.s.att);
                wheels(c, 4);
            }
            if (boarding && onBoard < 150 && (boardClock += frameTime) > .4) { boardClock = 0; ++onBoard; }
            if (boarding && onBoard < 150) {
                const bool useJet = jet > .99;
                const ac::V3 entry = useJet ? door : door - ahead * (18 * k);
                for (int n = 0; n < 7; ++n) {
                    const double t = std::fmod(flightTime * .12 + n / 7.0, 1.0);
                    ac::V3 at = entry + out * ((1 - t) * (useJet ? 14 : 6));
                    if (!useJet) at.y = ground + 1.2 + (entry.y - ground - 1.2) * t;
                    pen.box(at + ac::V3(0, .35, 0), {.22, .45, .18}, glm::vec3(.2f + n * .1f, .3f, .7f - n * .07f), body.s.att);
                    pen.box(at + ac::V3(0, .98, 0), {.15, .16, .15}, glm::vec3(.8f, .6f, .45f), body.s.att);
                }
                if (onBoard == 149) atc("Boarding complete.");
            }
            if (push > 0) { // tug at the nose gear
                ac::V3 nose = body.s.pos + body.s.att * gear.wheel(0) + ahead * 3.5;
                pen.box(nose + ac::V3(0, .9, 0), {2.2, .6, 1.4}, {.95f, .75f, .05f}, body.s.att);
                pen.box(nose - ahead * 2.4 + ac::V3(0, .5, 0), {1.4, .1, .15}, glm::vec3(.2f), body.s.att);
                wheels(nose, 1.4);
            }
            if (lineLeft > 0 && !menu) { lineLeft -= frameTime; ui.text(ui.w / 2 - 330, 130, line, 1.9f, {.16f, .92f, .55f}); }
        }
        {   // cockpit gauge panel: always in the cockpit view, key 1 shows it elsewhere
            static bool gauges = false;
            if (pressed(GLFW_KEY_1)) gauges = !gauges;
            if (!menu && !frame.wrecked && (camera == 1 || gauges)) {
                const float x = ui.w / 2 - 385, y = ui.h - 66;
                ui.box(x - 62, y - 60, 894, 122, {.07f, .08f, .1f}, .93f);
                ui.box(x - 62, y - 60, 894, 3, {.96f, .2f, .26f}, 1);
                const ac::V3 fw = body.s.att * ac::V3(1, 0, 0);
                const double kt = glm::length(body.s.vel) * 1.944, ft = body.s.pos.y * 3.281, fpm = body.s.vel.y * 196.9;
                const double hdg = std::fmod(std::atan2(fw.z, fw.x) * 57.296 + 450.0, 360.0);
                auto n = [](double v) { return std::to_string(int(std::lround(v))); };
                ui.dial(x, y, "IAS kt", kt, 0, 400, n(kt), 340);
                ui.dial(x + 110, y, "ALT ft", std::fmod(std::max(ft, 0.0), 1000.0), 0, 1000, n(ft));
                ui.dial(x + 220, y, "V/S", fpm, -4000, 4000, n(fpm));
                ui.dial(x + 330, y, "N1 L", plane.spool[0] * 100, 0, 110, n(plane.spool[0] * 100), 100);
                ui.dial(x + 440, y, "N1 R", plane.spool[1] * 100, 0, 110, n(plane.spool[1] * 100), 100);
                ui.dial(x + 550, y, "HDG", hdg, 0, 360, n(hdg));
                ui.dial(x + 660, y, "G", body.loadFactor, -1, 4, std::to_string(body.loadFactor).substr(0, 3), 2.5);
                ui.dial(x + 770, y, "FLAPS", ctl.flaps, 0, 1, n(ctl.flaps * 100) + "%");
            }
        }
        {   // ---- crew conversations: react to what the aircraft is really doing ----
            static ac::Crew crew;
            static bool loaded = false, wasDown = true, wasWrecked = false, replayed = false;
            static double chat = 2, alarm = 0, shown = 0, afterCrash = 0;
            static int faults = 0;
            static std::string caption;
            if (!loaded) { loaded = true; crew.load(std::string(ASSET_DIR) + "voices/"); }
            int now_ = 0;
            for (bool f : failed) now_ += f;
            if (menu) crew.silence();
            else if (flightTime < .2) { crew.silence(); chat = 2; faults = 0; wasWrecked = false; wasDown = gear.onGround(); }
            else if (!replaying) {
                const double agl = body.s.pos.y - ac::terrain.height(body.s.pos.x, body.s.pos.z);
                chat -= frameTime;
                alarm -= frameTime;
                if (frame.wrecked) {
                    if (!wasWrecked) { crew.silence(); afterCrash = 4; } // the recording cuts at impact
                    if (afterCrash > 0 && (afterCrash -= frameTime) <= 0) crew.talk("after", true);
                } else if (now_ > faults) crew.talk("failure", true);
                else if (!gear.onGround() && agl < 180 && body.s.vel.y < -12 && alarm <= 0) { crew.talk("danger", true); alarm = 6; }
                else if (chat <= 0) {
                    crew.talk(gear.onGround() ? "ground" : faults ? "failure" : body.s.vel.y < -3 && agl < 600 ? "approach" : "climb", false);
                    chat = 14 + std::rand() % 18;
                }
                faults = now_;
                wasWrecked = frame.wrecked;
            }
            if (!replayed && ac::voicesPlaying() && std::ifstream(crew.dir + "0.wav")) { // recorder playback uses the neural voices
                ac::stopVoices();
                crew.silence();
                for (const auto& entry : cvr)
                {   // the recorder replays the same warning files the cockpit played
                    std::string up = entry;
                    for (char& ch : up) ch = char(std::toupper(static_cast<unsigned char>(ch)));
                    static const char* warnings[6] = {"STALL", "PULL UP", "SINK RATE", "TERRAIN", "BANK ANGLE", "OVERSPEED"};
                    if (up.find("CAPT") == std::string::npos && up.find("F/O") == std::string::npos)
                        for (int w = 0; w < 6; ++w)
                            if (up.find(warnings[w]) != std::string::npos) crew.queue.push_back(-1 - w);
                    for (size_t i = 0; i < crew.lines.size(); ++i)
                        if (entry.find(crew.lines[i].text) != std::string::npos) crew.queue.push_back(int(i));
                }
            }
            if (!menu && crew.wait <= 0 && !crew.queue.empty() && crew.queue.front() < 0 && audio.request < 0) {
                audio.request = -1 - crew.queue.front();
                crew.queue.erase(crew.queue.begin());
                crew.wait = 1.8;
            }
            if (!menu && (crew.queue.empty() || crew.queue.front() >= 0))
                if (const ac::CrewLine* said = crew.update(frameTime)) {
                    const char* who = said->side == 0 ? "CAPT" : "F/O";
                    caption = std::string(who) + ": " + said->text;
                    shown = 4;
                    if (!frame.wrecked || said->event == "after") radio.say(who, said->text);
                }
            if (shown > 0 && !menu) { shown -= frameTime; ui.text(ui.w / 2 - 260, 160, caption, 1.8f); }
        }
        renderer.props = pen.v; // include the fuel spills
        const double beforeDraw = glfwGetTime();
        const bool speaking = ac::voicesPlaying(); // recorder playback keeps cockpit noise under the voices
        if (speaking) { audio.wind = .18f; audio.engine = .25f; } else if (wasSpeaking) audio.boom = 1.0f;
        wasSpeaking = speaking;
        renderer.draw(w, h, frame, body.s, gear, eye, target, mouse && !menu, stick, fx, ui.v, camUp, &world, deck.empty() ? nullptr : &deck, head);
        const double afterDraw = glfwGetTime();
        glfwSwapBuffers(win);
        if (const double end = glfwGetTime(); !menu && end - now > 0.2) // record any freeze
            if (FILE* f = std::fopen("freeze_log.txt", "a")) {
                std::fprintf(f, "sim %.0f ms, draw %.0f ms, swap %.0f ms, particles %zu, craters %zu, wrecked %d\n", (beforeDraw - now) * 1000,
                             (afterDraw - beforeDraw) * 1000, (end - afterDraw) * 1000, fx.list.size(), ac::terrain.list.size(), int(frame.wrecked));
                std::fclose(f);
            }
    }
    ac::stopVoices();
    audio.stop();
    glfwTerminate();
}

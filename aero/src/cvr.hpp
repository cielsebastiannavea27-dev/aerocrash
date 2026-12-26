#pragma once
#include <algorithm>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

namespace ac {
// Procedure-style crew, tower and aircraft voices, varied on every flight.
struct Recorder {
    struct Cue { double t; std::string who, text; };
    std::vector<std::string>* out = nullptr;
    std::vector<Cue> pending;
    std::mt19937 rng{std::random_device{}()};
    std::string flight;
    double now = 0, readyAt = 0;
    bool done[8]{}, mayday = false;

    std::string pick(std::initializer_list<const char*> c) { return *(c.begin() + rng() % c.size()); }
    void add(double t, const std::string& who, const std::string& text) {
        char stamp[16];
        std::snprintf(stamp, sizeof stamp, "[%02d:%04.1f] ", int(t) / 60, t - 60 * (int(t) / 60));
        out->push_back(stamp + who + ": " + text);
    }
    // Queue a line after the previous one, so people do not talk over each other.
    void say(const std::string& who, const std::string& text, double pause = 0.6) {
        const double t = std::max(now, readyAt) + pause;
        pending.push_back({t, who, text});
        readyAt = t + 0.4 + text.size() * 0.05;
    }
    void reset(std::vector<std::string>& transcript) {
        out = &transcript;
        pending.clear();
        now = readyAt = 0;
        std::fill(std::begin(done), std::end(done), false);
        mayday = false;
        flight = pick({"Skyaero", "Pacific", "Atlas", "Meridian", "Northwind"}) + " " + std::to_string(100 + rng() % 890);
    }
    void tick(double t, double kt, double aglFt, double vsFpm, bool ground, bool gearDown, double throttle) {
        now = t;
        while (!pending.empty() && pending.front().t <= t) {
            add(pending.front().t, pending.front().who, pending.front().text);
            pending.erase(pending.begin());
        }
        auto once = [&](int i, bool when) { if (done[i] || !when) return false; done[i] = true; return true; };
        if (once(0, ground && throttle > .8 && kt > 15)) {
            say("CAPT", pick({"Set takeoff thrust.", "Okay, takeoff thrust.", "Stabilised... set thrust."}), 0);
            say("F/O", pick({"Takeoff thrust set.", "Thrust set, engines look good."}));
        }
        if (once(1, ground && kt > 80)) { say("F/O", "Eighty knots.", 0); say("CAPT", pick({"Checked.", "Check."}), .2); }
        if (once(2, ground && kt > 130)) say("F/O", "V one.", 0);
        if (once(3, ground && kt > 138)) say("F/O", "Rotate.", 0);
        if (once(4, done[0] && !ground && aglFt > 60 && vsFpm > 300)) {
            say("F/O", "Positive climb.", .2);
            say("CAPT", "Gear up.");
            say("F/O", "Gear up.", .3);
        }
        if (once(5, !ground && vsFpm < -300 && aglFt < 1050 && aglFt > 700 && gearDown)) {
            say("GPWS", "One thousand.", 0);
            say("F/O", pick({"Stable.", "Thousand feet, stable.", "One thousand, on profile."}));
            say("CAPT", pick({"Continue.", "Roger, continuing."}), .3);
        }
        if (once(6, !ground && vsFpm < -300 && aglFt < 520 && gearDown)) {
            say("GPWS", "Five hundred.", 0);
            say("CAPT", pick({"Landing checklist is complete.", "Cleared to land, runway in sight."}), .4);
        }
    }
    void emergency(const std::string& problem) {
        if (mayday) return;
        mayday = true;
        say("RDO-F/O", "Mayday, mayday, mayday. " + flight + ", " + problem + ". Request immediate return.", 1.2);
        say("TWR", flight + ", roger mayday. " + pick({"All runways are yours.", "Wind two seven zero at eight, cleared to land any runway."}), 1.0);
        say("TWR", "Say souls on board and fuel remaining when able.", .5);
        say("RDO-F/O", pick({"Standby, " , "Stand by, we are a little busy. "}) + flight + ".", .7);
    }
    void failure(int i, const std::string& name) {
        say("CAM", pick({"(loud bang)", "(sound of master caution)", "(thump, airframe shudder)", "(continuous chime)"}), 0);
        say("CAPT", pick({"Whoa. What was that?", "Okay... what have we got?", "I have control."}), .3);
        if (i <= 5) { // engines
            const std::string side = (i == 1 || i == 4) ? "right" : "left";
            if (i == 2) { say("F/O", "We've lost both. Both engines rolling back."); say("CAPT", "Engine start switches, continuous. Get the APU going."); }
            else if (i == 3 || i == 4) {
                say("F/O", "Fire warning, " + side + " engine.");
                say("CAPT", "Engine fire memory items. Confirm " + side + " thrust lever.");
                say("F/O", "Confirmed. " + side + " lever idle... fuel control, cutoff.");
                say("CAPT", "Pull the fire handle. Fire bottle one.");
                say("F/O", "Discharged.", 1.5);
            } else { say("F/O", "Looks like the " + side + " engine. N one is dropping."); say("CAPT", "Set max continuous on the good side. Watch the rudder."); }
        } else if (i == 7 || i == 8 || i == 9 || i == 10 || i == 11 || i == 18) {
            say("F/O", name + ". The controls aren't responding right.");
            say("CAPT", pick({"Help me on the controls.", "Both of us on it. Push, push.", "Use differential thrust if we have to."}));
        } else if (i == 12) { say("F/O", "Trim is running!"); say("CAPT", "Stab trim cutout switches, cutout."); say("F/O", "Cutout."); }
        else {
            say("F/O", "ECAM shows " + name + ".");
            say("CAPT", pick({"Run the checklist.", "Non-normal checklist, when you're ready.", "Keep flying the aeroplane first."}));
            say("F/O", "Running it now.");
        }
        emergency(name);
    }
    void warning(int id) {
        const char* gpws[] = {"(stick shaker)", "Terrain! Pull up!", "Sink rate.", "Terrain, terrain.", "Bank angle, bank angle.", "(overspeed clacker)"};
        say("GPWS", gpws[id], 0);
        if (id == 0) { say("CAPT", "Stall. Nose down, max thrust.", .1); say("F/O", pick({"Speed! Watch the speed!", "Lower, lower the nose."}), .2); }
        else if (id == 1 || id == 3) { say("CAPT", "Pulling up, TOGA!", .1); say("F/O", pick({"Pull! Keep pulling!", "Terrain ahead, climb!"}), .2); }
        else if (id == 2) { say("F/O", "Sink rate, sir.", .2); say("CAPT", "Correcting.", .2); }
        else say("F/O", id == 4 ? "Bank! Wings level." : "Speed, thrust idle.", .2);
    }
    void tailstrike() { say("CAM", "(scraping sound from aft)", 0); say("F/O", "Tail strike! Don't pull any more.", .1); say("CAPT", "Holding the attitude. We'll need to go back.", .5); emergency("tail strike on departure"); }
    void impact(double t) {
        now = t;
        pending.clear();
        add(t, "CAPT", pick({"Brace! Brace! Brace!", "Hold on... brace for impact!", "Heads down! Brace!"}));
        add(t + .4, "F/O", pick({"Brace!", "Oh no, no...", "Pull, pull!"}));
        add(t + .9, "CAM", "(sound of impact)");
        add(t + 1.6, "CAM", "END OF RECORDING");
    }
};
}

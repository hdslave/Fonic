// SPDX-License-Identifier: MIT
// What the host and the player see: the text of every value, the preset's name, the browser, the gestures the screen
// reports, the snap menu, and which encoders the lit tab stands for.
#include <clap/clap.h>
#include <sixteen/screen.h>
#include <sixteen/screen-v1.h>
#include "Morph.h"
#include "presets.h"
#include "canvas.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

extern "C" const clap_plugin_entry_t clap_entry;

namespace
{
int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++failures; std::printf("FAIL %s:%d  %s  ", __FILE__, __LINE__, #cond); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

enum : clap_id { kOscFreq = 1, kModShape = 2, kModAmount = 3, kModRate = 4, kEqFreq = 15, kLevel = 18, kKey = 23, kScale = 24, kOscSnap = 25, kOscDegrees = 26, kDecaySync = 30 };
constexpr clap_id kCount = 66;

struct Fonic
{
    clap_host_t host{CLAP_VERSION_INIT, this, "host", "test", "", "0", extension, nothing, nothing, [](const clap_host_t* h) { static_cast<Fonic*>(h->host_data)->callback = true; }};
    bool callback = false;                  // the plug-in asked for on_main_thread
    clap_param_rescan_flags rescans = 0;    // what it asked the host to read again
    int asked = 0, times = 0;               // how many times, and up to the last settle()
    const clap_plugin_t* p;
    const clap_plugin_params_t* params;
    const clap_plugin_state_t* states;
    const clap_plugin_preset_load_t* presets;
    const clap_plugin_remote_controls_t* encoders;
    const sixteen_plugin_screen_t* screen;
    clap_id page = CLAP_INVALID_ID;         // the encoder page the plug-in asked for
    std::vector<clap_event_param_value_t> in;
    std::vector<std::pair<int, clap_id>> out; // what the plug-in reported: event type and parameter
    int room = 1 << 30;                       // how many more reports this host takes
    std::vector<uint32_t> pixels = std::vector<uint32_t>(780 * 285);

    static void nothing(const clap_host_t*) {}
    static const void* extension(const clap_host_t*, const char* id)
    {
        static const clap_host_remote_controls_t pages = {nothing, [](const clap_host_t* h, clap_id page) { static_cast<Fonic*>(h->host_data)->page = page; }};
        static const clap_host_params_t values = {[](const clap_host_t* h, clap_param_rescan_flags flags) { static_cast<Fonic*>(h->host_data)->rescans |= flags; ++static_cast<Fonic*>(h->host_data)->asked; },
                                                  [](const clap_host_t*, clap_id, clap_param_clear_flags) {}, nothing};
        if (! std::strcmp(id, CLAP_EXT_PARAMS)) return &values;
        return std::strcmp(id, CLAP_EXT_REMOTE_CONTROLS) ? nullptr : &pages;
    }
    template <class T> void get(const T*& e, const char* id) { e = static_cast<const T*>(p->get_extension(p, id)); }

    Fonic()
    {
        const auto* f = static_cast<const clap_plugin_factory_t*>(clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID));
        p = f->create_plugin(f, &host, f->get_plugin_descriptor(f, 0)->id);
        p->init(p);
        get(params, CLAP_EXT_PARAMS);
        get(states, CLAP_EXT_STATE);
        get(presets, CLAP_EXT_PRESET_LOAD);
        get(encoders, CLAP_EXT_REMOTE_CONTROLS);
        get(screen, SIXTEEN_EXT_SCREEN);
        p->activate(p, 44100, 1, 256);
        p->start_processing(p);
        screen->on_open(p, 780, 285);
    }
    Fonic(const Fonic&) = delete;
    ~Fonic()
    {
        screen->on_close(p);
        p->stop_processing(p);
        p->deactivate(p);
        p->destroy(p);
    }

    void run()
    {
        float left[64], right[64];
        float* channels[] = {left, right};
        clap_audio_buffer_t audio{};
        audio.data32 = channels;
        audio.channel_count = 2;
        const clap_input_events_t events = {this, [](const clap_input_events_t* l) { return (uint32_t) static_cast<Fonic*>(l->ctx)->in.size(); },
                                            [](const clap_input_events_t* l, uint32_t i) -> const clap_event_header_t* { return &static_cast<Fonic*>(l->ctx)->in[i].header; }};
        const clap_output_events_t reports = {this, [](const clap_output_events_t* l, const clap_event_header_t* h) {
            auto& f = *static_cast<Fonic*>(l->ctx);
            if (f.room <= 0) return false;
            --f.room;
            if (h->type == CLAP_EVENT_PARAM_VALUE)
                f.out.push_back({h->type, reinterpret_cast<const clap_event_param_value_t*>(h)->param_id});
            else if (h->type == CLAP_EVENT_PARAM_GESTURE_BEGIN || h->type == CLAP_EVENT_PARAM_GESTURE_END)
                f.out.push_back({h->type, reinterpret_cast<const clap_event_param_gesture_t*>(h)->param_id});
            return true;
        }};
        clap_process_t block{};
        block.steady_time = -1;
        block.frames_count = 64;
        block.audio_outputs = &audio;
        block.audio_outputs_count = 1;
        block.in_events = &events;
        block.out_events = &reports;
        p->process(p, &block);
        in.clear();
    }
    void set(clap_id id, double v)
    {
        clap_event_param_value_t e{};
        e.header = {sizeof e, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
        e.param_id = id;
        e.note_id = e.port_index = e.channel = e.key = -1;
        e.value = v;
        in.push_back(e);
        run();
    }
    // A block and two idle moments of the host: what the plug-in wanted read again since the last call, and in asked
    // how many times. A host may read every parameter each time, so once for each change is enough.
    clap_param_rescan_flags settle()
    {
        for (int i = 0; i < 2; ++i)
        {
            if (std::exchange(callback, false))
                p->on_main_thread(p);
            run();
        }
        if (std::exchange(callback, false))
            p->on_main_thread(p);
        times = std::exchange(asked, 0);
        return std::exchange(rescans, 0);
    }
    double value(clap_id id) const
    {
        double v = NAN;
        params->get_value(p, id, &v);
        return v;
    }
    std::string text(clap_id id, double v) const
    {
        char s[64] = "";
        return params->value_to_text(p, id, v, s, sizeof s) ? s : "refused";
    }
    std::string save() const
    {
        std::string s;
        const clap_ostream_t to = {&s, [](const clap_ostream_t* o, const void* b, uint64_t n) -> int64_t {
            static_cast<std::string*>(o->ctx)->append(static_cast<const char*>(b), n);
            return (int64_t) n;
        }};
        CHECK(states->save(p, &to), "state saves");
        return s;
    }
    bool load(std::string s) const
    {
        const clap_istream_t from = {&s, [](const clap_istream_t* i, void* b, uint64_t n) -> int64_t {
            auto& rest = *static_cast<std::string*>(i->ctx);
            n = std::min<uint64_t>(n, rest.size());
            std::memcpy(b, rest.data(), n);
            rest.erase(0, n);
            return (int64_t) n;
        }};
        return states->load(p, &from);
    }
    void preset(const char* key) const { CHECK(presets->from_location(p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key), "%s loads", key); }
    void down(int x, int y) const { screen->touch(p, SIXTEEN_TOUCH_DOWN, x, y); }
    void move(int x, int y) const { screen->touch(p, SIXTEEN_TOUCH_MOVE, x, y); }
    void up(int x, int y) const { screen->touch(p, SIXTEEN_TOUCH_UP, x, y); }
    void tap(int x, int y) const { down(x, y); up(x, y); }
    // The pixels of a part of the panel.
    std::vector<uint32_t> look(int x, int y, int w, int h)
    {
        sixteen_screen_surface_t s{};
        s.struct_size = sizeof s;
        s.version = SIXTEEN_SCREEN_VERSION;
        s.pixels = pixels.data();
        s.width = s.stride = 780;
        s.height = 285;
        sixteen_screen_rect_t dirty[SIXTEEN_SCREEN_MAX_DIRTY];
        screen->render(p, &s, false, dirty, SIXTEEN_SCREEN_MAX_DIRTY);
        std::vector<uint32_t> part;
        for (int row = y; row < y + h; ++row)
            part.insert(part.end(), pixels.begin() + row * 780 + x, pixels.begin() + row * 780 + x + w);
        return part;
    }
    std::vector<uint32_t> name() { return look(88, 5, 104, 22); }
};

void valueText()
{
    Fonic f;
    // What is shown reads back as a value that shows the same.
    for (int shape = 0; shape < 3; ++shape)
    {
        f.set(kModShape, shape);
        for (clap_id id = 0; id < kCount; ++id)
        {
            clap_param_info_t info{};
            f.params->get_info(f.p, id, &info);
            for (int i = 0; i <= 200; ++i)
            {
                double v = info.min_value + (info.max_value - info.min_value) * i / 200, back = NAN;
                if (info.flags & CLAP_PARAM_IS_STEPPED) v = std::round(v);
                const auto shown = f.text(id, v);
                CHECK(f.params->text_to_value(f.p, id, shown.c_str(), &back) && f.text(id, back) == shown,
                      "%s: %s reads back as %s", info.name, shown.c_str(), f.text(id, back).c_str());
            }
            // A host may ask about any number.
            for (const double v : {info.min_value - 200, -1e300, info.max_value + 200, 1e300})
                CHECK(f.text(id, v) == f.text(id, v < 0 ? info.min_value : info.max_value), "%s at %g: %s", info.name, v, f.text(id, v).c_str());
            CHECK(f.text(id, NAN) == "refused", "%s without a number: %s", info.name, f.text(id, NAN).c_str());
        }
    }
    for (int shape : {0, 1, 2})
    {
        f.set(kModShape, shape);
        CHECK(f.text(kModRate, 0) == "Hold" && f.text(kModRate, 0.001) != "Hold", "no movement reads %s, a little %s", f.text(kModRate, 0).c_str(), f.text(kModRate, 0.001).c_str());
    }
    for (const char* typed : {"", "  ", "x", "8", "1 KHz 2"})
    {
        double v = 0;
        CHECK(! f.params->text_to_value(f.p, kOscDegrees, typed, &v), "\"%s\" is no set of degrees", typed);
    }
    for (double v = 0.8362; v < 0.837; v += 1e-5) // around 0 dB
        CHECK(f.text(kLevel, v) != "-0.0 dB", "Level at %g: %s", v, f.text(kLevel, v).c_str());
    const struct { clap_id id; const char* typed; const char* shown; } kTyped[] = {
        {kOscFreq, "440", "440.0 Hz"}, {kOscFreq, "1.5k", "1.50 kHz"}, {kOscFreq, " 2 KHZ ", "2.00 kHz"}, {kOscFreq, "5", "20.0 Hz"},
        {6, "1.2 s", "1.20 s"}, {6, "250", "250.0 ms"}, {kLevel, "-6", "-6.0 dB"}, {kLevel, "-200 dB", "-60.0 dB"},
        {19, "l25", "L25"}, {19, "50", "R50"}, {19, "c", "C"}, {14, "30 %", "30 %"}, {kModShape, "sine", "Sine"},
        {kModRate, "0", "Hold"}, {kModRate, "hold", "Hold"}, {kModRate, "0 Hz", "0.0 Hz"}, {kKey, "f#", "F#"}, {kScale, "locrian", "Locrian"}, {kOscSnap, "ON", "On"}, {kOscDegrees, "135", "1-3-5--"}};
    for (const auto& t : kTyped)
    {
        double v = NAN;
        const bool read = f.params->text_to_value(f.p, t.id, t.typed, &v);
        CHECK(read && f.text(t.id, v) == t.shown, "\"%s\" reads as %s, not %s", t.typed, read ? f.text(t.id, v).c_str() : "nothing", t.shown);
    }
    for (const char* junk : {"", "loud", "12 apples", "nan", "inf"})
        for (clap_id id = 0; id < kCount; ++id)
        {
            double v = 0;
            CHECK(! f.params->text_to_value(f.p, id, junk, &v), "parameter %u reads \"%s\" as %g", id, junk, v);
        }

    // Level never reads or falls below silence, however close to zero.
    for (double v : {0.0, 1e-300, 1e-16, 0.001, 0.05})
        CHECK(f.text(kLevel, v) == "-60.0 dB", "Level at %g reads %s", v, f.text(kLevel, v).c_str());

    // Amount and Rate read what the shape allows: a decay time, or a frequency with 48 st at most.
    f.set(kModShape, 0);
    CHECK(f.text(kModAmount, 1) == "+96.0 st" && f.text(kModRate, 1) == "20.00 s" && f.text(kModRate, 0) == "Hold",
          "Decaying: %s, %s, %s", f.text(kModAmount, 1).c_str(), f.text(kModRate, 1).c_str(), f.text(kModRate, 0).c_str());
    f.set(kModShape, 1);
    CHECK(f.text(kModAmount, 1) == "+48.0 st" && f.text(kModRate, 1) == "2.00 kHz", "Sine: %s, %s", f.text(kModAmount, 1).c_str(), f.text(kModRate, 1).c_str());
    f.set(kModShape, 2);
    CHECK(f.text(kModAmount, 0) == "-48.0 st" && f.text(kModRate, 1) == "20.00 kHz", "Random: %s, %s", f.text(kModAmount, 0).c_str(), f.text(kModRate, 1).c_str());
}

void changedTexts()
{
    // The shape decides how Amount and Rate read, so the host has to ask for their texts again: once for each change.
    constexpr clap_param_rescan_flags values = CLAP_PARAM_RESCAN_VALUES, texts = CLAP_PARAM_RESCAN_TEXT;
    Fonic f;
    f.settle();
    const auto expect = [&f](clap_param_rescan_flags wanted, const char* after) {
        const auto got = f.settle();
        CHECK(got == wanted && f.times == (wanted ? 1 : 0), "%s: asked %d times, for %u", after, f.times, (unsigned) got);
    };
    f.set(kModAmount, 0.6);
    expect(0, "another control");
    f.set(kModShape, 1);
    expect(texts, "a shape from the host");
    f.set(kModShape, 1);
    expect(0, "the same shape again");
    const auto sine = f.save();

    const char* decaying = "bass-drum/ac-bd-back";
    f.preset(decaying);
    CHECK(f.value(kModShape) == 0, "%s is no longer Decaying", decaying);
    expect(values | texts, "a preset with another shape");
    f.preset(decaying);
    expect(values, "a preset with the same shape");

    f.set(kModShape, 0);
    f.settle();
    f.load(sine);
    expect(texts, "a state with another shape");
    f.load(sine);
    expect(0, "a state with the same shape");

    int found = 0; // the shape buttons
    for (int y = 140; y < 240 && ! found; y += 5)
        for (int x = 200; x < 440 && ! found; x += 10)
        {
            const double before = f.value(kModShape);
            f.tap(x, y);
            if (f.value(kModShape) != before) found = 1;
            else f.settle();
        }
    CHECK(found, "no shape button on the screen");
    if (std::exchange(f.callback, false)) f.p->on_main_thread(f.p);
    CHECK(f.rescans & texts, "a shape from the screen waits for no block");
    expect(texts, "a shape from the screen");
}

void presetName()
{
    Fonic f;
    const auto none = f.name();
    const auto fresh = f.save();
    f.preset("bass-drum/ac-bd-china");
    const auto china = f.name();
    const auto plain = f.save();
    CHECK(china != none, "the panel names the preset");
    f.set(kEqFreq, 0.123);
    CHECK(f.name() == china, "an edited preset keeps its name");
    const auto edited = f.save();
    f.preset("effect/ds-aciddrips");
    const auto drips = f.name();
    CHECK(drips != china, "another preset, another name");

    f.load(edited);
    CHECK(f.name() == china && f.value(kEqFreq) == 0.123, "an edited preset comes back with its name");
    f.load(fresh);
    CHECK(f.name() == none, "a state from before any preset has no name");
    Fonic reopened;
    reopened.load(plain);
    CHECK(reopened.name() == china, "a reopened project names its preset");

    // Earlier versions saved 33 records and nothing else. They know an unedited preset by its values, and skip the
    // record that names an edited one.
    CHECK(plain.size() == 3 + 33 * 12 && edited.size() == 3 + 34 * 12, "%zu and %zu bytes", plain.size(), edited.size());
    auto old = edited.substr(0, 3 + 33 * 12);
    old[1] = 33;
    f.preset("effect/ds-aciddrips");
    CHECK(f.load(old) && f.name() == none && f.value(kEqFreq) == 0.123, "an old project with an edited preset has no name to show");
}

void browser()
{
    Fonic f;
    f.preset("bass-drum/ac-bd-china");
    f.tap(120, 16);
    const auto turn = [&](int detents) { return f.screen->selector_turn(f.p, detents); };
    // All the way down in uneven steps, an edit, and on past the end.
    const auto end = [&](int step) {
        std::vector<uint32_t> before;
        for (int i = 0; i < 500; ++i)
        {
            const auto now = f.look(0, 0, 780, 285);
            if (now == before) break;
            before = now;
            turn(step);
        }
        f.set(kEqFreq, 0.123);
        CHECK(turn(step) && f.value(kEqFreq) == 0.123, "%+d at the end of the list keeps the edit", step);
    };
    end(7);
    end(-7);
    f.preset("bass-drum/ac-bd-china");
    turn(3);
    const auto three = f.save();
    f.preset("bass-drum/ac-bd-china");
    for (int i = 0; i < 3; ++i) turn(1);
    CHECK(f.save() == three, "three detents in one event are three presets");
}

void fluxBank()
{
    using namespace fonic;
    Fonic f, fresh;
    f.preset("snare-drum/sc-sd-zeroto9-short");
    f.tap(120,16);
    f.screen->selector_turn(f.p,1);
    fresh.preset("flux/01-piston-kick");
    CHECK(f.save() == fresh.save(), "Flux follows the last original sound");
    f.tap(74,260);
    f.tap(255,51);
    CHECK(f.save() == fresh.save(), "eighth category opens on Piston Kick");
    f.tap(714,18);
    for (unsigned i = kOriginalPresets; i < kPresetCount; ++i)
    {
        const auto& patch = kPresets[i];
        f.preset(patch.key);
        for (const auto& extra : patch.advanced)
            CHECK(f.value(extra.id) == extra.value, "%s control %u", patch.key, extra.id);
        const auto state = f.save();
        CHECK(fresh.load(state) && fresh.save() == state && fresh.name() == f.name(), "%s reopens", patch.key);
        fresh.preset("bass-drum/ac-bd-china");
        CHECK(fresh.save().size() == 3 + 33*12, "no residual pair or controls after %s", patch.key);
    }
    f.preset("flux/24-crowd-clap");
    f.set(kEqFreq,0.43);
    const auto paired = f.save();
    f.preset("flux/07-pocket-clap");
    f.screen->selector_push(f.p);
    f.tap(630,232); // Revert
    CHECK(f.save() == paired && f.value(Bursts) == 6, "Revert restores both sides and edits");
    f.tap(240,232); // Swap
    CHECK(f.value(Bursts) == 9 && f.value(Spacing) == 38, "Alloy supplies the second clap");
    f.preset("flux/24-crowd-clap");
    f.tap(47,232); // Copy A>B over the factory B
    f.preset("bass-drum/ac-bd-china");
    f.tap(240,232);
    CHECK(f.value(Bursts) == 6, "browsing a single keeps a manually captured B");
}

void gestures()
{
    using Reports = std::vector<std::pair<int, clap_id>>;
    const int begin = CLAP_EVENT_PARAM_GESTURE_BEGIN, end = CLAP_EVENT_PARAM_GESTURE_END;
    const auto only = [](const Reports& all) {
        Reports g;
        for (const auto& e : all) if (e.first != CLAP_EVENT_PARAM_VALUE) g.push_back(e);
        return g;
    };
    {   // A lift that never came: the next touch ends that drag first.
        Fonic f;
        f.down(51, 217);
        f.move(51, 200);
        f.run();
        f.down(100, 114);
        f.up(100, 114);
        f.run();
        CHECK((only(f.out) == Reports{{begin, kLevel}, {end, kLevel}, {begin, kEqFreq}, {end, kEqFreq}}), "%zu gesture events", only(f.out).size());
    }
    {   // A preset loaded under the finger: the drag is over, its gesture too, and no later move reaches the preset.
        Fonic f, g;
        g.preset("bass-drum/ac-bd-china");
        f.down(51, 217);
        f.move(51, 200);
        f.run();
        f.preset("bass-drum/ac-bd-china");
        f.move(51, 190);
        f.up(51, 190);
        f.run();
        CHECK(f.value(kLevel) == g.value(kLevel), "Level is %f, the preset has %f", f.value(kLevel), g.value(kLevel));
        CHECK((only(f.out) == Reports{{begin, kLevel}, {end, kLevel}}), "%zu gesture events", only(f.out).size());
    }
    {   // A host that takes few reports at a time. Its own value is newer than all the edits that still wait.
        Fonic f;
        f.down(51, 217);
        for (int y = 216; y > 190; --y) f.move(51, y);
        f.room = 0;
        f.set(kLevel, 0.25);
        f.room = 1 << 30;
        f.out.clear();
        f.run();
        CHECK(f.value(kLevel) == 0.25 && (f.out == Reports{{begin, kLevel}}), "Level %f, %zu reports", f.value(kLevel), f.out.size());
        f.move(51, 180);
        f.up(51, 180);
        f.run();
        CHECK((only(f.out) == Reports{{begin, kLevel}, {end, kLevel}}) && f.out.size() > 2, "the drag goes on and ends, %zu reports", f.out.size());
    }
    for (int moves = 230; moves < 265; ++moves)
    {   // A host that has not asked for a long while: the queue is full, but every BEGIN gets its END.
        Fonic f;
        f.down(51, 217);
        for (int i = 0; i < moves; ++i) f.move(51, 217 - i % 50);
        f.up(51, 200);
        f.tap(152, 217);
        f.tap(51, 217);
        for (int i = 0; i < 3; ++i) f.run();
        int open = 0;
        for (const auto& e : f.out) open += e.first == begin ? 1 : e.first == end ? -1 : 0;
        CHECK(open == 0, "%d gestures stay open after %d moves", open, moves);
    }
    {   // The same before the host has heard of the drag: it hears nothing, not half a gesture.
        Fonic f;
        f.down(51, 217);
        f.preset("bass-drum/ac-bd-china");
        f.up(51, 217);
        f.run();
        CHECK(only(f.out).empty(), "%zu gesture events", only(f.out).size());
    }
}

void snapMenu()
{
    Fonic f;
    const auto degree = [&](int n) { f.tap(350, 62 + n * 22); }; // rows of 22 below OFF and ALL DEGREES
    f.set(kOscDegrees, 0x15);
    f.tap(220, 135);
    degree(3); // in already
    CHECK(f.value(kOscSnap) == 1 && f.value(kOscDegrees) == 0x15, "a degree tapped while off is in: %g", f.value(kOscDegrees));
    degree(3);
    CHECK(f.value(kOscSnap) == 1 && f.value(kOscDegrees) == 0x11, "tapped while on it goes out: %g", f.value(kOscDegrees));
    f.tap(350, 41); // OFF, which closes the menu
    f.tap(220, 135);
    degree(2);
    CHECK(f.value(kOscSnap) == 1 && f.value(kOscDegrees) == 0x13, "another one joins: %g", f.value(kOscDegrees));
}

void litPage()
{
    // The lit tab stands for the encoders. The two snap pages have no tab, so none is lit while they are in use.
    Fonic f;
    f.look(0, 0, 780, 285);
    const int tabs[] = {100, 320, 570, 735};
    const auto panel = [&](int s) { return f.look(tabs[s] - 20, 262, 40, 20); }; // the tab at the foot of a section
    std::vector<uint32_t> lit[4], dark[4];
    for (int s = 0; s < 4; ++s)
    {
        f.tap(tabs[s], 270);
        lit[s] = panel(s);
        f.tap(tabs[(s + 1) % 4], 270);
        dark[s] = panel(s);
        CHECK(lit[s] != dark[s], "section %d lights up", s);
    }
    for (uint32_t page = 0; page < 6; ++page)
    {
        clap_remote_controls_page_t slots{};
        f.encoders->get(f.p, page, &slots);
        for (clap_id id : slots.param_ids)
        {
            if (id == CLAP_INVALID_ID) continue;
            f.tap(tabs[page ? 0 : 1], 270); // from another section
            f.set(id, f.value(id));         // the host's encoder, on its own page
            clap_event_param_gesture_t turn{};
            turn.header = {sizeof turn, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_GESTURE_BEGIN, 0};
            turn.param_id = id;
            const clap_input_events_t events = {&turn, [](const clap_input_events_t*) { return 1u; },
                                                [](const clap_input_events_t* l, uint32_t) -> const clap_event_header_t* { return &static_cast<clap_event_param_gesture_t*>(l->ctx)->header; }};
            const clap_output_events_t none = {nullptr, [](const clap_output_events_t*, const clap_event_header_t*) { return true; }};
            f.params->flush(f.p, &events, &none);
            for (uint32_t s = 0; s < 4; ++s)
                CHECK(panel((int) s) == (s == page ? lit : dark)[s], "%s encoder for parameter %u: section %u", slots.page_name, id, s);
            f.page = CLAP_INVALID_ID;
            f.screen->on_close(f.p);
            f.screen->on_open(f.p, 780, 285);
            CHECK(f.page == page, "opening again asks for page %u, not %u", f.page, page);
        }
    }
    // From a snap page the big knob steps back to the last section, and a tap puts the encoders on the section.
    f.screen->selector_turn(f.p, -1);
    CHECK(f.page == 3, "the selector goes to page %u", f.page);
    f.tap(320, 270);
    CHECK(f.page == 1, "a tap goes to page %u", f.page);
}

void legacyScreen()
{
    Fonic f;
    const sixteen_plugin_screen_v1_t* ui = nullptr;
    f.get(ui, SIXTEEN_EXT_SCREEN_V1);
    CHECK(ui && ui->selector_push, "v1 advanced entry");
    if (!ui || !ui->selector_push) return;
    f.screen->on_close(f.p);
    ui->on_open(f.p);
    sixteen_screen_surface_v1_t canvas{f.pixels.data(),780,285,780,0};
    CHECK(ui->render(f.p,&canvas,true),"v1 initial render");
    const auto baseline = f.pixels;
    CHECK(ui->selector_push(f.p) && ui->render(f.p,&canvas,false) && f.pixels!=baseline,"v1 advanced");
    CHECK(ui->selector_push(f.p) && ui->render(f.p,&canvas,false) && f.pixels==baseline,"v1 back");
    ui->on_close(f.p);
    f.screen->on_open(f.p,780,285);
}

void stateErrors(Fonic& f, const std::string& valid)
{
    auto reject = [&](std::string bad) {
        CHECK(!f.load(std::move(bad)) && f.save()==valid,"invalid state leaves sound intact");
    };
    auto bad = valid;
    bad[0] = 3;
    reject(bad);
    bad = valid;
    bad.replace(15,4,valid,3,4); // duplicate first dial
    reject(bad);
    bad = valid;
    bad.replace(7,8,8,char(0xff)); // NaN
    reject(bad);
    bad = valid;
    bad.back() = char(0xff); // lock beyond last row, or out-of-range B value
    reject(bad);
    reject(valid.substr(0,valid.size()-1));

    std::string bytes;
    clap_ostream_t out{&bytes, [](const clap_ostream_t* s,const void* p,uint64_t n) -> int64_t {
        auto& data = *static_cast<std::string*>(s->ctx);
        const auto size = std::min<uint64_t>(7,n);
        data.append(static_cast<const char*>(p),size);
        return (int64_t)size;
    }};
    CHECK(f.states->save(f.p,&out) && bytes==valid,"short writes resume");
    out.write = [](const clap_ostream_t*,const void*,uint64_t) -> int64_t { return -1; };
    CHECK(!f.states->save(f.p,&out),"failed write reported");
    clap_istream_t in{&bytes, [](const clap_istream_t* s,void* p,uint64_t) -> int64_t {
        auto& data = *static_cast<std::string*>(s->ctx);
        if (data.empty()) return -1;
        *static_cast<char*>(p) = data.front();
        data.erase(0,1);
        return 1;
    }};
    CHECK(!f.states->load(f.p,&in) && f.save()==valid,"read error after last record");
}

void performance()
{
    Fonic f;
    auto tool = [&](int i) { f.tap(50+97*(i%8),232+32*(i/8)); };
    CHECK(f.screen->selector_push && f.screen->selector_push(f.p) && f.page == 8,"open Performance");
    for (int i=0; i<12; ++i)
    {
        f.tap(60+129*(i%6),18+30*(i/6));
        CHECK(f.page == (unsigned)i,"advanced page %d",i);
    }
    f.set(65,34);
    f.tap(450,197); // lock FM
    const auto before = f.save();
    tool(0);
    auto two = f.save();
    CHECK(two.size() == before.size()+66*12,"B saved in full");
    tool(3);
    CHECK(f.save()==two,"audition never saved");
    f.set(64,71);
    f.set(65,97);
    tool(2);
    CHECK(f.value(64)==0 && f.value(65)==97 && f.value(49)==100,"swap and lock above 63");
    tool(6);
    CHECK(f.value(64)==71 && f.value(49)==0,"revert swap");
    CHECK(f.load(two) && f.save()==two,"pair restored");
    stateErrors(f,two);
    tool(1);
    f.tap(300,50);
    f.tap(709,16);
    CHECK(f.value(65)==34 && f.save()!=two,"browse B keeps A");
    f.tap(52,16);
    tool(8);
    f.set(19,0.59);
    f.set(18,0.73);
    const auto locked = f.save();
    tool(11);
    auto variation = f.save();
    CHECK(variation!=locked && f.value(19)==0.59 && f.value(18)==0.73,"category variation protects levels");
    tool(6);
    CHECK(f.save()==locked,"revert includes seed and pair");
    tool(11);
    CHECK(f.save()==variation,"repeat variation");
    for (int i=0; i<5; ++i) tool(12);
    tool(15);
    CHECK(f.save()==variation,"zero percent identity");
    f.tap(325,48);
    f.down(190,110); f.move(190,72); f.up(190,72);
    f.run();
    CHECK(f.value(49)>0 && f.out.size()>=3 && std::all_of(f.out.begin(),f.out.end(),[](auto e){return e.second==49;}) &&
          f.out.front().first==CLAP_EVENT_PARAM_GESTURE_BEGIN && f.out.back().first==CLAP_EVENT_PARAM_GESTURE_END,"one Morph gesture");
    f.tap(710,48);
    for (int i=0; i<3; ++i)
    {
        f.room=0;
        f.down(194+i*129,100);
        for (int j=0; j<310; ++j) f.move(194+i*129,j%120);
        f.up(194+i*129,99);
        f.set(63+i,13);
        f.room=1000;
        f.run();
        CHECK(f.value(63+i)==13,"host wins at row %d",63+i);
    }
    tool(7);
    CHECK(f.page==0,"Back restores original page");

    DrumVoice::Params a,b,p;
    fonic::Settings x,y,z;
    a.oscDecayMs=71; a.noiseDecayMs=75; b.oscDecayMs=415; b.noiseDecayMs=375;
    b.pitchModShape=2; b.pitchModRate=123;
    fonic::MorphPlan plan;
    plan.prepare(a,b,x,y,{});
    z[fonic::Morph]=50;
    plan.apply(p,z,1,0,true);
    CHECK(std::abs(p.oscDecayMs-172)<1 && std::abs(p.noiseDecayMs-168)<1,"geometric decay times");
    z[fonic::Morph]=0;
    plan.apply(p,z,1,0,false);
    CHECK(p.pitchModShape==2 && p.pitchModRate==123,"shape and rate latch together");
    plan.apply(p,z,1,0,true);
    CHECK(p.pitchModShape==0 && p.oscDecayMs==71,"endpoint A");
}

void panelText()
{
    using tpl::Canvas;
    using tpl::Font;
    constexpr uint32_t paper = 0xffffffff, ink = 0xff000000;
    for (auto face : {Font::Small, Font::Body, Font::Title, Font::ClassicTitle})
    {
        CHECK(Canvas::textWidth("111.1",face) == Canvas::textWidth("808.8",face), "digits move while turning");
        CHECK(Canvas::textWidth("iii",face) < Canvas::textWidth("WWW",face), "letter spacing");
        std::vector<uint32_t> pixels(64*26, paper);
        Canvas c(pixels.data(),60,26,64);
        const tpl::Rect clip{3,4,45,13};
        c.setClip(clip);
        c.text(0,2,"Velocity 20.00 kHz",ink,face);
        int partial = 0;
        for (int y=0; y<26; ++y)
            for (int x=0; x<64; ++x)
            {
                const auto pixel = pixels[y*64+x];
                if (!clip.contains(x,y)) CHECK(pixel == paper,"text outside clip at %d,%d",x,y);
                else if (pixel != paper && pixel != ink) ++partial;
            }
        CHECK(partial > 0, "letter edges have no intermediate coverage");
    }
    CHECK(Canvas::textWidth("999.9 ms") <= 50, "adjacent envelope times need a gap");
    CHECK(Canvas::textWidth("velocity",Font::Title) <= 74, "velocity title must fit with its arrow");
}

void skins()
{
    Fonic f;
    f.tap(320, 270);
    const auto sound = f.save();
    const auto classic = f.look(0, 0, 780, 285);
    const auto page = f.page;
    f.tap(120, 16);
    f.tap(750, 234); // Scroll without loading a preset.
    const auto list = f.look(0, 36, 780, 249);
    f.tap(385, 18);
    CHECK(f.look(0, 36, 780, 249) == list, "Classic is already selected");
    f.tap(470, 18);
    CHECK(f.look(0, 36, 780, 249) != list, "switch repaints the open menu");
    f.tap(385, 18);
    CHECK(f.look(0, 36, 780, 249) == list, "switch back keeps the bank position");
    f.tap(470, 18);
    f.tap(700, 15);
    const auto desktop = f.look(0, 0, 780, 285);
    CHECK(desktop != classic && f.look(0, 36, 780, 249) != list, "Desktop panel after Close");
    CHECK(f.save() == sound && f.page == page, "skin leaves sound and encoders alone");
    f.screen->on_close(f.p);
    f.screen->on_open(f.p, 780, 285);
    CHECK(f.look(0, 0, 780, 285) == desktop, "reopening keeps the skin");
    Fonic other;
    other.tap(320, 270);
    CHECK(other.look(0, 0, 780, 285) == desktop, "new instance remembers Desktop");
    f.preset("bass-drum/ac-bd-china");
    other.preset("bass-drum/ac-bd-china");
    CHECK(f.name() == other.name(), "loading a preset keeps the skin");
    f.tap(120, 16);
    f.tap(385, 18);
    f.tap(700, 15);
    CHECK(f.name() != other.name(), "a second open editor keeps its current appearance");
    other.screen->on_close(other.p);
    other.screen->on_open(other.p, 780, 285);
    CHECK(f.look(0, 0, 780, 285) == other.look(0, 0, 780, 285), "reopened editor picks up Classic");
    CHECK(f.save() == other.save(), "skin choice stays out of preset data");
}

#ifndef _WIN32
// A disposable stick inside the test build. Exercise matched CLAP entry pairs, including
// a full unload/reload, so an in-memory cache cannot pass the persistence check by itself.
void skinOnDisk()
{
    char cwd[PATH_MAX], dir[] = "fonic-skin-XXXXXX";
    if (!getcwd(cwd, sizeof cwd) || !mkdtemp(dir))
    {
        CHECK(false, "create skin test directory");
        return;
    }
    const std::string root = std::string(cwd) + "/" + dir;
    const std::string plugins = root + "/Plugins", file = plugins + "/.fonic-skin";
    const std::string binary = plugins + "/Drums/Fonic.clap";
    const std::string offline = root + "/offline";
    CHECK(mkdir(plugins.c_str(),0700) == 0, "create Plugins directory");
    const auto start = [&] { CHECK(clap_entry.init(binary.c_str()), "initialize from stick"); };
    std::vector<uint32_t> classic, desktop;
    start();
    start();
    clap_entry.deinit();
    {
        Fonic f;
        classic = f.name();
        f.tap(120,16);
        f.tap(385,18);
        CHECK(access(file.c_str(),F_OK) != 0, "first open and tapping default write nothing");
        f.tap(470,18);
        f.tap(700,15);
        desktop = f.name();
        CHECK(desktop != classic && access(file.c_str(),F_OK) == 0, "Desktop saved on selection");
    }
    clap_entry.deinit();
    start();
    {
        Fonic f;
        CHECK(f.name() == desktop, "Desktop survives a fresh library load");
        f.tap(120,16);
        CHECK(std::rename(plugins.c_str(),offline.c_str()) == 0, "simulate unavailable stick");
        f.tap(385,18);
        const auto warning = f.look(180,6,128,26);
        CHECK(std::rename(offline.c_str(),plugins.c_str()) == 0, "restore test stick");
        f.tap(385,18);
        CHECK(f.look(180,6,128,26) != warning, "successful retry clears the warning");
        f.tap(700,15);
        CHECK(f.name() == classic, "retry keeps the requested skin");
    }
    clap_entry.deinit();
    start();
    {
        Fonic f;
        CHECK(f.name() == classic, "Classic survives a fresh library load");
    }
    clap_entry.deinit();
    if (auto* fp = std::fopen(file.c_str(), "wb"))
    {
        std::fputs("desktop\ninvalid",fp);
        std::fclose(fp);
    }
    else CHECK(false, "make malformed preference");
    start();
    {
        Fonic f;
        CHECK(f.name() == classic, "malformed preference defaults to Classic");
    }
    clap_entry.deinit();
    CHECK(unlink(file.c_str()) == 0 && rmdir(plugins.c_str()) == 0 && rmdir(dir) == 0,
          "clean preference directory without any stray files");
}
#endif

void longNames(bool desktop)
{
    // The longest key and scale stand clear of their field's label: letters are at most three columns apart.
    Fonic f;
    if (desktop)
    {
        f.tap(120, 16);
        f.tap(470, 18);
        f.tap(700, 15);
    }
    f.set(kKey, 1);
    f.set(kScale, 4);
    CHECK(f.text(kKey, 1) == "C#" && f.text(kScale, 4) == "Mixolydian", "the longest names have moved");
    const struct { const char* name; int from, to; } kFields[] = {{"KEY", 16, 50}, {"SCALE", 80, 172}};
    for (const auto& field : kFields)
    {
        const auto blank = f.look(field.from - 3, 41, 1, 7);
        int run = 0, widest = 0;
        for (int x = field.from; x < field.to; ++x)
        {
            run = f.look(x, 41, 1, 7) == blank ? run + 1 : 0;
            widest = std::max(widest, run);
        }
        CHECK(widest >= 4 && widest < 12, "%s and its value are %d columns apart", field.name, widest);
    }
}
} // namespace

int main()
{
    if (! clap_entry.init("host")) return 1;
    {
        Fonic f;
        const auto original = f.save();
        for (int id : {33,39,40,63,64,65}) f.set(id,1.25);
        const auto changed = f.save();
        CHECK(changed[0]==2 && original[0]==1,"state versions");
        Fonic copy;
        CHECK(copy.load(changed) && copy.save()==changed,"extended state round trip");
        stateErrors(copy,changed);
        CHECK(copy.load(original) && copy.save()==original,"legacy bytes restore neutral settings");
    }
    valueText();
    changedTexts();
    presetName();
    fluxBank();
    browser();
    gestures();
    snapMenu();
    litPage();
    panelText();
    skins();
    longNames(false);
    longNames(true);
    legacyScreen();
    performance();
    clap_entry.deinit();
#ifndef _WIN32
    skinOnDisk();
#endif
    std::printf(failures ? "host test FAILED (%d)\n" : "host test passed\n", failures);
    return failures ? 1 : 0;
}

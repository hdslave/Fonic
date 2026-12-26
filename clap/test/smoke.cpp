// SPDX-License-Identifier: MIT
// Host-less smoke test: drives clap_entry like a host (no desktop CLAP host needed) and checks the things the
// SP-16 standard cares about: ports, params, sound, NOTE_END, choke, sleep, state, block-split invariance.
// This does NOT replace sp16plugins-check (conformance kit); run that too on Linux/macOS or in the toolchain image.
#include <clap/clap.h>
#include <sixteen/screen.h>
#include <sixteen/screen-v1.h>
#include "snap.h"
#include "presets.h"
#include "AdvancedControls.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" const clap_plugin_entry_t clap_entry;

namespace
{
int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++failures; std::printf("FAIL %s:%d  %s  ", __FILE__, __LINE__, #cond); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct Events
{
    std::vector<clap_event_note_t> notes;
    std::vector<clap_event_param_value_t> params;
    std::vector<clap_event_transport_t> tempos;
    std::vector<clap_event_note_expression_t> expression;
    void pressure(uint32_t t, int id, double value, int key=-1)
    {
        clap_event_note_expression_t e{};
        e.header = {sizeof e, t, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_EXPRESSION, 0};
        e.note_id = -1; e.key = (int16_t)key; e.expression_id = id; e.value = value;
        expression.push_back(e);
    }
    std::vector<clap_event_param_gesture_t> gestures;
    std::vector<const clap_event_header_t*> list;
    clap_input_events_t in{};
    clap_output_events_t out{};
    int noteEnds = 0;
    uint32_t lastEnd = 0;

    Events()
    {
        in.ctx = this;
        in.size = [](const clap_input_events_t* l) -> uint32_t { return (uint32_t) static_cast<Events*>(l->ctx)->list.size(); };
        in.get = [](const clap_input_events_t* l, uint32_t i) { return static_cast<Events*>(l->ctx)->list[i]; };
        out.ctx = this;
        out.try_push = [](const clap_output_events_t* l, const clap_event_header_t* h)
        {
            if (h->type == CLAP_EVENT_NOTE_END)
            {
                auto& e = *static_cast<Events*>(l->ctx);
                ++e.noteEnds;
                e.lastEnd = h->time;
            }
            return true;
        };
    }
    void clear() { expression.clear(); notes.clear(); params.clear(); tempos.clear(); gestures.clear(); list.clear(); }
    void tempo(uint32_t time, double bpm)
    {
        clap_event_transport_t t{};
        t.header = {sizeof t, time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0};
        t.flags = CLAP_TRANSPORT_HAS_TEMPO;
        t.tempo = bpm;
        tempos.push_back(t);
    }
    void note(uint16_t type, uint32_t time, int key, double vel = 1.0, int noteId = 7)
    {
        clap_event_note_t n{};
        n.header = {sizeof n, time, CLAP_CORE_EVENT_SPACE_ID, type, 0};
        n.note_id = noteId; n.port_index = 0; n.channel = 0; n.key = (int16_t) key; n.velocity = vel;
        notes.push_back(n);
    }
    void param(uint32_t time, clap_id id, double v)
    {
        clap_event_param_value_t p{};
        p.header = {sizeof p, time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
        p.param_id = id; p.note_id = -1; p.port_index = -1; p.channel = -1; p.key = -1; p.value = v;
        params.push_back(p);
    }
    void turn(clap_id id) // the host starts an encoder turn
    {
        clap_event_param_gesture_t g{};
        g.header = {sizeof g, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_GESTURE_BEGIN, 0};
        g.param_id = id;
        gestures.push_back(g);
    }
    void seal() // events must be time-ordered; this test only adds them in order
    {
        list.clear();
        for (auto& g : gestures) list.push_back(&g.header);
        for (auto& p : params) list.push_back(&p.header); // a value sent with a note at the same frame applies to it
        for (auto& t : tempos) list.push_back(&t.header);
        for (auto& n : notes) list.push_back(&n.header);
        for (auto& e : expression) list.push_back(&e.header);
        for (size_t i = 1; i < list.size(); ++i)
            for (size_t j = i; j > 0 && list[j - 1]->time > list[j]->time; --j) std::swap(list[j - 1], list[j]);
    }
};

const clap_host_t kHost = {CLAP_VERSION_INIT, nullptr, "smoke", "test", "", "0",
                           [](const clap_host_t*, const char*) -> const void* { return nullptr; },
                           [](const clap_host_t*) {}, [](const clap_host_t*) {}, [](const clap_host_t*) {}};

struct Run
{
    const clap_plugin_t* p = nullptr;
    Events ev;
    std::vector<float> l, r;
    clap_process_status last = CLAP_PROCESS_CONTINUE;

    // Renders `frames` in blocks of `block`; events are re-timed by the caller before each call via `ev`.
    void process(uint32_t frames, double bpm = 0.0, bool mono = false)
    {
        l.assign(frames, 0.0f); r.assign(frames, 0.0f);
        float* ch[2] = {l.data(), r.data()};
        clap_audio_buffer_t out{};
        out.data32 = ch; out.channel_count = mono ? 1 : 2;
        clap_process_t pr{};
        pr.steady_time = -1; pr.frames_count = frames;
        pr.audio_outputs = &out; pr.audio_outputs_count = 1;
        clap_event_transport_t transport{};
        if (bpm > 0.0)
        {
            transport.flags = CLAP_TRANSPORT_HAS_TEMPO;
            transport.tempo = bpm;
            pr.transport = &transport;
        }
        ev.seal();
        pr.in_events = &ev.in; pr.out_events = &ev.out;
        last = p->process(p, &pr);
    }
};

// The same host with clap.remote-controls: it keeps the page the plug-in asks for.
int suggestions = 0;
clap_id suggested = CLAP_INVALID_ID;
const clap_host_remote_controls_t kHostPages = {[](const clap_host_t*) {},
                                                [](const clap_host_t*, clap_id page) { ++suggestions; suggested = page; }};
const clap_host_t kPageHost = {CLAP_VERSION_INIT, nullptr, "smoke", "test", "", "0",
                               [](const clap_host_t*, const char* id) -> const void* {
                                   return std::strcmp(id, CLAP_EXT_REMOTE_CONTROLS) ? nullptr : &kHostPages;
                               },
                               [](const clap_host_t*) {}, [](const clap_host_t*) {}, [](const clap_host_t*) {}};

const clap_plugin_t* make(double sr, const clap_host_t& host = kHost)
{
    const auto* f = static_cast<const clap_plugin_factory_t*>(clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID));
    const auto* d = f->get_plugin_descriptor(f, 0);
    const clap_plugin_t* p = f->create_plugin(f, &host, d->id);
    p->init(p);
    p->activate(p, sr, 1, 2048);
    p->start_processing(p);
    return p;
}

double peak(const std::vector<float>& v, size_t a = 0, size_t b = (size_t) -1)
{
    double m = 0;
    for (size_t i = a; i < v.size() && i < b; ++i) { if (! std::isfinite(v[i])) return 1e9; m = std::fmax(m, std::fabs(v[i])); }
    return m;
}
} // namespace

int main()
{
    CHECK(clap_entry.init("."), "entry init");
    const double sr = 44100;
    Run a;
    a.p = make(sr);

    // extensions
    const auto* ap = (const clap_plugin_audio_ports_t*) a.p->get_extension(a.p, CLAP_EXT_AUDIO_PORTS);
    const auto* np = (const clap_plugin_note_ports_t*) a.p->get_extension(a.p, CLAP_EXT_NOTE_PORTS);
    const auto* pa = (const clap_plugin_params_t*) a.p->get_extension(a.p, CLAP_EXT_PARAMS);
    const auto* st = (const clap_plugin_state_t*) a.p->get_extension(a.p, CLAP_EXT_STATE);
    const auto* rc = (const clap_plugin_remote_controls_t*) a.p->get_extension(a.p, CLAP_EXT_REMOTE_CONTROLS);
    CHECK(ap && np && pa && st && rc, "extensions present");
    CHECK(ap->count(a.p, false) == 1 && ap->count(a.p, true) == 0, "one output port, no input");
    CHECK(np->count(a.p, true) == 1, "one note input");
    const uint32_t nParams = pa->count(a.p);
    CHECK(nParams == 66, "param count %u", nParams);
    for (uint32_t i = 0; i < nParams; ++i)
    {
        clap_param_info_t info;
        char text[64] = {};
        CHECK(pa->get_info(a.p, i, &info), "info %u", i);
        CHECK(pa->value_to_text(a.p, info.id, info.default_value, text, sizeof text) && text[0], "text of %s", info.name);
        CHECK(info.default_value >= info.min_value && info.default_value <= info.max_value, "default range %s", info.name);
    }
    CHECK(rc->count(a.p) == 12, "twelve encoder pages");
    {   // The public name moved to Fonic in 0.1.16; the id stays, because projects find the plug-in by it.
        const auto* f = static_cast<const clap_plugin_factory_t*>(clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID));
        const auto* d = f->get_plugin_descriptor(f, 0);
        CHECK(! std::strcmp(d->id, "io.github.minitonic.minitonic"), "plug-in id kept (%s)", d->id);
        CHECK(! std::strcmp(d->name, "Fonic"), "plug-in name (%s)", d->name);
        CHECK(! std::strcmp(d->version, FONIC_VERSION), "descriptor %s, project %s", d->version, FONIC_VERSION);
    }
    {   // The encoder pages, slot by slot. Slots 1-6 are the encoders, slot 7 is SHIFT + encoder 1.
        const clap_id no = CLAP_INVALID_ID;
        const struct { const char* name; clap_id ids[CLAP_REMOTE_CONTROLS_COUNT]; } kExpected[] = {
            {"Output", {14, 15, 17, 16, 18, 19, no, no}},    // Mix, EQ Freq, Distort, EQ Gain, Level, Pan
            {"Oscillator", {0, 1, 3, 4, 5, 6, 2, no}},       // Waveform, Freq, Mod Amount, Mod Rate, Attack, Decay, Shape
            {"Noise", {7, 8, 9, 10, 11, 12, 13, no}},        // Mode, Freq, Q, Env Shape, Attack, Decay, Stereo
            {"Velocity", {20, 21, 22, 33, 34, 35, no, no}},  // Osc, Noise, Mod
            {"Snap Pitch", {23, 24, 25, 26, 27, 28, no, no}},
            {"Snap Time", {29, 30, 31, 32, no, no, no, no}},
            {"Filter", {36,37,38,39,40,41,no,no}}, {"Play", {42,43,44,45,46,47,no,no}},
            {"Perform", {48,49,50,no,no,no,no,no}}, {"Pitch + Clap", {51,52,53,54,55,no,no,no}},
            {"Attack", {56,57,58,59,60,61,no,no}}, {"Oscillator 2", {62,63,64,65,no,no,no,no}}};
        uint32_t i = 0;
        for (const auto& want : kExpected)
        {
            clap_remote_controls_page_t page{};
            CHECK(rc->get(a.p, i, &page) && page.page_id == i, "encoder page %u", i);
            CHECK(! std::strcmp(page.page_name, want.name), "page %u is %s", i, page.page_name);
            for (int k = 0; k < CLAP_REMOTE_CONTROLS_COUNT; ++k)
                CHECK(page.param_ids[k] == want.ids[k], "%s slot %d has parameter %u", want.name, k + 1, page.param_ids[k]);
            ++i;
        }
    }

    {
        Run gated;
        gated.p = make(sr);
        gated.ev.param(0,42,1);
        gated.ev.param(0,43,1);
        gated.ev.note(CLAP_EVENT_NOTE_ON,0,60,1,9);
        gated.ev.note(CLAP_EVENT_NOTE_ON,12,60,1,10);
        gated.ev.note(CLAP_EVENT_NOTE_OFF,19,60,1,9);
        gated.process(128);
        CHECK(gated.ev.noteEnds == 1 && peak(gated.l,90)>0, "old off cannot release the replacement");
        gated.ev.clear();
        gated.ev.note(CLAP_EVENT_NOTE_OFF,3,60,1,10);
        gated.process(64);
        CHECK(gated.ev.noteEnds == 2 && gated.ev.lastEnd == 47 && peak(gated.l,47)==0 &&
              gated.last == CLAP_PROCESS_SLEEP, "1ms gated release ends once at its last frame");
        gated.p->stop_processing(gated.p); gated.p->deactivate(gated.p); gated.p->destroy(gated.p);
    }
    auto play = [&](std::initializer_list<std::pair<int,double>> values, int split, float velocity,
                    int expression = -1, int key = -1) {
        Run run;
        run.p = make(sr);
        run.ev.param(0,8,0.6);
        for (auto v : values) run.ev.param(0,v.first,v.second);
        run.ev.note(CLAP_EVENT_NOTE_ON,0,55,velocity);
        if (expression >= 0) run.ev.pressure(0,expression,1,key);
        std::vector<float> result;
        for (int i=0; i<4096; i+=split)
        {
            run.process(std::min(4096-i,split));
            run.ev.clear();
            for (size_t j=0;j<run.l.size();++j)
            {
                result.push_back(run.l[j]);
                result.push_back(run.r[j]);
            }
        }
        run.p->stop_processing(run.p); run.p->deactivate(run.p); run.p->destroy(run.p);
        return result;
    };
    const auto dry = play({},64,0.4f);
    for (int id : {33,34,35,36,37,40,41})
    {
        const auto enabled = play({{id,1}},64,0.4f);
        CHECK(enabled != dry && peak(enabled)<10, "route %d audible and finite",id);
        CHECK(enabled == play({{id,1}},37,0.4f), "route %d follows the hit clock",id);
        if (id <= 35) CHECK(dry == play({{id,1}},64,1.f), "full velocity unchanged %d",id);
    }
    auto effect = [&](std::initializer_list<std::pair<int,double>> a, const char* name) {
        const auto audio = play(a,64,0.4f);
        CHECK(audio != dry && std::all_of(audio.begin(),audio.end(),[](float x) {
            return std::isfinite(x) && std::fabs(x)<10; }),"%s sounds and stays finite",name);
        for (int n : {1,2,3,4,7,15,37})
            CHECK(audio == play(a,n,0.4f),"%s partition %d",name,n);
    };
    effect({{51,36},{52,33},{2,1},{3,0.63}},"sweep and sine");
    effect({{51,-48},{52,2},{2,2},{3,0.63}},"sweep and random");
    effect({{64,75},{62,1.5},{63,-54}},"ratio oscillator");
    CHECK(play({{62,9},{63,-75}},64,0.4f)==dry,"silent oscillator skips its ratio");
    effect({{65,75}},"FM only");
    effect({{51,72},{62,16},{64,75},{65,100},{13,1},{58,40},{61,75},{37,-5},{0,2},{9,1}},"combined extreme");
    effect({{56,90}},"phase");
    effect({{57,50}},"jitter");
    effect({{58,60},{59,5555},{60,6}},"click");
    effect({{61,75}},"punch");
    effect({{10,2},{53,5},{54,13.5},{55,1.4}},"manual clap");
    CHECK(play({{10,2},{53,1}},64,0.4f)==dry,"single burst goes straight to tail");
    CHECK(play({{10,2},{11,0.5}},64,0.4f)==play({{10,2},{11,0.5},{54,3},{55,1}},64,0.4f),"Auto ignores manual settings");
    CHECK(play({{44,1}},64,0.4f,CLAP_NOTE_EXPRESSION_TUNING) != dry,"tuning moves the pitch");
    CHECK(play({},64,0.4f,CLAP_NOTE_EXPRESSION_TUNING) == dry,"opt-in bend");
    CHECK(play({{47,1},{48,30}},64,0.4f,CLAP_NOTE_EXPRESSION_PRESSURE) != dry,"channel pressure");
    CHECK(play({{47,1},{48,30}},64,0.4f,CLAP_NOTE_EXPRESSION_PRESSURE,33) == dry,"unrelated key");

    // An unrouted event can share a render span, but its channel value
    // must still reach a later note when routing is switched on.
    for (int kind : {CLAP_NOTE_EXPRESSION_PRESSURE,CLAP_NOTE_EXPRESSION_TUNING})
    {
        auto routed = [&](int when) {
            Run r;
            r.p = make(sr);
            r.ev.note(CLAP_EVENT_NOTE_ON,0,53);
            if (when >= 0) r.ev.pressure(when,kind,kind == CLAP_NOTE_EXPRESSION_PRESSURE ? 1 : 7);
            r.ev.param(49,44,1);
            r.ev.param(49,47,3);
            r.ev.param(49,48,100);
            r.ev.note(CLAP_EVENT_NOTE_ON,50,60);
            r.process(256);
            r.p->stop_processing(r.p); r.p->deactivate(r.p); r.p->destroy(r.p);
            return r.l;
        };
        const auto delayed = routed(32);
        CHECK(delayed == routed(49) && delayed != routed(-1),"cached channel expression %d",kind);
    }

    // An overlapping legato note keeps its decay. After a release the next
    // strike gets new times even if the previous envelope is still sounding.
    {
        Run r;
        r.p = make(sr);
        const auto* ui = static_cast<const sixteen_plugin_screen_v1_t*>(r.p->get_extension(r.p,SIXTEEN_EXT_SCREEN_V1));
        ui->on_open(r.p);
        ui->selector_push(r.p);
        ui->touch(r.p,SIXTEEN_TOUCH_DOWN,450,15); // Velocity
        ui->touch(r.p,SIXTEEN_TOUCH_UP,450,15);
        std::vector<uint32_t> pixels(780*285);
        sixteen_screen_surface_v1_t surface{pixels.data(),780,285,780,0};
        auto hitDisplay = [&] {
            r.process(64);
            r.ev.clear();
            ui->render(r.p,&surface,true);
            return std::vector<uint32_t>(pixels.begin()+780*156,pixels.begin()+780*178);
        };
        r.ev.param(0,33,2);
        r.ev.param(0,45,1);
        r.ev.note(CLAP_EVENT_NOTE_ON,0,60,1);
        const auto first = hitDisplay();
        r.ev.note(CLAP_EVENT_NOTE_ON,0,62,0.4);
        CHECK(hitDisplay()==first,"legato retains decay readout");
        r.ev.note(CLAP_EVENT_NOTE_OFF,0,62);
        r.ev.note(CLAP_EVENT_NOTE_ON,0,62,0.4);
        CHECK(hitDisplay()!=first,"release then retrigger refreshes decay readout");
        ui->on_close(r.p);
        r.p->stop_processing(r.p); r.p->deactivate(r.p); r.p->destroy(r.p);
    }

    // Drive the actual screen, state handoff and note path together.
    auto paired = [&](double position, int listen, bool lock, float velocity, int route) {
        Run r;
        r.p = make(sr);
        const auto* ui = static_cast<const sixteen_plugin_screen_t*>(r.p->get_extension(r.p,SIXTEEN_EXT_SCREEN));
        ui->on_open(r.p,780,285);
        r.ev.param(0,8,0.6);
        r.ev.param(0,64,77);
        r.ev.param(0,65,32);
        r.process(64);
        r.ev.clear();
        ui->selector_push(r.p);
        const auto tap = [&](int x, int y) {
            ui->touch(r.p,SIXTEEN_TOUCH_DOWN,x,y);
            ui->touch(r.p,SIXTEEN_TOUCH_UP,x,y);
        };
        tap(50,232);
        if (lock) { tap(705,45); tap(48,262); }
        if (listen) tap(48+97*(listen+2),232);
        r.ev.param(0,64,0); r.ev.param(0,65,0); r.ev.param(0,49,position);
        if (route == 1) r.ev.param(0,50,-100);
        if (route == 2)
        {
            r.ev.param(0,47,4); r.ev.param(0,48,100);
            r.ev.pressure(0,CLAP_NOTE_EXPRESSION_PRESSURE,1);
            r.process(1); r.ev.clear();
        }
        r.ev.note(CLAP_EVENT_NOTE_ON,0,55,velocity);
        std::vector<float> result;
        for (int i=0; i<64; ++i)
        {
            r.process(64);
            r.ev.clear();
            for (int j=0;j<64;++j)
            {
                result.push_back(r.l[j]);
                result.push_back(r.r[j]);
            }
        }
        ui->on_close(r.p);
        r.p->stop_processing(r.p); r.p->deactivate(r.p); r.p->destroy(r.p);
        return result;
    };
    const auto endpoint = play({{64,77},{65,32}},64,0.4f);
    CHECK(paired(0,0,false,.4f,0)==dry,"A at zero");
    CHECK(paired(100,0,false,.4f,0)==endpoint,"B at maximum");
    CHECK(paired(90,1,false,.4f,0)==dry && paired(0,2,false,.4f,0)==endpoint,"audition A or B");
    CHECK(paired(100,0,true,.4f,0)==dry,"locked page excludes both upper rows");
    CHECK(paired(0,0,false,0,1)==endpoint && paired(0,0,false,.4f,2)==endpoint,
          "velocity and pre-note pressure reach B");
    for (int id : {7,-1})
    {
        Run r;
        r.p = make(sr);
        r.ev.param(0,42,1); r.ev.param(0,43,900);
        r.ev.param(0,45,1); r.ev.param(0,46,10);
        r.ev.note(CLAP_EVENT_NOTE_ON,0,48,1,6);
        r.ev.note(CLAP_EVENT_NOTE_ON,32,55,1,7);
        r.ev.note(CLAP_EVENT_NOTE_OFF,33,48,0,6);
        r.ev.note(CLAP_EVENT_NOTE_CHOKE,35,55,0,8);
        r.process(128);
        CHECK(r.ev.noteEnds==1 && peak(r.l,100)>0,"ignore late release and wrong choke");
        r.ev.clear();
        r.ev.note(CLAP_EVENT_NOTE_OFF,0,-1,0,-1);
        r.ev.note(CLAP_EVENT_NOTE_CHOKE,5,id<0?-1:55,0,id);
        if (id < 0) r.ev.notes.back().port_index = r.ev.notes.back().channel = -1;
        r.process(128);
        CHECK(r.ev.noteEnds==2 && r.ev.lastEnd==68 && peak(r.l,69)==0 &&
              r.last==CLAP_PROCESS_SLEEP,"choke %d overrides release",id);
        r.p->stop_processing(r.p); r.p->deactivate(r.p); r.p->destroy(r.p);
    }

    // a hit sounds, ends exactly once, and the plug-in then sleeps
    a.ev.note(CLAP_EVENT_NOTE_ON, 0, 60);
    a.process(64);
    CHECK(peak(a.l) > 0.01 && peak(a.l) < 1e8, "peak %f", peak(a.l));
    a.ev.clear();
    CHECK(a.last == CLAP_PROCESS_CONTINUE, "keeps processing while sounding");
    for (int b = 0; b < 700 && a.ev.noteEnds == 0; ++b) a.process(64);
    CHECK(a.ev.noteEnds == 1, "NOTE_END after the hit, got %d", a.ev.noteEnds);
    a.process(64);
    CHECK(a.last == CLAP_PROCESS_SLEEP, "sleeps once silent");
    CHECK(peak(a.l) == 0.0 && peak(a.r) == 0.0, "silent after the end");

    // retrigger ends the previous note; choke fades out within 64 frames
    a.ev.noteEnds = 0;
    a.ev.note(CLAP_EVENT_NOTE_ON, 0, 60, 1.0, 1);
    a.ev.note(CLAP_EVENT_NOTE_ON, 10, 62, 1.0, 2);
    a.process(64);
    CHECK(a.ev.noteEnds == 1, "retrigger ends previous note (%d)", a.ev.noteEnds);
    a.ev.clear();
    a.ev.note(CLAP_EVENT_NOTE_CHOKE, 0, -1, 0, -1);
    a.process(64);
    a.ev.clear();
    a.process(64);
    CHECK(peak(a.l) == 0.0, "choked voice silent after fade");
    CHECK(a.ev.noteEnds == 2, "choke ends the note (%d)", a.ev.noteEnds);

    // level parameter at minimum silences output
    a.ev.clear();
    a.ev.param(0, 18 /*Level*/, 0.0);
    a.ev.note(CLAP_EVENT_NOTE_ON, 0, 60);
    a.process(256);
    CHECK(peak(a.l) == 0.0, "level at -60 dB is silent");
    a.ev.clear();

    // state round trip
    a.ev.param(0, 1 /*OSC Freq*/, 0.8);
    a.process(64);
    a.ev.clear();
    std::vector<uint8_t> blob;
    clap_ostream_t os{&blob, [](const clap_ostream_t* s, const void* buf, uint64_t n) -> int64_t
                      { auto* v = static_cast<std::vector<uint8_t>*>(s->ctx); v->insert(v->end(), (const uint8_t*) buf, (const uint8_t*) buf + n); return (int64_t) n; }};
    CHECK(st->save(a.p, &os) && blob.size() > 3, "state saves");
    Run b;
    b.p = make(sr);
    size_t off = 0;
    clap_istream_t is{&blob, [](const clap_istream_t* s, void* buf, uint64_t n) -> int64_t
                      { return 0; }};
    struct Cursor { std::vector<uint8_t>* v; size_t* off; } cur{&blob, &off};
    is.ctx = &cur;
    is.read = [](const clap_istream_t* s, void* buf, uint64_t n) -> int64_t
    {
        auto* c = static_cast<Cursor*>(s->ctx);
        const size_t left = c->v->size() - *c->off, take = n < left ? (size_t) n : left;
        std::memcpy(buf, c->v->data() + *c->off, take);
        *c->off += take;
        return (int64_t) take;
    };
    CHECK(((const clap_plugin_state_t*) b.p->get_extension(b.p, CLAP_EXT_STATE))->load(b.p, &is), "state loads");
    double v = 0;
    ((const clap_plugin_params_t*) b.p->get_extension(b.p, CLAP_EXT_PARAMS))->get_value(b.p, 1, &v);
    CHECK(std::fabs(v - 0.8) < 1e-12, "restored OSC Freq %f", v);

    // presets: the discovery factory lists them and clap.preset-load applies one
    const auto* pf = static_cast<const clap_preset_discovery_factory_t*>(clap_entry.get_factory(CLAP_PRESET_DISCOVERY_FACTORY_ID));
    CHECK(pf && pf->count(pf) == 1, "preset discovery factory");
    const clap_preset_discovery_provider_t* prov = nullptr;
    if (pf)
    {
        clap_preset_discovery_indexer_t indexer{};
        indexer.declare_location = [](const clap_preset_discovery_indexer_t*, const clap_preset_discovery_location_t* l) {
            CHECK(! std::strcmp(l->name, "Fonic"), "preset location name (%s)", l->name);
            return true;
        };
        indexer.declare_filetype = [](const clap_preset_discovery_indexer_t*, const clap_preset_discovery_filetype_t*) { return true; };
        indexer.declare_soundpack = [](const clap_preset_discovery_indexer_t*, const clap_preset_discovery_soundpack_t*) { return true; };
        indexer.get_extension = [](const clap_preset_discovery_indexer_t*, const char*) -> const void* { return nullptr; };
        const auto* pd = pf->get_descriptor(pf, 0);
        CHECK(! std::strcmp(pd->id, "io.github.minitonic.minitonic.presets"), "provider id kept (%s)", pd->id);
        CHECK(! std::strcmp(pd->name, "Fonic presets"), "provider name (%s)", pd->name);
        prov = pf->create(pf, &indexer, pd->id);
        CHECK(prov && prov->init(prov), "preset provider init");
        static int presets = 0;
        presets = 0;
        clap_preset_discovery_metadata_receiver_t recv{};
        recv.begin_preset = [](const clap_preset_discovery_metadata_receiver_t*, const char*, const char* key) {
            CHECK((std::strncmp(key, "flux/", 5) == 0) == (presets >= 430), "factory order at %s", key);
            ++presets;
            return true;
        };
        recv.on_error = [](const clap_preset_discovery_metadata_receiver_t*, int32_t, const char*) {};
        recv.add_plugin_id = [](const clap_preset_discovery_metadata_receiver_t*, const clap_universal_plugin_id_t*) {};
        recv.set_soundpack_id = [](const clap_preset_discovery_metadata_receiver_t*, const char*) {};
        recv.set_flags = [](const clap_preset_discovery_metadata_receiver_t*, uint32_t) {};
        recv.add_creator = [](const clap_preset_discovery_metadata_receiver_t*, const char*) {};
        recv.set_description = [](const clap_preset_discovery_metadata_receiver_t*, const char*) {};
        recv.set_timestamps = [](const clap_preset_discovery_metadata_receiver_t*, clap_timestamp, clap_timestamp) {};
        recv.add_feature = [](const clap_preset_discovery_metadata_receiver_t*, const char*) {};
        recv.add_extra_info = [](const clap_preset_discovery_metadata_receiver_t*, const char*, const char*) {};
        CHECK(prov->get_metadata(prov, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, &recv), "provider metadata");
        CHECK(presets == 462, "%d presets listed", presets);
    }
    const auto* pl = (const clap_plugin_preset_load_t*) a.p->get_extension(a.p, CLAP_EXT_PRESET_LOAD);
    CHECK(pl != nullptr, "preset-load extension");
    if (pl)
    {
        // 'bass-drum/ac-bd-china' stores noiseFiltFreq at 1.0 (20 kHz); the default is 1.0 too, so use oscFreq 0.183.
        CHECK(pl->from_location(a.p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "bass-drum/ac-bd-china"), "preset loads");
        double v = 0;
        pa->get_value(a.p, 1, &v);
        CHECK(std::fabs(v - 0.183333) < 1e-4, "preset applied to OSC Freq (%f)", v);
        CHECK(! pl->from_location(a.p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "no-such-preset"), "bad key fails");
        // Old random modulation rounded to silence for these three patches.
        // Keep the shape and rate editable, with the bipolar depth centred.
        for (const char* key : {"effect/rd-unstablefx", "effect/sc-clock-nexus", "effect/sc-wiggly-bizzy"})
        {
            CHECK(pl->from_location(a.p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key), "%s loads", key);
            double shape, depth, rate;
            CHECK(pa->get_value(a.p, 2, &shape) && shape == 2 &&
                  pa->get_value(a.p, 3, &depth) && depth == 0.5 &&
                  pa->get_value(a.p, 4, &rate) && rate > 0, "%s steady tuning", key);
        }
        CHECK(pl->from_location(a.p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "effect/ds-aciddrips") &&
              pa->get_value(a.p, 3, &v) && v > 0.5, "slow active random modulation preserved");
        // restore defaults for the block-split test below
        pl->from_location(a.p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "bass-drum/ac-bd-back");
    }
    if (prov)
        prov->destroy(prov);

    // screen: version 2 renders into a canvas, a touch drag edits the filter, nothing crashes
    const auto* scr = (const sixteen_plugin_screen_t*) a.p->get_extension(a.p, "org.sixteen.screen/2");
    CHECK(scr != nullptr, "screen extension v2");
    if (scr)
    {
        std::vector<uint32_t> pixels(780 * 285, 0);
        sixteen_plugin_screen_t mutableCopy = *scr;
        scr->on_open(a.p, 780, 285);
        sixteen_screen_surface_t surf{};
        surf.struct_size = sizeof surf;
        surf.version = 2;
        surf.pixels = pixels.data();
        surf.width = 780;
        surf.height = 285;
        surf.stride = 780;
        sixteen_screen_rect_t dirty[16];
        const uint32_t n = scr->render(a.p, &surf, true, dirty, 16);
        CHECK(n == 1 && dirty[0].width == 780, "full paint covers the canvas (%u)", n);
        unsigned nonzero = 0;
        for (uint32_t px : pixels) nonzero += px != 0;
        CHECK(nonzero > 20000, "pixels painted (%u)", nonzero);
        // The filter frequency rail sits at y 95 in the noise section.
        CHECK(scr->touch(a.p, 0, 600, 96), "touch down on the filter freq slider consumed");
        CHECK(scr->touch(a.p, 1, 640, 96), "drag consumed");
        CHECK(scr->touch(a.p, 2, 640, 96), "lift consumed");
        double fq = 0;
        pa->get_value(a.p, 8 /*noiseFiltFreq*/, &fq);
        CHECK(fq > 0.5 && fq < 1.0, "drag moved filter freq (%f)", fq);
        CHECK(scr->selector_turn(a.p, 1), "selector turn selects the next section");
        CHECK(! scr->selector_turn(a.p, 1), "no section after the last");
        // Presets button of the output section opens the browser; the first row loads the first preset.
        CHECK(scr->touch(a.p, 0, 120, 16), "preset button consumed");
        CHECK(scr->touch(a.p, 0, 300, 52), "browser row consumed");
        double wv = 0;
        pa->get_value(a.p, 1, &wv);
        CHECK(wv != 0.5, "browser row loaded a preset (osc freq %f)", wv);
        CHECK(scr->render(a.p, &surf, false, dirty, 16) >= 1, "browser paints");
        scr->touch(a.p, 0, 700, 15); // CLOSE the browser

        // The KEY drop-down: tap it, the menu opens, tapping the D row (index 2) sets the key to D.
        CHECK(scr->touch(a.p, 0, 20, 40), "key drop-down consumed");
        CHECK(scr->touch(a.p, 2, 20, 40), "key drop-down lift consumed");
        CHECK(scr->render(a.p, &surf, false, dirty, 16) >= 1, "popup paints");
        CHECK(scr->touch(a.p, 0, 350, 70), "key menu row consumed"); // row 2 (D) at y 62..80
        double key = -1;
        pa->get_value(a.p, 23 /*snapKey*/, &key);
        CHECK(key == 2.0, "key menu set the key to D (%f)", key);
        CHECK(scr->touch(a.p, 0, 20, 200), "tap outside the menu consumed"); // closes it

        // The OSC SNAP drop-down: open it and tap degree 1. Snap turns on with that degree in. The next tap takes it out.
        CHECK(scr->touch(a.p, 0, 220, 135), "snap drop-down consumed");
        CHECK(scr->touch(a.p, 2, 220, 135), "snap drop-down lift consumed");
        CHECK(scr->touch(a.p, 0, 350, 85), "degree row consumed"); // DEGREE 1 row at y 76..96
        double mask = 0, ena = 0;
        pa->get_value(a.p, 26 /*snapOscDeg*/, &mask);
        pa->get_value(a.p, 25 /*snapOsc*/, &ena);
        CHECK(mask == 127.0, "degree 1 stays in the mask (%f)", mask);
        CHECK(ena == 1.0, "tapping a degree turns snap on (%f)", ena);
        scr->touch(a.p, 0, 350, 85);
        pa->get_value(a.p, 26 /*snapOscDeg*/, &mask);
        CHECK(mask == 126.0, "degree 1 toggled off in the mask (%f)", mask);
        scr->touch(a.p, 0, 350, 240); // DONE row closes the menu
        // Compare the retained surface against a new full paint. In
        // particular a host edit under a modal menu must leave it intact.
        auto compareFrame = [&](const char* what) {
            const auto old = pixels;
            surf.pixels = pixels.data();
            const auto count = scr->render(a.p, &surf, false, dirty, 1);
            CHECK(count == 1, "%s should repaint with one dirty rectangle", what);
            bool covered = count == 1;
            for (int i = 0; i < 780*285; ++i)
                if (pixels[i] != old[i])
                {
                    const auto& d = dirty[0];
                    if (i%780 < d.x || i%780 >= d.x+d.width || i/780 < d.y || i/780 >= d.y+d.height)
                        covered = false;
                }
            CHECK(covered, "%s dirty bounds", what);
            std::vector<uint32_t> fresh(pixels.size());
            surf.pixels = fresh.data();
            scr->render(a.p, &surf, true, dirty, 16);
            CHECK(fresh == pixels, "%s partial paint equals full", what);
            surf.pixels = pixels.data();
            CHECK(!scr->render(a.p, &surf, false, dirty, 16), "%s idle paint", what);
        };
        scr->render(a.p, &surf, true, dirty, 16);
        scr->touch(a.p, 0, 20, 40);
        compareFrame("open key popup");
        a.ev.clear();
        a.ev.param(0, 1, 0.269);
        a.process(64);
        compareFrame("automation behind popup");
        scr->touch(a.p, 0, 50, 210);
        compareFrame("dismiss menu");
        a.ev.clear();
        a.ev.param(0, 30, 1);
        a.ev.param(0, 6, 0.53);
        a.process(64, 120);
        compareFrame("enable oscillator decay sync");
        a.ev.clear();
        a.process(64, 91);
        compareFrame("tempo change with time sync");

        // Select a different category, then step in it with the encoder.
        scr->touch(a.p, 0, 120, 16);
        scr->touch(a.p, 0, 65, 88);
        compareFrame("change browser category");
        scr->selector_turn(a.p, 1);
        compareFrame("select preset in new category");
        scr->touch(a.p, 0, 700, 15);
        compareFrame("close browser");
        scr->on_close(a.p);
    }

    {   // The controls on the panel, in reading order, are encoders 1 to 6 of their page: a drag on each one on the
        // screen moves the parameter in that slot and no other.
        Run d;
        d.p = make(sr);
        const auto* ds = (const sixteen_plugin_screen_t*) d.p->get_extension(d.p, SIXTEEN_EXT_SCREEN);
        ds->on_open(d.p, 780, 285);
        const struct { uint32_t page; int count; int at[6][2]; } kPanel[] = {
            {0, 6, {{100, 82}, {100, 114}, {51, 154}, {148, 154}, {51, 217}, {148, 217}}},
            {1, 6, {{322, 42}, {322, 95}, {304, 164}, {304, 222}, {363, 190}, {413, 190}}},
            {2, 6, {{568, 42}, {568, 95}, {484, 189}, {550, 191}, {609, 190}, {659, 190}}},
            {3, 3, {{735, 43}, {735, 128}, {735, 213}}}};
        for (const auto& section : kPanel)
        {
            clap_remote_controls_page_t page{};
            rc->get(d.p, section.page, &page);
            for (int k = 0; k < section.count; ++k)
            {
                double before[33], after[33];
                for (clap_id id = 0; id < 33; ++id) pa->get_value(d.p, id, before + id);
                const int x = section.at[k][0], y = section.at[k][1];
                ds->touch(d.p, SIXTEEN_TOUCH_DOWN, x, y);
                ds->touch(d.p, SIXTEEN_TOUCH_MOVE, x + 20, y - 40);
                ds->touch(d.p, SIXTEEN_TOUCH_UP, x + 20, y - 40);
                for (clap_id id = 0; id < 33; ++id) pa->get_value(d.p, id, after + id);
                for (clap_id id = 0; id < 33; ++id)
                    CHECK((after[id] != before[id]) == (id == page.param_ids[k]),
                          "%s encoder %d: parameter %u went from %f to %f", page.page_name, k + 1, id, before[id], after[id]);
            }
        }
        ds->on_close(d.p);
        d.p->stop_processing(d.p); d.p->deactivate(d.p); d.p->destroy(d.p);
    }

    {   // The host's encoders follow the lit section whenever the screen opens and whenever a section is tapped, also
        // when the plug-in had no section to change: the host's page may have moved in between (SPEC 6.2).
        Run d;
        d.p = make(sr, kPageHost);
        const auto* ds = (const sixteen_plugin_screen_t*) d.p->get_extension(d.p, SIXTEEN_EXT_SCREEN);
        std::vector<uint32_t> pixels(780 * 285);
        sixteen_screen_surface_t surf{};
        surf.struct_size = sizeof surf;
        surf.version = SIXTEEN_SCREEN_VERSION;
        surf.pixels = pixels.data();
        surf.width = 780;
        surf.height = 285;
        surf.stride = 780;
        sixteen_screen_rect_t dirty[16];
        auto expect = [&](clap_id page, const char* what) {
            CHECK(suggestions == 1 && suggested == page, "%s: %d suggestions, page %u", what, suggestions, suggested);
            suggestions = 0;
        };
        auto tap = [&](int x) {
            ds->touch(d.p, SIXTEEN_TOUCH_DOWN, x, 270); // below the controls of every section
            ds->touch(d.p, SIXTEEN_TOUCH_UP, x, 270);
        };
        auto hostTurns = [&](clap_id id) {
            d.ev.clear();
            d.ev.turn(id);
            d.process(64);
        };
        ds->on_open(d.p, 780, 285);
        expect(0, "opening on the first section");
        tap(100);
        expect(0, "tapping the lit first section");
        tap(320);
        expect(1, "tapping another section");
        tap(320);
        expect(1, "tapping it again");
        ds->on_close(d.p);
        ds->on_open(d.p, 780, 285);
        expect(1, "opening again");
        ds->on_close(d.p);
        hostTurns(14); // Mix, pinned to an encoder of the host's own, while the screen is closed: OUTPUT will be lit
        CHECK(suggestions == 0, "an encoder turn does not move the host's page");
        ds->on_open(d.p, 780, 285);
        expect(0, "opening after the host turned an encoder of another section");
        ds->render(d.p, &surf, true, dirty, 16);
        hostTurns(20); // Vel > OSC, and a tap before the next paint: the tap was last
        tap(560);
        expect(2, "tapping after an encoder turn");
        ds->render(d.p, &surf, false, dirty, 16);
        CHECK(ds->selector_turn(d.p, 1), "the tapped section stayed lit");
        expect(3, "the selector steps on from the tapped section");
        ds->on_close(d.p);
        d.p->stop_processing(d.p); d.p->deactivate(d.p); d.p->destroy(d.p);
    }

    {   // snap maths, same cases as the JUCE plug-in's self-test
        using fonic::snapFrequency;
        using fonic::snapTime;
        auto near = [](double x, double y, double t) { return std::fabs(x - y) <= t; };
        CHECK(near(snapFrequency(445.0, 0, 0, 127), 440.0, 0.5), "445 Hz snaps to A4 in C major");
        CHECK(near(snapFrequency(450.0, 0, 0, 1), 523.25, 1.0), "degree I only: 450 Hz snaps to C5");
        // At each frequency limit the nearest allowed note can be
        // almost a full octave away. Degree I of A major is A.
        CHECK(near(snapFrequency(20.0, 9, 0, 1), 27.5, 1e-9), "low boundary snaps up");
        CHECK(near(snapFrequency(20000.0, 9, 0, 1), 14080.0, 1e-9), "high boundary snaps down");
        CHECK(near(snapTime(0.01, 120.0), (500.0 / 512.0) * (2.0 / 3.0), 1e-12), "shortest triplet");
        CHECK(near(snapTime(30000.0, 120.0), 24000.0, 1e-12), "longest dotted duration");
        CHECK(near(snapTime(510.0, 120.0), 500.0, 0.5), "510 ms snaps to a quarter at 120");
        CHECK(near(snapTime(760.0, 120.0), 750.0, 0.5), "760 ms snaps to a dotted quarter");
        CHECK(near(snapTime(340.0, 120.0), 333.333, 1.0), "340 ms snaps to a triplet quarter");
    }

    // block-split invariance with settled parameters: one 1024-frame block vs odd splits
    auto hit = [&](Run& r, const uint32_t* splits, int n)
    {
        std::vector<float> out;
        r.ev.clear();
        r.ev.note(CLAP_EVENT_NOTE_ON, 0, 48);
        for (int i = 0; i < n; ++i)
        {
            r.process(splits[i]);
            out.insert(out.end(), r.l.begin(), r.l.end());
            r.ev.clear();
        }
        return out;
    };
    Run c1, c2;
    c1.p = make(sr); c2.p = make(sr);
    const uint32_t one[] = {2048}, odd[] = {13, 64, 1, 33, 500, 7, 1430};
    const auto x = hit(c1, one, 1), y = hit(c2, odd, 7);
    double maxDiff = 0;
    for (size_t i = 0; i < x.size() && i < y.size(); ++i) maxDiff = std::fmax(maxDiff, std::fabs(x[i] - y[i]));
    std::printf("block-split max difference: %.3g (peak %.3f)\n", maxDiff, peak(x));
    CHECK(maxDiff < 1e-4, "block-split difference %g", maxDiff);

    // Some hosts supply a single output buffer. Retain both channels
    // of a hard-panned hit and keep the same release timing.
    for (double pan : {-1.0, 0.0, 1.0})
    {
        Run stereo, mono;
        for (Run* run : {&stereo, &mono})
        {
            run->p = make(sr);
            run->ev.param(0, 13, 1);
            run->ev.param(0, 19, pan);
            run->ev.note(CLAP_EVENT_NOTE_ON, 7, 60);
            run->ev.param(233, 19, -pan);
            run->ev.note(CLAP_EVENT_NOTE_CHOKE, 485, -1, 0, -1);
            run->process(1024, 0.0, run == &mono);
        }
        double error = 0.0;
        for (size_t i = 0; i < mono.l.size(); ++i)
            error = std::fmax(error, std::fabs(mono.l[i] - 0.5 * (stereo.l[i] + stereo.r[i])));
        CHECK(error < 1e-6 && peak(mono.l, 7, 232) > 0.001 && peak(mono.l, 548) == 0.0,
              "mono sum at pan %g, error %g", pan, error);
        CHECK(mono.ev.noteEnds == 1 && mono.ev.lastEnd == 548 && mono.last == CLAP_PROCESS_SLEEP,
              "single-channel choke end");
        for (const auto* p : {stereo.p, mono.p}) { p->stop_processing(p); p->deactivate(p); p->destroy(p); }
    }

    // A tempo-only change must reach the next snapped hit without
    // requiring a parameter edit. A hit already ringing keeps its times.
    for (int id : {29, 30, 31, 32})
    {
        Run previous, current, midBlock;
        for (Run* run : {&previous, &current, &midBlock})
        {
            run->p = make(sr);
            run->ev.param(0, 14, id < 31 ? 0.0 : 1.0);
            run->ev.param(0, id < 31 ? 5 : 11, 0.27);
            run->ev.param(0, id, 1.0);
            run->process(64, run == &current ? 137.0 : 120.0);
            run->ev.clear();
            if (run == &midBlock) run->ev.tempo(17, 137.0);
            run->ev.note(CLAP_EVENT_NOTE_ON, 17, 60);
            run->process(2048, run == &midBlock ? 120.0 : 137.0);
            run->ev.clear();
        }
        CHECK(peak(current.l) > 0 && previous.l == current.l && previous.r == current.r,
              "resnap parameter %d on the next note", id);
        CHECK(midBlock.l == current.l && midBlock.r == current.r, "tempo event before note for %d", id);
        previous.process(256, 91.0);
        midBlock.process(256, 137.0);
        current.process(256, 137.0);
        CHECK(previous.l == current.l && previous.r == current.r, "preserve ringing note for %d", id);
        CHECK(midBlock.l == current.l && midBlock.r == current.r, "tempo event decay for %d", id);
        for (const auto* p : {previous.p, current.p, midBlock.p}) { p->stop_processing(p); p->deactivate(p); p->destroy(p); }
    }

    // A choke keeps the first sample and reaches zero smoothly on the
    // original last frame, even when the host splits the fade.
    {
        Run full, cut;
        for (Run* run : {&full, &cut})
        {
            run->p = make(sr);
            run->ev.param(0, 13, 1.0);
            run->ev.note(CLAP_EVENT_NOTE_ON, 0, 60);
            run->process(80);
            run->ev.clear();
        }
        full.process(64);
        cut.ev.note(CLAP_EVENT_NOTE_CHOKE, 0, -1, 0, -1);
        for (int start : {0, 17})
        {
            const int n = start == 0 ? 17 : 47;
            cut.process(n);
            cut.ev.clear();
            double error = 0;
            for (int i = 0; i < n; ++i)
            {
                const double x = (63 - start - i) / 63.0;
                const double g = x * x * (3.0 - 2.0 * x);
                error = std::fmax(error, std::fabs(cut.l[i] - g * full.l[start + i]));
                error = std::fmax(error, std::fabs(cut.r[i] - g * full.r[start + i]));
            }
            CHECK(error < 1e-6, "smooth choke envelope error %g", error);
        }
        CHECK(cut.l.back() == 0 && cut.r.back() == 0 && cut.ev.lastEnd == 46 && cut.ev.noteEnds == 1,
              "choke ends at zero on frame 63");
        for (const auto* p : {full.p, cut.p}) { p->stop_processing(p); p->deactivate(p); p->destroy(p); }
    }

    // Running automation at every sample must preserve real pan changes,
    // the final note timestamp and the 64-frame choke.
    for (bool choke : {false, true})
    {
        for (Run* run : {&c1, &c2})
        {
            run->p->reset(run->p);
            auto& events = run->ev;
            events.clear();
            events.noteEnds = 0;
            events.param(0, 6, 0); // 10 ms oscillator decay
            events.param(0, 12, 0);
            for (uint32_t i = 0; i < 2048; ++i)
                if (run == &c2 || i == 0 || i == 75 || i == 164)
                    events.param(i, 19, i < 75 ? 0.0 : (i < 164 ? -0.8 : 0.4));
            events.note(CLAP_EVENT_NOTE_ON, 0, 60);
            if (choke) events.note(CLAP_EVENT_NOTE_CHOKE, 153, -1, 0, -1);
            run->process(2048);
            CHECK(events.noteEnds == 1 && run->last == CLAP_PROCESS_SLEEP, "finite hit ends exactly once");
        }
        CHECK(c1.l == c2.l && c1.r == c2.r && c1.l != c1.r, "repeated automation is transparent");
        CHECK(c1.ev.lastEnd == c2.ev.lastEnd && c1.ev.lastEnd == (choke ? 216u : 926u),
              "exact NOTE_END frame (%u and %u)", c1.ev.lastEnd, c2.ev.lastEnd);
    }

    // Compare a pan-only edit with a full refresh forced by a pair of
    // mix edits at the same instant. Keep the second run on the full path.
    for (Run* run : {&c1, &c2})
    {
        run->p->reset(run->p);
        auto& events = run->ev;
        events.clear();
        events.param(0, 6, 0.8);
        events.param(0, 12, 0.8);
        events.param(0, 14, 0.5);
        events.param(0, 19, 0);
        events.note(CLAP_EVENT_NOTE_ON, 0, 60);
        events.param(7, 19, 0.75);
        if (run == &c2)
        {
            events.param(7, 14, 0);
            events.param(7, 14, 0.5);
        }
        events.param(305, 19, -0.7);
        events.param(704, 17, 0.4);
        events.param(709, 19, 0.2);
        events.param(1125, 19, 0.9);
        events.note(CLAP_EVENT_NOTE_ON, 1125, 67);
        run->process(2048);
    }
    CHECK(c1.l == c2.l && c1.r == c2.r && c1.l != c1.r, "pan matches full control refresh");

    // Loading a preset while the engine is active must reach the next hit
    // without a reset. Compare against a second instance forced to refresh.
    for (const char* key : {"percussion/jvb-shaker-boogie", "percussion/rd-classicclap",
                            "pitched/sc-bass-tremolo", "flux/01-piston-kick", "flux/17-arc-kick",
                            "flux/29-fold-bass", "bass-drum/ac-bd-china"})
    {
        c1.p->reset(c1.p);
        c2.p->reset(c2.p);
        for (Run* run : {&c1, &c2})
        {
            run->ev.clear();
            run->process(64);
            const auto* loader = (const clap_plugin_preset_load_t*) run->p->get_extension(run->p, CLAP_EXT_PRESET_LOAD);
            CHECK(loader && loader->from_location(run->p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key),
                  "active preset load %s", key);
        }
        c2.p->reset(c2.p);
        const auto live = hit(c1, one, 1);
        const auto reset = hit(c2, one, 1);
        CHECK(live == reset && peak(live) > 0, "preset applied without reset %s", key);
    }

    // Each supplied B must change the actual audio with the same input
    // and the same initial random seeds. Leave room for a slow attack.
    for (unsigned i = fonic::kOriginalPresets; i < fonic::kPresetCount; ++i)
    {
        const auto& patch = fonic::kPresets[i];
        auto render = [&](double position) {
            Run drum;
            drum.p = make(sr);
            const auto* loader = (const clap_plugin_preset_load_t*) drum.p->get_extension(drum.p, CLAP_EXT_PRESET_LOAD);
            CHECK(loader && loader->from_location(drum.p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, patch.key),
                  "load %s", patch.key);
            drum.ev.param(0, fonic::Morph, position);
            drum.ev.note(CLAP_EVENT_NOTE_ON, 0, 60, 1.0);
            std::vector<float> audio;
            for (int block = 0; block < 12; ++block)
            {
                drum.process(2048);
                drum.ev.clear();
                audio.insert(audio.end(), drum.l.begin(), drum.l.end());
                audio.insert(audio.end(), drum.r.begin(), drum.r.end());
            }
            drum.p->stop_processing(drum.p);
            drum.p->deactivate(drum.p);
            drum.p->destroy(drum.p);
            const auto top = peak(audio);
            CHECK(top > 0.01 && top < 1, "%s at %.0f%% peak %.6g", patch.key, position, top);
            return audio;
        };
        const auto start = render(0);
        const bool paired = i >= fonic::kOriginalPresets + 16;
        CHECK((render(100) != start) == paired, "Morph destination for %s", patch.key);
    }

    // Check the rendered transient as well as the stored attack. These hits
    // lost their leading edge when the entire bank switched to source times.
    for (const char* key : {"bass-drum/sc-bd-2-sd", "bass-drum/sc-bd-bubble",
                            "percussion/jvb-shaker-boogie", "percussion/sc-shaker-bubble",
                            "hi-hats-and-cymbal/rd-shakerhat"})
    {
        Run drum;
        drum.p = make(sr);
        const auto* loader = (const clap_plugin_preset_load_t*) drum.p->get_extension(drum.p, CLAP_EXT_PRESET_LOAD);
        CHECK(loader && loader->from_location(drum.p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key),
              "transient preset loads %s", key);
        drum.p->reset(drum.p);
        drum.ev.note(CLAP_EVENT_NOTE_ON, 0, 60, 0.92);
        drum.process(2048);
        double early = 0.0, total = 0.0;
        for (size_t i = 0; i < drum.l.size(); ++i)
        {
            total += drum.l[i] * drum.l[i] + drum.r[i] * drum.r[i];
            if (i + 1 == (size_t) (sr * 0.005)) early = total;
        }
        CHECK(early > total * 0.01, "weak first 5 ms on %s (%.6g of hit energy)", key, early / total);
        drum.p->stop_processing(drum.p);
        drum.p->deactivate(drum.p);
        drum.p->destroy(drum.p);
    }

    for (const clap_plugin_t* p : {a.p, b.p, c1.p, c2.p}) { p->stop_processing(p); p->deactivate(p); p->destroy(p); }
    clap_entry.deinit();
    std::printf(failures ? "smoke test FAILED (%d)\n" : "smoke test passed\n", failures);
    return failures ? 1 : 0;
}

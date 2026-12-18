// SPDX-License-Identifier: MIT
// Host-less smoke test: drives clap_entry like a host (no desktop CLAP host needed) and checks the things the
// SP-16 standard cares about: ports, params, sound, NOTE_END, choke, sleep, state, block-split invariance.
// This does NOT replace sp16plugins-check (conformance kit); run that too on Linux/macOS or in the toolchain image.
#include <clap/clap.h>
#include <sixteen/screen.h>
#include "snap.h"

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
    std::vector<const clap_event_header_t*> list;
    clap_input_events_t in{};
    clap_output_events_t out{};
    int noteEnds = 0;

    Events()
    {
        in.ctx = this;
        in.size = [](const clap_input_events_t* l) -> uint32_t { return (uint32_t) static_cast<Events*>(l->ctx)->list.size(); };
        in.get = [](const clap_input_events_t* l, uint32_t i) { return static_cast<Events*>(l->ctx)->list[i]; };
        out.ctx = this;
        out.try_push = [](const clap_output_events_t* l, const clap_event_header_t* h)
        {
            if (h->type == CLAP_EVENT_NOTE_END) ++static_cast<Events*>(l->ctx)->noteEnds;
            return true;
        };
    }
    void clear() { notes.clear(); params.clear(); list.clear(); }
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
    void seal() // events must be time-ordered; this test only adds them in order
    {
        list.clear();
        for (auto& p : params) list.push_back(&p.header); // a value sent with a note at the same frame applies to it
        for (auto& n : notes) list.push_back(&n.header);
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
    void process(uint32_t frames)
    {
        l.assign(frames, 0.0f); r.assign(frames, 0.0f);
        float* ch[2] = {l.data(), r.data()};
        clap_audio_buffer_t out{};
        out.data32 = ch; out.channel_count = 2;
        clap_process_t pr{};
        pr.steady_time = -1; pr.frames_count = frames;
        pr.audio_outputs = &out; pr.audio_outputs_count = 1;
        ev.seal();
        pr.in_events = &ev.in; pr.out_events = &ev.out;
        last = p->process(p, &pr);
    }
};

const clap_plugin_t* make(double sr)
{
    const auto* f = static_cast<const clap_plugin_factory_t*>(clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID));
    const auto* d = f->get_plugin_descriptor(f, 0);
    const clap_plugin_t* p = f->create_plugin(f, &kHost, d->id);
    p->init(p);
    p->activate(p, sr, 1, 64);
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
    CHECK(nParams == 33, "param count %u", nParams);
    for (uint32_t i = 0; i < nParams; ++i)
    {
        clap_param_info_t info;
        char text[64] = {};
        CHECK(pa->get_info(a.p, i, &info), "info %u", i);
        CHECK(pa->value_to_text(a.p, info.id, info.default_value, text, sizeof text) && text[0], "text of %s", info.name);
        CHECK(info.default_value >= info.min_value && info.default_value <= info.max_value, "default range %s", info.name);
    }
    CHECK(rc->count(a.p) == 6, "six encoder pages");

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
        indexer.declare_location = [](const clap_preset_discovery_indexer_t*, const clap_preset_discovery_location_t*) { return true; };
        indexer.declare_filetype = [](const clap_preset_discovery_indexer_t*, const clap_preset_discovery_filetype_t*) { return true; };
        indexer.declare_soundpack = [](const clap_preset_discovery_indexer_t*, const clap_preset_discovery_soundpack_t*) { return true; };
        indexer.get_extension = [](const clap_preset_discovery_indexer_t*, const char*) -> const void* { return nullptr; };
        const auto* pd = pf->get_descriptor(pf, 0);
        prov = pf->create(pf, &indexer, pd->id);
        CHECK(prov && prov->init(prov), "preset provider init");
        static int presets = 0;
        presets = 0;
        clap_preset_discovery_metadata_receiver_t recv{};
        recv.begin_preset = [](const clap_preset_discovery_metadata_receiver_t*, const char*, const char*) {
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
        CHECK(presets == 430, "%d presets listed", presets);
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
        // Noise section starts at x 448; FILTER FREQ is its slider at y 108..128, x 458..678.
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

        // The OSC SNAP drop-down: open it, toggle degree 1 off, the mask drops 127 -> 126 and snap turns on.
        CHECK(scr->touch(a.p, 0, 220, 135), "snap drop-down consumed");
        CHECK(scr->touch(a.p, 2, 220, 135), "snap drop-down lift consumed");
        CHECK(scr->touch(a.p, 0, 350, 85), "degree row consumed"); // DEGREE 1 row at y 76..96
        double mask = 0, ena = 0;
        pa->get_value(a.p, 26 /*snapOscDeg*/, &mask);
        pa->get_value(a.p, 25 /*snapOsc*/, &ena);
        CHECK(mask == 126.0, "degree 1 toggled off in the mask (%f)", mask);
        CHECK(ena == 1.0, "toggling a degree turns snap on (%f)", ena);
        scr->touch(a.p, 0, 350, 240); // DONE row closes the menu
        scr->on_close(a.p);
    }

    {   // snap maths, same cases as the JUCE plug-in's self-test
        using mini::snapFrequency;
        using mini::snapTime;
        auto near = [](double x, double y, double t) { return std::fabs(x - y) <= t; };
        CHECK(near(snapFrequency(445.0, 0, 0, 127), 440.0, 0.5), "445 Hz snaps to A4 in C major");
        CHECK(near(snapFrequency(450.0, 0, 0, 1), 523.25, 1.0), "degree I only: 450 Hz snaps to C5");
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

    for (const clap_plugin_t* p : {a.p, b.p, c1.p, c2.p}) { p->stop_processing(p); p->deactivate(p); p->destroy(p); }
    clap_entry.deinit();
    std::printf(failures ? "smoke test FAILED (%d)\n" : "smoke test passed\n", failures);
    return failures ? 1 : 0;
}

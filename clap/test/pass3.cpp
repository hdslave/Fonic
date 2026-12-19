// Pass 3 regression test: screen edits reported through a REFUSING output queue.
// Fail-on-old behaviour: try_push returned false -> events lost, gestures unpaired.
// This test drives the screen (touch drag = Begin/Value/End), refuses the first N pushes,
// then accepts and checks: every event arrives exactly once, gestures pair up, and a
// sleeping plug-in returns CONTINUE while reports are pending.
#include <clap/clap.h>
#include <sixteen/screen.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

extern "C" const clap_plugin_entry_t clap_entry;

namespace {
int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++failures; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct Host {
    clap_input_events_t in{};
    clap_output_events_t out{};
    std::vector<const clap_event_header_t*> list;
    std::vector<clap_event_header_t> pushed; // copies (headers point into sender stack otherwise)
    std::vector<clap_event_param_value_t> vals;
    std::vector<clap_event_param_gesture_t> gests;
    int noteEnds = 0;
    int refuseNext = 0; // refuse this many try_push calls, then accept
    int refuseAll = 0;  // refuse everything while >0
    int callbackRequests = 0;
    int processRequests = 0;

    Host() {
        in.ctx = this;
        in.size = [](const clap_input_events_t* l) -> uint32_t { return (uint32_t) ((Host*) l->ctx)->list.size(); };
        in.get = [](const clap_input_events_t* l, uint32_t i) -> const clap_event_header_t* { return ((Host*) l->ctx)->list[i]; };
        out.ctx = this;
        out.try_push = [](const clap_output_events_t* l, const clap_event_header_t* h) -> bool {
            Host* H = (Host*) l->ctx;
            if (H->refuseAll > 0) { --H->refuseAll; return false; }
            if (H->refuseNext > 0) { --H->refuseNext; return false; }
            if (h->type == CLAP_EVENT_NOTE_END) ++H->noteEnds;
            if (h->type == CLAP_EVENT_PARAM_VALUE) H->vals.push_back(*(const clap_event_param_value_t*) h);
            if (h->type == CLAP_EVENT_PARAM_GESTURE_BEGIN || h->type == CLAP_EVENT_PARAM_GESTURE_END)
                H->gests.push_back(*(const clap_event_param_gesture_t*) h);
            H->pushed.push_back(*h);
            return true;
        };
    }
    void clear() { list.clear(); pushed.clear(); vals.clear(); gests.clear(); }
};

const clap_host_t kHost = {CLAP_VERSION_INIT, nullptr, "pass3", "test", "", "0",
    [](const clap_host_t* h, const char* ext) -> const void* {
        static Host* cur = nullptr;
        (void) h; (void) ext;
        return nullptr;
    },
    [](const clap_host_t*) {},
    [](const clap_host_t* h) { (void) h; }, // request_callback: counted via global below instead
    [](const clap_host_t* h) { (void) h; }, // request_process
};
// The host above cannot count callbacks without state; use a file-scope pointer set per test.
Host* gHost = nullptr;
// clap_host_t field order: get_extension, request_restart, request_process, request_callback.
const clap_host_t kHost2 = {CLAP_VERSION_INIT, nullptr, "pass3", "test", "", "0",
    [](const clap_host_t*, const char*) -> const void* { return nullptr; },
    [](const clap_host_t*) {},
    [](const clap_host_t*) { if (gHost) ++gHost->processRequests; },
    [](const clap_host_t*) { if (gHost) ++gHost->callbackRequests; }};

struct Run {
    const clap_plugin_t* p = nullptr;
    Host host;
    std::vector<float> l, r;
    clap_process_status last = CLAP_PROCESS_CONTINUE;

    void process(uint32_t frames) {
        gHost = &host;
        l.assign(frames, 0.0f); r.assign(frames, 0.0f);
        float* ch[2] = {l.data(), r.data()};
        clap_audio_buffer_t out{};
        out.data32 = ch; out.channel_count = 2;
        clap_process_t pr{};
        pr.steady_time = -1; pr.frames_count = frames;
        pr.audio_outputs = &out; pr.audio_outputs_count = 1;
        pr.in_events = &host.in; pr.out_events = &host.out;
        last = p->process(p, &pr);
    }
    void flush() {
        gHost = &host;
        const auto* pa = (const clap_plugin_params_t*) p->get_extension(p, CLAP_EXT_PARAMS);
        pa->flush(p, &host.in, &host.out);
    }
};

const clap_plugin_t* make(Run& run, double sr) {
    gHost = &run.host;
    const auto* f = static_cast<const clap_plugin_factory_t*>(clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID));
    const auto* d = f->get_plugin_descriptor(f, 0);
    const clap_plugin_t* p = f->create_plugin(f, &kHost2, d->id);
    p->init(p);
    p->activate(p, sr, 1, 64);
    p->start_processing(p);
    run.p = p;
    return p;
}

double paramVal(const clap_plugin_t* p, clap_id id) {
    const auto* pa = (const clap_plugin_params_t*) p->get_extension(p, CLAP_EXT_PARAMS);
    double v = -1e9;
    pa->get_value(p, id, &v);
    return v;
}
} // namespace

int main() {
    CHECK(clap_entry.init("."), "entry init");
    const double sr = 44100;

    // Scenario A: refused pushes mid-gesture. Drag the noise-filter FREQ slider on the screen
    // (down -> move -> up produces Begin + Values + End reports), refuse the first 2 pushes,
    // then drain via process calls. Every accepted event must appear exactly once and in order,
    // BEGIN before VALUEs before END, with matching param ids.
    {
        Run r; make(r, sr);
        const auto* scr = (const sixteen_plugin_screen_t*) r.p->get_extension(r.p, "org.sixteen.screen/2");
        CHECK(scr != nullptr, "screen v2 present");
        if (scr) {
            std::vector<uint32_t> pixels(780 * 285, 0);
            sixteen_plugin_screen_t mutableCopy = *scr;
            scr->on_open(r.p, 780, 285);
            sixteen_screen_surface_t surf{};
            surf.struct_size = sizeof surf; surf.version = 2;
            surf.pixels = pixels.data(); surf.width = 780; surf.height = 285; surf.stride = 780;
            sixteen_screen_rect_t dirty[16];
            scr->render(r.p, &surf, true, dirty, 16);

            r.host.refuseNext = 2; // first BEGIN and first VALUE refused
            CHECK(scr->touch(r.p, 0, 600, 96), "touch down consumed");
            CHECK(scr->touch(r.p, 1, 640, 96), "drag consumed");
            CHECK(scr->touch(r.p, 2, 640, 96), "lift consumed");
            // Drain: process several (silent) blocks; reports must all land.
            for (int i = 0; i < 8; ++i) r.process(64);

            // Count gesture events: exactly one BEGIN and one END for the dragged param.
            int begins = 0, ends = 0;
            for (auto& g : r.host.gests) {
                if (g.header.type == CLAP_EVENT_PARAM_GESTURE_BEGIN) ++begins;
                if (g.header.type == CLAP_EVENT_PARAM_GESTURE_END) ++ends;
            }
            CHECK(begins == 1, "exactly one BEGIN after refused drain (got %d, vals %zu)", begins, r.host.vals.size());
            CHECK(ends == 1, "exactly one END after refused drain (got %d)", ends);
            CHECK(r.host.vals.size() >= 2, "drag values delivered (%zu)", r.host.vals.size());
            CHECK(r.host.gests.size() >= 2 && r.host.gests.front().header.type == CLAP_EVENT_PARAM_GESTURE_BEGIN &&
                  r.host.gests.back().header.type == CLAP_EVENT_PARAM_GESTURE_END,
                  "gesture pairs in order (begins %d ends %d)", begins, ends);
            if (!r.host.vals.empty()) {
                const double fq = paramVal(r.p, 8 /*noiseFiltFreq*/);
                CHECK(std::fabs(r.host.vals.back().value - fq) < 1e-12,
                      "last reported value matches engine value (%f vs %f)", r.host.vals.back().value, fq);
            }
            scr->on_close(r.p);
        }
        r.p->stop_processing(r.p); r.p->deactivate(r.p); r.p->destroy(r.p);
    }

    // Scenario B: host refuses EVERYTHING for a while. Plug-in must not sleep with reports
    // pending (it would strand them), and flush must ask for a callback (bounded patience is
    // the sibling pattern; here we just check it asks at least once and delivers after).
    {
        Run r; make(r, sr);
        const auto* scr = (const sixteen_plugin_screen_t*) r.p->get_extension(r.p, "org.sixteen.screen/2");
        CHECK(scr != nullptr, "screen v2 present (B)");
        if (scr) {
            std::vector<uint32_t> pixels(780 * 285, 0);
            scr->on_open(r.p, 780, 285);
            sixteen_screen_surface_t surf{};
            surf.struct_size = sizeof surf; surf.version = 2;
            surf.pixels = pixels.data(); surf.width = 780; surf.height = 285; surf.stride = 780;
            sixteen_screen_rect_t dirty[16];
            scr->render(r.p, &surf, true, dirty, 16);

            r.host.refuseAll = 100000; // refuse all pushes
            CHECK(scr->touch(r.p, 0, 600, 96), "touch down consumed (B)");
            CHECK(scr->touch(r.p, 2, 600, 96), "lift consumed (B)");
            r.host.callbackRequests = 0;
            r.flush();
            CHECK(r.host.callbackRequests >= 1, "flush with refused drain asks for callback (got %d)", r.host.callbackRequests);

            // While refusing, process must return CONTINUE (kept reports), not SLEEP.
            r.process(64);
            CHECK(r.last == CLAP_PROCESS_CONTINUE, "process with pending refused reports continues (got %d)", (int) r.last);

            // Accept again: drain must deliver the gesture intact.
            r.host.refuseAll = 0;
            for (int i = 0; i < 8; ++i) r.process(64);
            int begins = 0, ends = 0;
            for (auto& g : r.host.gests) {
                if (g.header.type == CLAP_EVENT_PARAM_GESTURE_BEGIN) ++begins;
                if (g.header.type == CLAP_EVENT_PARAM_GESTURE_END) ++ends;
            }
            CHECK(begins == 1 && ends == 1, "gesture intact after refusal window (B %d/%d)", begins, ends);
            scr->on_close(r.p);
        }
        r.p->stop_processing(r.p); r.p->deactivate(r.p); r.p->destroy(r.p);
    }

    // Scenario C: host value wins over a queued screen report for the same row.
    // Screen queues a drag value for noiseFiltFreq; the SAME block carries a host PARAM_VALUE
    // for that id. The queued screen VALUE must be dropped (host copy stays on host value);
    // BEGIN/END boundaries may still pass. The engine value must be the host's afterwards.
    {
        Run r; make(r, sr);
        const auto* scr = (const sixteen_plugin_screen_t*) r.p->get_extension(r.p, "org.sixteen.screen/2");
        CHECK(scr != nullptr, "screen v2 present (C)");
        if (scr) {
            std::vector<uint32_t> pixels(780 * 285, 0);
            scr->on_open(r.p, 780, 285);
            sixteen_screen_surface_t surf{};
            surf.struct_size = sizeof surf; surf.version = 2;
            surf.pixels = pixels.data(); surf.width = 780; surf.height = 285; surf.stride = 780;
            sixteen_screen_rect_t dirty[16];
            scr->render(r.p, &surf, true, dirty, 16);

            // Screen drag: queues Begin + Value(screen) (+ End on lift).
            CHECK(scr->touch(r.p, 0, 600, 96), "touch down consumed (C)");
            CHECK(scr->touch(r.p, 1, 640, 96), "drag consumed (C)");
            CHECK(scr->touch(r.p, 2, 640, 96), "lift consumed (C)");

            // Host sets the SAME param (id 8, noiseFiltFreq) to 0.25 in the next block.
            clap_event_param_value_t pv{};
            pv.header = {sizeof pv, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
            pv.param_id = 8; pv.note_id = -1; pv.port_index = -1; pv.channel = -1; pv.key = -1; pv.value = 0.25;
            r.host.list.push_back(&pv.header);
            r.process(64);

            int staleVals = 0;
            for (auto& v : r.host.vals)
                if (v.param_id == 8 && std::fabs(v.value - 0.25) > 1e-12) ++staleVals;
            CHECK(staleVals == 0, "no stale screen VALUE told for host-set row (C, stale %d, vals %zu)", staleVals, r.host.vals.size());
            const double engine = paramVal(r.p, 8);
            CHECK(std::fabs(engine - 0.25) < 1e-12, "engine plays host value (C, got %f)", engine);
            scr->on_close(r.p);
        }
        r.p->stop_processing(r.p); r.p->deactivate(r.p); r.p->destroy(r.p);
    }

    clap_entry.deinit();
    std::printf(failures ? "pass3 test FAILED (%d)\n" : "pass3 test passed\n", failures);
    return failures ? 1 : 0;
}

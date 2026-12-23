// Pass 3 null-guard test: hosts may pass nulls in any call order the CLAP permits.
// Each case must return an error/false, never crash. (Old code crashes on several.)
#include <clap/clap.h>
#include <sixteen/screen.h>
#include <sixteen/screen-v1.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

extern "C" const clap_plugin_entry_t clap_entry;

namespace {
int failures = 0;
#define CHECK(cond, ...) do { if (! (cond)) { ++failures; std::printf("FAIL %s:%d  ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

const clap_host_t kHost = {CLAP_VERSION_INIT, nullptr, "nulltest", "test", "", "0",
    [](const clap_host_t*, const char*) -> const void* { return nullptr; },
    [](const clap_host_t*) {}, [](const clap_host_t*) {}, [](const clap_host_t*) {}};

struct NoEvents {
    clap_input_events_t in{};
    clap_output_events_t out{};
    NoEvents() {
        in.ctx = this;
        in.size = [](const clap_input_events_t*) -> uint32_t { return 0; };
        in.get = [](const clap_input_events_t*, uint32_t) -> const clap_event_header_t* { return nullptr; };
        out.ctx = this;
        out.try_push = [](const clap_output_events_t*, const clap_event_header_t*) -> bool { return true; };
    }
};
} // namespace

int main() {
    CHECK(clap_entry.init("."), "entry init");
    const auto* f = static_cast<const clap_plugin_factory_t*>(clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID));
    const auto* d = f->get_plugin_descriptor(f, 0);
    const clap_plugin_t* p = f->create_plugin(f, &kHost, d->id);
    CHECK(p != nullptr, "create");
    p->init(p);
    p->activate(p, 44100, 1, 64);
    p->start_processing(p);

    NoEvents ev;
    std::vector<float> buf(64, 0.0f);
    float* ch2[2] = {buf.data(), buf.data()};

    // null process struct -> ERROR (old: deref crash in Glue/Fonic)
    CHECK(p->process(p, nullptr) == CLAP_PROCESS_ERROR, "null process -> ERROR");

    // null audio_outputs array -> ERROR
    {
        clap_process_t pr{};
        pr.frames_count = 64; pr.in_events = &ev.in; pr.out_events = &ev.out;
        pr.audio_outputs = nullptr; pr.audio_outputs_count = 1;
        CHECK(p->process(p, &pr) == CLAP_PROCESS_ERROR, "null audio_outputs -> ERROR");
    }
    // null data32 -> ERROR
    {
        clap_audio_buffer_t out{}; out.data32 = nullptr; out.channel_count = 2;
        clap_process_t pr{};
        pr.frames_count = 64; pr.in_events = &ev.in; pr.out_events = &ev.out;
        pr.audio_outputs = &out; pr.audio_outputs_count = 1;
        CHECK(p->process(p, &pr) == CLAP_PROCESS_ERROR, "null data32 -> ERROR");
    }
    // null data32[0] -> ERROR
    {
        float* ch[2] = {nullptr, buf.data()};
        clap_audio_buffer_t out{}; out.data32 = ch; out.channel_count = 2;
        clap_process_t pr{};
        pr.frames_count = 64; pr.in_events = &ev.in; pr.out_events = &ev.out;
        pr.audio_outputs = &out; pr.audio_outputs_count = 1;
        CHECK(p->process(p, &pr) == CLAP_PROCESS_ERROR, "null data32[0] -> ERROR");
    }
    // null data32[1] with channel_count 2 -> ERROR (old: deref in render writer)
    {
        float* ch[2] = {buf.data(), nullptr};
        clap_audio_buffer_t out{}; out.data32 = ch; out.channel_count = 2;
        clap_process_t pr{};
        pr.frames_count = 64; pr.in_events = &ev.in; pr.out_events = &ev.out;
        pr.audio_outputs = &out; pr.audio_outputs_count = 1;
        CHECK(p->process(p, &pr) == CLAP_PROCESS_ERROR, "null data32[1] -> ERROR");
    }
    // mono port (channel_count 1) still works
    {
        float* ch[1] = {buf.data()};
        clap_audio_buffer_t out{}; out.data32 = ch; out.channel_count = 1;
        clap_process_t pr{};
        pr.frames_count = 64; pr.in_events = &ev.in; pr.out_events = &ev.out;
        pr.audio_outputs = &out; pr.audio_outputs_count = 1;
        CHECK(p->process(p, &pr) != CLAP_PROCESS_ERROR, "mono port works");
    }

    // params callbacks with null outs
    const auto* pa = (const clap_plugin_params_t*) p->get_extension(p, CLAP_EXT_PARAMS);
    CHECK(pa != nullptr, "params ext");
    if (pa) {
        CHECK(!pa->get_value(p, 0, nullptr), "get_value null out -> false");
        CHECK(!pa->get_info(p, 0, nullptr), "get_info null info -> false");
        CHECK(!pa->value_to_text(p, 0, 0.5, nullptr, 32), "value_to_text null out -> false");
        double v = 0;
        CHECK(!pa->text_to_value(p, 0, "0.5", nullptr), "text_to_value null out -> false");
        CHECK(!pa->text_to_value(p, 0, nullptr, &v), "text_to_value null text -> false");
    }

    // screen render with null surface/pixels -> 0/false, no crash
    const auto* scr2 = (const sixteen_plugin_screen_t*) p->get_extension(p, "org.sixteen.screen/2");
    if (scr2) {
        sixteen_screen_rect_t dirty[4];
        CHECK(scr2->render(p, nullptr, true, dirty, 4) == 0, "screen v2 null surface -> 0");
        sixteen_screen_surface_t surf{};
        surf.pixels = nullptr; surf.width = 780; surf.height = 285; surf.stride = 780;
        CHECK(scr2->render(p, &surf, true, dirty, 4) == 0, "screen v2 null pixels -> 0");
    }
    const auto* scr1 = (const sixteen_plugin_screen_v1_t*) p->get_extension(p, "org.sixteen.screen/1");
    if (scr1) {
        CHECK(!scr1->render(p, nullptr, true), "screen v1 null surface -> false");
    }

    // state with null streams -> false
    const auto* st = (const clap_plugin_state_t*) p->get_extension(p, CLAP_EXT_STATE);
    if (st) {
        CHECK(!st->save(p, nullptr), "state save null stream -> false");
        CHECK(!st->load(p, nullptr), "state load null stream -> false");
    }

    p->stop_processing(p); p->deactivate(p); p->destroy(p);
    clap_entry.deinit();
    std::printf(failures ? "nulltest FAILED (%d)\n" : "nulltest passed\n", failures);
    return failures ? 1 : 0;
}

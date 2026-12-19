// scratch: does time/pitch snap reach the DSP? two decays snapping to one division must be bit-identical.
#include <clap/clap.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
extern "C" const clap_plugin_entry_t clap_entry;

static const clap_host_t kHost = {CLAP_VERSION_INIT, nullptr, "t", "t", "", "0",
    [](const clap_host_t*, const char*) -> const void* { return nullptr; },
    [](const clap_host_t*) {}, [](const clap_host_t*) {}, [](const clap_host_t*) {}};

struct Ev {
    std::vector<clap_event_note_t> notes;
    std::vector<clap_event_param_value_t> params;
    std::vector<const clap_event_header_t*> list;
    clap_input_events_t in{};
    clap_output_events_t out{};
    Ev() {
        in.ctx = this;
        in.size = [](const clap_input_events_t* l) -> uint32_t { return (uint32_t) static_cast<Ev*>(l->ctx)->list.size(); };
        in.get = [](const clap_input_events_t* l, uint32_t i) { return static_cast<Ev*>(l->ctx)->list[i]; };
        out.ctx = this;
        out.try_push = [](const clap_output_events_t*, const clap_event_header_t*) { return true; };
    }
    void note(uint32_t time, int key) {
        clap_event_note_t n{};
        n.header = {sizeof n, time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0};
        n.note_id = 1; n.key = (int16_t) key; n.velocity = 1.0;
        notes.push_back(n);
    }
    void param(clap_id id, double v) {
        clap_event_param_value_t p{};
        p.header = {sizeof p, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0};
        p.param_id = id; p.note_id = -1; p.port_index = -1; p.channel = -1; p.key = -1; p.value = v;
        params.push_back(p);
    }
    void seal() {
        list.clear();
        for (auto& p : params) list.push_back(&p.header);
        for (auto& n : notes) list.push_back(&n.header);
    }
};

int main() {
    if (!clap_entry.init(".")) return 1;
    const clap_plugin_factory_t* f = (const clap_plugin_factory_t*) clap_entry.get_factory(CLAP_PLUGIN_FACTORY_ID);
    const clap_plugin_descriptor_t* d = f->get_plugin_descriptor(f, 0);
    auto render = [&](bool snapOn, double decayX) {
        const clap_plugin_t* p = f->create_plugin(f, &kHost, d->id);
        p->init(p);
        p->activate(p, 44100.0, 64, 64);
        p->start_processing(p);
        Ev ev;
        if (snapOn) ev.param(30, 1.0); // kSnapOscDec (ids: 23 key, 24 mode, 25 osc, 26 oscdeg, 27 noise, 28 noisedeg, 29 oscatk, 30 oscdec)
        ev.param(6, decayX); // kOscDecay
        ev.note(0, 60);
        ev.seal();
        std::vector<float> L(44100), R(44100), out;
        for (int b = 0; b < 44100 / 64; ++b) {
            float* ch[2] = {L.data() + b * 64, R.data() + b * 64};
            clap_audio_buffer_t ab{};
            ab.data32 = ch; ab.channel_count = 2;
            clap_audio_buffer_t inb{};
            clap_process_t pr{};
            pr.frames_count = 64;
            pr.audio_inputs = &inb; pr.audio_inputs_count = 0;
            pr.audio_outputs = &ab; pr.audio_outputs_count = 1;

            static clap_input_events_t emptyIn{};
            emptyIn.size = [](const clap_input_events_t*) -> uint32_t { return 0; }; emptyIn.get = [](const clap_input_events_t*, uint32_t) -> const clap_event_header_t* { return nullptr; }; pr.in_events = b == 0 ? &ev.in : &emptyIn;
            pr.out_events = &ev.out;
            p->process(p, &pr);
        }
        p->stop_processing(p); p->deactivate(p); p->destroy(p);
        return L;
    };
    // rDecay(x)=10^(3x+1) ms: x=0.569 -> ~508ms, x=0.572 -> ~529ms; both snap to 500ms at 120bpm IF snapping works
    auto a = render(true, 0.569), b = render(true, 0.572);
    auto c = render(false, 0.569), d2 = render(false, 0.572);
    double diffSnap = 0, diffFree = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        diffSnap = std::max(diffSnap, (double) std::fabs(a[i] - b[i]));
        diffFree = std::max(diffFree, (double) std::fabs(c[i] - d2[i]));
    }
    std::printf("snap on, 508 vs 529 ms: max diff %.6g (should be 0 if snapping works)\n", diffSnap);
    std::printf("snap off, same pair:      max diff %.6g (should be large)\n", diffFree);
    clap_entry.deinit();
    return diffSnap == 0 && diffFree > 0.001 ? 0 : 1;
}

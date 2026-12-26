// SPDX-License-Identifier: MIT
//
// The CLAP plumbing both template plug-ins share: the clap_plugin_t itself, parameters (clap.params), the six encoders
// (clap.remote-controls), the audio ports (clap.audio-ports) and the saved state (clap.state). A plug-in derives from
// PluginBase, describes its parameters in a table and writes its sound in onProcess().
//
// Threads, as CLAP and SPEC 10 (Threads and lifecycle) have them: [main] is the host's main thread, [audio] its
// audio thread. Code marked [audio] never allocates, locks, waits or touches files.
//
// Parameter values live in one atomic per parameter, the single place everyone reads them:
//   - the host's edits arrive on the audio thread (PARAM_VALUE events, or flush) and are stored there;
//   - the plug-in's own edits (its screen, a state or preset load) are stored on the main thread, picked up by the
//     audio thread at the start of the next block, and, for the screen's edits, reported to the host as output
//     events so it can record them.
#pragma once

#include <clap/clap.h>
#include <sixteen/screen.h>

#include <algorithm>
#include <array>
#include <bitset>
#include <atomic>
#include <cstdint>

namespace tpl
{

// One parameter, as the host sees it. Projects and presets store the id: never change or reuse one.
// Keep the ID, flags and bounds used by automation in one A9 cache
// line. Host queries and the editor also use the following text fields.
struct alignas(32) ParamInfo
{
    clap_id id;
    uint32_t flags;
    double min, max, def;
    const char* name;
    void (*toText)(double value, char* out, uint32_t size); // how the host shows a value; null: a plain number
    bool (*fromText)(const char* text, double* value);      // what the user typed; null: a plain number

    constexpr ParamInfo(clap_id id, const char* name, double min, double max, double def, uint32_t flags,
                        decltype(toText) toText, decltype(fromText) fromText)
        : id(id), flags(flags), min(min), max(max), def(def), name(name), toText(toText), fromText(fromText) {}
};

// One remote-controls page: up to eight parameter ids (CLAP_INVALID_ID for an empty slot). Slots 1 to 6 are the six
// encoders of the unit; hosts MAY put 7 and 8 under SHIFT (SPEC 6, Parameters and the encoders).
struct RemotePage
{
    const char* name;
    clap_id params[CLAP_REMOTE_CONTROLS_COUNT];
};

struct PluginDef
{
    const clap_plugin_descriptor_t* descriptor;
    const ParamInfo* params;
    uint32_t paramCount;
    const RemotePage* pages;
    uint32_t pageCount;
    bool effect;          // true: a main stereo input as well as the main stereo output (SPEC 3, Audio)
    uint8_t stateVersion; // the first byte of the saved state; raise it when the meaning of a saved value changes
};

constexpr uint32_t kLegacyCount = 33;
constexpr uint32_t kMaxParams = 66;
using Rows = std::bitset<kMaxParams>;
struct Extras
{
    std::array<double, kMaxParams> b{};
    Rows locks;
    uint32_t seed = 0;
    bool hasB = false;
    int audition = 0; // temporary, excluded from saved state
};
constexpr uint32_t kMaxFrames = 64; // the largest block: hosts call activate(rate, 1, 64) (SPEC 3, Audio)

// The number of parameters in a table, for PluginDef::paramCount; a table larger than kMaxParams does not compile.
template <uint32_t N> constexpr uint32_t paramCountOf(const ParamInfo (&)[N])
{
    static_assert(N <= kMaxParams, "raise kMaxParams in plugin_base.h");
    return N;
}

// Lock-free on the unit (ARMv7-A has 64-bit exclusive loads and stores) and on desktop CPUs. If this ever fails,
// store floats instead: a lock here would make the audio thread wait for the main thread.
static_assert(std::atomic<double>::is_always_lock_free, "parameter values must be lock-free atomics");

class PluginBase
{
  public:
    PluginBase(const clap_host_t* host, const PluginDef& def);
    virtual ~PluginBase() = default;
    const clap_plugin_t* clapPlugin() const { return &plugin_; }
    static PluginBase* from(const void* p)
    {
        return static_cast<PluginBase*>(static_cast<const clap_plugin_t*>(p)->plugin_data);
    }

    // Parameters by index into the table. Any thread.
    double value(uint32_t index) const { return values_[index].load(std::memory_order_relaxed); }
    const ParamInfo& param(uint32_t index) const { return def_.params[index]; }
    int indexOf(clap_id id) const;
    // How a value reads, for the host and the plug-in's own screen. A plug-in overrides it where the text also depends
    // on another parameter. [main]
    virtual void valueText(uint32_t index, double value, char* out, uint32_t size) const;

    // An edit made on the plug-in's own screen [main]. Wrap a drag in begin ... end so the host records one gesture.
    enum class Gesture
    {
        None,
        Begin,
        End,
        Single // begin, value and end at once: a button press or a turn of the selector
    };
    void editFromScreen(uint32_t index, double value, Gesture gesture);
    // Ends a drag without a value, when a preset or state replaced what it was setting [main].
    void endGesture(uint32_t index);

    // Ask the host to call the screen's render soon (any thread). Coalesced: one request until the next render.
    void screenChanged();
    // render calls this before it reads what it shows [main].
    void screenRendered();
    // Tells the host which remote-controls page the plug-in's screen shows, so its encoders follow it (SPEC 6.2) [main].
    void suggestPage(uint32_t pageIndex);

  protected:
    // ---- What a plug-in fills in ----
    virtual bool onActivate(double sampleRate) { return true; }      // [main]
    virtual void onReset() {}                                        // [audio]
    virtual clap_process_status onProcess(const clap_process_t* p) = 0; // [audio]
    virtual const void* onExtension(const char* id) { return nullptr; }
    // A parameter's value changed (from the host or the main thread). [audio], or [main] while not active.
    virtual void onParamChanged(uint32_t index, double value) {}
    // The host began a gesture on a parameter (an encoder turn, SPEC 6.4). [audio], or [main] while not active.
    virtual void onHostGesture(uint32_t index) {}
    // Called after a state of an older version was read, to convert its values. [main]
    virtual void upgradeState(uint8_t fromVersion, double* values) {}
    // The host answered request_callback. [main]
    virtual void onMainThread() {}
    // A preset or a state is about to set every parameter. [main]
    virtual void onReplaceAll() {}
    // One more number to save with the parameters; 0 for none. Versions that do not know it skip it. [main]
    virtual uint64_t stateNote() const { return 0; }
    // A state was read, with its note or 0. [main]
    virtual void onStateLoaded(uint64_t note) {}

    // ---- Helpers for onProcess ----
    // The audio thread already synchronized main-thread edits before
    // processing this block. Host events update this same copy in order.
    double audioValue(uint32_t index) const { return applied_[index]; }

    // Handles a CLAP_EVENT_PARAM_VALUE (returns true); any other event returns false. [audio]
    bool paramEvent(const clap_event_header_t* e);
    // Render up to each event and handle it in host order. Redundant parameter
    // values can share the same audio span. [audio]
    template <class Render, class Handle, class Routed> void slices(const clap_process_t* p, Render&& render, Handle&& handle, Routed&& expressionRouted);

    // Sets every parameter at once, e.g. from a bundled preset [main]. Values are clamped to their ranges.
    void setAllFromMain(const double* values);
    Extras extras_; // main thread
    const Extras& audioExtras() const { return committed_; }
    virtual void onExtrasChanged() {}
    void markDirty() const;
    void publishExtras();
    void publishOnly(bool persist = true);

    double clamp(uint32_t index, double value) const;

    const clap_host_t* host_;
    const clap_host_params_t* hostParams_ = nullptr;
    const clap_host_preset_load_t* hostPresetLoad_ = nullptr;
    const sixteen_host_screen_t* hostScreen_ = nullptr;
    const clap_host_remote_controls_t* hostRemote_ = nullptr;
    double sampleRate_ = 44100;
    bool active_ = false; // between activate and deactivate [main]

  private:
    void syncParams();                                    // [audio] picks up values the main thread set
    bool sendScreenEdits(const clap_output_events_t* out, const clap_input_events_t* in); // [audio] reports the screen's edits; false if refused
    // Rows the host itself sets in `in` (PARAM_VALUEs): a queued screen report for such a row is older
    // than the host's value, so telling it would leave the host's copy on the stale value while the
    // engine plays the host's. sendScreenEdits drops those VALUEs (gesture boundaries still pass).
    bool sendQueuedEdits(const clap_output_events_t* out, const clap_input_events_t* in, uint32_t r, uint32_t w);
    Rows hostRows(const clap_input_events_t* in) const;
    void setFromHost(uint32_t index, double value);
    void askForFlush();
    bool saveState(const clap_ostream_t* stream) const;
    bool loadState(const clap_istream_t* stream);

    // The screen's edits on their way to the host: a single-producer (main), single-consumer (audio) ring.
    // One slot per CLAP output event: a partial drain resumes at the first unaccepted event, so a refused
    // BEGIN/VALUE/END is never lost and gestures stay paired.
    struct ScreenEdit
    {
        double value;
        uint32_t patch;
        uint16_t type;
        uint8_t index;
    };
    static constexpr uint32_t kQueueSize = 256;
    ScreenEdit queue_[kQueueSize];
    std::atomic<uint32_t> queueWrite_{0}, queueRead_{0};
    std::atomic<uint32_t> patch_{0};
    bool sentBegin_[kMaxParams]{}; // consumer only, including across partial drains

    const PluginDef& def_;
    std::atomic<double> values_[kMaxParams];
    // Only screen, preset and state changes need a full audio-side refresh.
    // The host event path updates applied_ directly.
    std::atomic<uint32_t> mainRevision_{0};
    uint32_t audioRevision_ = 0;
    std::atomic<uint32_t> lastRow_{kMaxParams};
    // Only the writer and reader touch their respective slots. The third
    // travels between them, with the high bit indicating a new snapshot.
    Extras snapshots_[3], committed_;
    bool pendingExtras_ = false;
    unsigned writer_ = 1, reader_ = 0;
    std::atomic<unsigned> middle_{2};
    void receiveExtras();
    void commitExtras();
    double applied_[kMaxParams]; // what the audio side has seen; [audio] (or [main] while not active)
    std::atomic<bool> redrawAsked_{false};
    clap_plugin_t plugin_;

    friend struct Glue;
};

template <class Render, class Handle, class Routed> void PluginBase::slices(const clap_process_t* p, Render&& render, Handle&& handle, Routed&& expressionRouted)
{
    const uint32_t frames = p->frames_count;
    const uint32_t count = p->in_events ? p->in_events->size(p->in_events) : 0;
    uint32_t frame = 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        // Read each host event once. Keep equal-time events in host order
        // and apply out-of-block events after the last sample.
        const auto* e = p->in_events->get(p->in_events, i);
        if (!e || e->size < sizeof *e || e->space_id != CLAP_CORE_EVENT_SPACE_ID) continue;
        // A repeated host value needs no DSP boundary. The screen can
        // race the audio thread, so coalesce only when both copies agree.
        if (e->type == CLAP_EVENT_PARAM_VALUE)
        {
            if (e->size < sizeof(clap_event_param_value_t)) continue;
            const auto* v = reinterpret_cast<const clap_event_param_value_t*>(e);
            const clap_id id = v->param_id;
            if (id < def_.paramCount && def_.params[id].id == id)
            {
                if (v->value == applied_[id] && v->value == value(id)) continue;
                const uint32_t end = std::min(frames,e->time);
                if (end > frame) { render(frame,end); frame = end; }
                setFromHost(id,v->value);
                continue;
            }
        }
        else if ((e->type <= CLAP_EVENT_NOTE_CHOKE && e->size < sizeof(clap_event_note_t)) ||
                 (e->type == CLAP_EVENT_TRANSPORT && e->size < sizeof(clap_event_transport_t))) continue;
        if (e->type == CLAP_EVENT_NOTE_EXPRESSION)
        {
            if (e->size < sizeof(clap_event_note_expression_t)) continue;
            // Store incoming pressure and tuning in order. Without a route
            // there is no audible change that needs a render boundary.
            if (!expressionRouted())
            {
                handle(e);
                continue;
            }
        }
        const uint32_t end = std::min(frames, e->time);
        if (end > frame)
        {
            render(frame, end);
            frame = end;
        }
        handle(e);
    }
    if (frame < frames)
        render(frame, frames);
}

} // namespace tpl

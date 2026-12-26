// SPDX-License-Identifier: MIT
#include "plugin_base.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace tpl
{

void installGlue(clap_plugin_t& p); // the CLAP entry points, at the end of this file

PluginBase::PluginBase(const clap_host_t* host, const PluginDef& def) : host_(host), def_(def)
{
    for (uint32_t i = 0; i < def_.paramCount; ++i)
    {
        values_[i].store(def_.params[i].def);
        applied_[i] = def_.params[i].def;
    }
    plugin_ = {};
    plugin_.desc = def_.descriptor;
    plugin_.plugin_data = this;
    installGlue(plugin_);
}

int PluginBase::indexOf(clap_id id) const
{
    // The built-in table is in ID order. Still support sparse IDs.
    if (id < def_.paramCount && def_.params[id].id == id)
        return static_cast<int>(id);
    for (uint32_t i = 0; i < def_.paramCount; ++i)
        if (def_.params[i].id == id)
            return static_cast<int>(i);
    return -1;
}

double PluginBase::clamp(uint32_t index, double v) const
{
    const ParamInfo& p = def_.params[index];
    if (! std::isfinite(v))
        return p.def;
    v = std::min(p.max, std::max(p.min, v));
    return (p.flags & CLAP_PARAM_IS_STEPPED) ? std::round(v) : v;
}

void PluginBase::valueText(uint32_t index, double v, char* out, uint32_t size) const
{
    // A host may ask about any number. The table's functions only know the parameter's range.
    v = clamp(index, v);
    const ParamInfo& p = def_.params[index];
    if (p.toText)
        p.toText(v, out, size);
    else
        std::snprintf(out, size, "%g", v);
}

void PluginBase::setFromHost(uint32_t index, double v)
{
    v = clamp(index, v);
    values_[index].store(v, std::memory_order_relaxed);
    if (applied_[index] != v)
    {
        applied_[index] = v;
        onParamChanged(index, v);
    }
}

void PluginBase::syncParams()
{
    // Take the revision before the scan. An edit racing the scan will
    // publish a later revision and get another pass in the next callback.
    const uint32_t revision = mainRevision_.load(std::memory_order_acquire);
    if (revision == audioRevision_ || (revision & 1u))
        return;
    // A single dial edit is by far the most frequent publication. A batch
    // or any skipped revision still takes the full, coherent snapshot.
    const auto row = revision == audioRevision_+2 ? lastRow_.load(std::memory_order_relaxed) : kMaxParams;
    const auto first = row < def_.paramCount ? row : 0;
    const auto end = row < def_.paramCount ? row+1 : def_.paramCount;
    double copy[kMaxParams];
    for (uint32_t i = first; i < end; ++i)
        copy[i] = values_[i].load(std::memory_order_relaxed);
    receiveExtras();
    std::atomic_thread_fence(std::memory_order_acquire);
    if (revision != mainRevision_.load(std::memory_order_relaxed))
        return; // the next callback takes the complete update
    audioRevision_ = revision;
    commitExtras();
    for (uint32_t i = first; i < end; ++i)
    {
        const double v = copy[i];
        if (v != applied_[i])
        {
            applied_[i] = v;
            onParamChanged(i, v);
        }
    }
}

bool PluginBase::paramEvent(const clap_event_header_t* e)
{
    if (!e || e->size < sizeof *e || e->space_id != CLAP_CORE_EVENT_SPACE_ID)
        return false;
    if ((e->type == CLAP_EVENT_PARAM_GESTURE_BEGIN && e->size < sizeof(clap_event_param_gesture_t)) ||
        (e->type == CLAP_EVENT_PARAM_VALUE && e->size < sizeof(clap_event_param_value_t))) return true;
    if (e->type == CLAP_EVENT_PARAM_GESTURE_BEGIN)
    {
        // A host wraps an encoder turn in a gesture (SPEC 6.4): the screen follows the page that encoder is on.
        const int i = indexOf(reinterpret_cast<const clap_event_param_gesture_t*>(e)->param_id);
        if (i >= 0)
            onHostGesture(static_cast<uint32_t>(i));
        return true;
    }
    if (e->type == CLAP_EVENT_PARAM_GESTURE_END)
        return true;
    if (e->type != CLAP_EVENT_PARAM_VALUE)
        return false;
    const auto* ev = reinterpret_cast<const clap_event_param_value_t*>(e);
    // A value with a note id, key or channel would be per-note automation; these parameters have none (no
    // CLAP_PARAM_IS_AUTOMATABLE_PER_* flag), so every value applies to the whole plug-in.
    const int i = indexOf(ev->param_id);
    if (i >= 0)
        setFromHost(static_cast<uint32_t>(i), ev->value);
    return true;
}

void PluginBase::markDirty() const
{
    if (!host_->get_extension) return;
    auto* state = static_cast<const clap_host_state_t*>(host_->get_extension(host_, CLAP_EXT_STATE));
    if (state && state->mark_dirty) state->mark_dirty(host_);
}

void PluginBase::publishOnly(bool persist)
{
    mainRevision_.fetch_add(1, std::memory_order_acq_rel);
    publishExtras();
    mainRevision_.fetch_add(1, std::memory_order_release);
    if (persist) markDirty();
    if (active_ && host_->request_process) host_->request_process(host_);
    screenChanged();
}

void PluginBase::publishExtras()
{
    lastRow_.store(kMaxParams,std::memory_order_relaxed);
    snapshots_[writer_] = extras_;
    writer_ = middle_.exchange(writer_ | 4u, std::memory_order_acq_rel) & 3u;
}

void PluginBase::receiveExtras()
{
    if (middle_.load(std::memory_order_acquire) & 4u)
    {
        reader_ = middle_.exchange(reader_, std::memory_order_acq_rel) & 3u;
        pendingExtras_ = true;
    }
}

void PluginBase::commitExtras()
{
    if (pendingExtras_)
    {
        pendingExtras_ = false;
        committed_ = snapshots_[reader_];
        onExtrasChanged();
    }
}

void PluginBase::setAllFromMain(const double* values)
{
    onReplaceAll();
    mainRevision_.fetch_add(1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    patch_.fetch_add(1, std::memory_order_release); // pre-load queued reports are stale; only ends already sent pass
    for (uint32_t i = 0; i < def_.paramCount; ++i)
        values_[i].store(clamp(i, values[i]), std::memory_order_relaxed);
    publishExtras();
    mainRevision_.fetch_add(1, std::memory_order_release);
    // A sleeping plug-in hears new values only at its next wake; ask to process so the load sounds at once.
    if (active_ && host_->request_process)
        host_->request_process(host_);
    screenChanged();
}

void PluginBase::editFromScreen(uint32_t index, double v, Gesture gesture)
{
    v = clamp(index, v);
    mainRevision_.fetch_add(1, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_release);
    lastRow_.store(index,std::memory_order_relaxed);
    values_[index].store(v, std::memory_order_relaxed); // heard from the next block on, shown at once
    mainRevision_.fetch_add(1, std::memory_order_release);
    uint32_t w = queueWrite_.load(std::memory_order_relaxed);
    const uint32_t free = kQueueSize - (w - queueRead_.load(std::memory_order_acquire));
    // Whatever is under way, leave room for its last value and its END.
    const uint32_t need = 2u + (gesture == Gesture::Begin ? 2u : gesture == Gesture::Single ? 3u : gesture == Gesture::End ? 0u : 1u);
    if (free >= need)
    {
        const auto patch = patch_.load(std::memory_order_relaxed);
        const auto enqueue = [&](uint16_t type) {
            queue_[w++ % kQueueSize] = {v, patch, type, static_cast<uint8_t>(index)};
        };
        if (gesture == Gesture::Begin || gesture == Gesture::Single)
            enqueue(CLAP_EVENT_PARAM_GESTURE_BEGIN);
        enqueue(CLAP_EVENT_PARAM_VALUE);
        if (gesture == Gesture::End || gesture == Gesture::Single)
            enqueue(CLAP_EVENT_PARAM_GESTURE_END);
        queueWrite_.store(w, std::memory_order_release);
    }
    // else: the host has not called process or flush for a long while; the value is set, only its report is lost.
    askForFlush();
    // flush does not apply the value to the sound: a sleeping plug-in would hear it only at its next wake, and glide
    // to it then. Ask to process now, so it sounds as if the plug-in had never slept (SPEC 11.6). Any thread (CLAP).
    if (active_ && host_->request_process)
        host_->request_process(host_);
}

void PluginBase::endGesture(uint32_t index)
{
    const uint32_t w = queueWrite_.load(std::memory_order_relaxed);
    if (w - queueRead_.load(std::memory_order_acquire) < kQueueSize)
    {
        // Sent only if the host has seen the begin, like every end (sendQueuedEdits).
        queue_[w % kQueueSize] = {0.0, patch_.load(std::memory_order_relaxed), CLAP_EVENT_PARAM_GESTURE_END,
                                  static_cast<uint8_t>(index)};
        queueWrite_.store(w + 1, std::memory_order_release);
    }
    askForFlush();
}

void PluginBase::askForFlush()
{
    if (hostParams_ && hostParams_->request_flush)
        hostParams_->request_flush(host_); // the host then calls process or flush, which sends the queue
}

Rows PluginBase::hostRows(const clap_input_events_t* in) const
{
    Rows rows;
    if (!in)
        return 0;
    const uint32_t count = in->size(in);
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto* e = in->get(in, i);
        if (!e || e->size < sizeof(clap_event_param_value_t) || e->space_id != CLAP_CORE_EVENT_SPACE_ID || e->type != CLAP_EVENT_PARAM_VALUE)
            continue;
        const int row = indexOf(reinterpret_cast<const clap_event_param_value_t*>(e)->param_id);
        if (row >= 0)
            rows[row] = true;
    }
    return rows;
}

bool PluginBase::sendScreenEdits(const clap_output_events_t* out, const clap_input_events_t* in)
{
    uint32_t r = queueRead_.load(std::memory_order_relaxed);
    const uint32_t w = queueWrite_.load(std::memory_order_acquire);
    return r == w || sendQueuedEdits(out, in, r, w);
}

// Keep the empty-queue path in the audio callback. A drain uses the same
// snapshot so concurrent edits wait for the next callback as before.
bool PluginBase::sendQueuedEdits(const clap_output_events_t* out, const clap_input_events_t* in, uint32_t r, uint32_t w)
{
    const Rows dropRows = hostRows(in); // only scan for conflicts when a report is pending
    for (; r != w; ++r)
    {
        const ScreenEdit& edit = queue_[r % kQueueSize];
        // Once the patch changes, only complete gestures the host already saw.
        const bool end = edit.type == CLAP_EVENT_PARAM_GESTURE_END;
        if (end ? !sentBegin_[edit.index] : edit.patch != patch_.load(std::memory_order_acquire))
            continue;
        // A row the host sets in this block/flush wins: drop the older screen VALUE for it
        // (BEGIN/END boundaries still pass, so gestures stay paired around nothing).
        if (edit.type == CLAP_EVENT_PARAM_VALUE && dropRows[edit.index])
            continue;
        const clap_id id = def_.params[edit.index].id;
        if (edit.type == CLAP_EVENT_PARAM_VALUE)
        {
            clap_event_param_value_t v{};
            v.header = {sizeof v, 0, CLAP_CORE_EVENT_SPACE_ID, edit.type, 0};
            v.param_id = id;
            v.note_id = -1;
            v.port_index = -1;
            v.channel = -1;
            v.key = -1;
            v.value = edit.value;
            if (!out || !out->try_push(out, &v.header))
                break;
        }
        else
        {
            clap_event_param_gesture_t g{};
            g.header = {sizeof g, 0, CLAP_CORE_EVENT_SPACE_ID, edit.type, 0};
            g.param_id = id;
            if (!out || !out->try_push(out, &g.header))
                break;
            sentBegin_[edit.index] = !end;
        }
    }
    // The host refused the rest until its next call. Its own values of this call are still newer than those.
    for (uint32_t i = dropRows.any() ? r : w; i != w; ++i)
    {
        ScreenEdit& edit = queue_[i % kQueueSize];
        if (edit.type == CLAP_EVENT_PARAM_VALUE && dropRows[edit.index])
            edit.patch = ~patch_.load(std::memory_order_relaxed); // as stale as one from before a preset load
    }
    queueRead_.store(r, std::memory_order_release);
    return r == w; // false: the remainder waits for the next call, which the caller asks for
}

// The flag and the values it is about are different atomics. The two fences make sure that either render reads the
// new value, or the change finds the flag cleared and asks again; without them, an ARM processor may let both miss,
// and the page keeps showing the old value.
void PluginBase::screenChanged()
{
    std::atomic_thread_fence(std::memory_order_seq_cst);
    if (hostScreen_ && ! redrawAsked_.exchange(true, std::memory_order_relaxed))
        hostScreen_->request_redraw(host_);
}

void PluginBase::screenRendered()
{
    redrawAsked_.store(false, std::memory_order_relaxed);
    std::atomic_thread_fence(std::memory_order_seq_cst);
}

void PluginBase::suggestPage(uint32_t pageIndex)
{
    // The page ids of this plug-in are the page indexes (Glue::page below).
    if (hostRemote_ && hostRemote_->suggest_page && pageIndex < def_.pageCount)
        hostRemote_->suggest_page(host_, pageIndex);
}

// ---- The saved state (clap.state) ------------------------------------------------------------------------------
//
// [version: 1 byte] [count: 2 bytes] then count records of [parameter id: 4 bytes] [value: 8 bytes, IEEE double],
// little-endian. Each value is stored with its id, so a later version that adds parameters still reads old states:
// the new parameters keep their defaults and unknown ids are skipped. A plug-in's note (stateNote) is one more record,
// under an id that is no parameter.

namespace
{
void put(uint8_t*& p, uint64_t v, int bytes)
{
    for (int i = 0; i < bytes; ++i)
        *p++ = static_cast<uint8_t>(v >> (8 * i));
}
uint64_t get(const uint8_t*& p, int bytes)
{
    uint64_t v = 0;
    for (int i = 0; i < bytes; ++i)
        v |= static_cast<uint64_t>(*p++) << (8 * i);
    return v;
}
constexpr uint32_t kMaxRecords = 256;
constexpr clap_id kNoteRecord = 0x45544f4e; // "NOTE"
} // namespace

bool PluginBase::saveState(const clap_ostream_t* stream) const
{
    if (!stream || !stream->write)
        return false;
    uint8_t bytes[3 + kMaxRecords * 12];
    uint8_t* p = bytes;
    const uint64_t note = stateNote();
    double copy[kMaxParams];
    bool extended = extras_.hasB || extras_.locks.any() || extras_.seed;
    for (uint32_t i = 0; i < def_.paramCount; ++i)
    {
        copy[i] = value(i);
        if (i >= kLegacyCount && copy[i] != def_.params[i].def) extended = true;
    }
    const auto count = extended ? def_.paramCount : kLegacyCount;
    put(p, extended ? 2 : 1, 1);
    put(p, count + (note ? 1 : 0) + (extended ? 3 : 0) + (extras_.hasB ? count : 0), 2);
    for (uint32_t i = 0; i < count; ++i)
    {
        const double v = copy[i];
        uint64_t bits;
        std::memcpy(&bits, &v, sizeof bits);
        put(p, def_.params[i].id, 4);
        put(p, bits, 8);
    }
    if (note)
    {
        put(p, kNoteRecord, 4);
        put(p, note, 8);
    }
    if (extended)
    {
        put(p, 0x100, 4);
        put(p, extras_.seed | (uint64_t(extras_.hasB) << 32), 8);
        for (unsigned word = 0; word < 2; ++word)
        {
            uint64_t mask = 0;
            for (unsigned bit = 0; bit < 64 && word*64+bit < count; ++bit)
                if (extras_.locks[word*64+bit]) mask |= uint64_t(1) << bit;
            put(p, 0x101 + word, 4);
            put(p, mask, 8);
        }
        if (extras_.hasB)
            for (unsigned i = 0; i < count; ++i)
            {
                uint64_t bits;
                std::memcpy(&bits, &extras_.b[i], 8);
                put(p, 0x200 + i, 4);
                put(p, bits, 8);
            }
    }
    // A stream may take fewer bytes than offered (CLAP stream.h): write until everything is taken.
    const uint8_t* at = bytes;
    while (at < p)
    {
        const int64_t n = stream->write(stream, at, static_cast<uint64_t>(p - at));
        if (n <= 0 || (uint64_t)n > (uint64_t)(p-at))
            return false;
        at += n;
    }
    return true;
}

bool PluginBase::loadState(const clap_istream_t* stream)
{
    if (!stream || !stream->read)
        return false;
    uint8_t bytes[3 + kMaxRecords * 12];
    uint64_t size = 0;
    for (;;) // a stream may also return fewer bytes than asked: read until it reports the end (0)
    {
        if (size == sizeof bytes)
            return false; // larger than any state this plug-in writes
        const int64_t n = stream->read(stream, bytes + size, sizeof bytes - size);
        if (n < 0 || (uint64_t)n > sizeof bytes - size)
            return false;
        if (n == 0)
            break;
        size += static_cast<uint64_t>(n);
    }
    const uint8_t* p = bytes;
    if (size < 3)
        return false;
    const auto version = static_cast<uint8_t>(get(p, 1));
    const auto count = static_cast<uint32_t>(get(p, 2));
    if (version == 0 || version > def_.stateVersion || size != 3 + count * 12ull)
        return false; // written by a newer version of the plug-in, or damaged: refuse it rather than guess
    double values[kMaxParams];
    Extras next;
    Rows aSeen, bSeen;
    unsigned metadata = 0;
    uint64_t note = 0;
    for (uint32_t i = 0; i < def_.paramCount; ++i)
        values[i] = def_.params[i].def;
    for (uint32_t r = 0; r < count; ++r)
    {
        const auto id = static_cast<clap_id>(get(p, 4));
        const uint64_t bits = get(p, 8);
        double v;
        std::memcpy(&v, &bits, sizeof v);
        const int i = indexOf(id);
        if (id == kNoteRecord)
        {
            if (note || !bits) return false;
            note = bits;
        }
        else if (version == 2 && id >= 0x100 && id <= 0x102)
        {
            const unsigned flag = 1u << (id - 0x100);
            if (metadata & flag) return false;
            metadata |= flag;
            if (id == 0x100)
            {
                if (bits >> 33) return false;
                next.seed = (uint32_t) bits;
                next.hasB = (bits >> 32) != 0;
            }
            else
                for (unsigned b = 0; b < 64; ++b)
                    if ((bits >> b) & 1)
                    {
                        const unsigned row = (id - 0x101)*64 + b;
                        if (row >= def_.paramCount) return false;
                        next.locks[row] = true;
                    }
        }
        else if (version == 2 && id >= 0x200 && id < 0x200 + def_.paramCount)
        {
            const auto j = id - 0x200;
            if (bSeen[j] || !std::isfinite(v) || v != clamp(j,v)) return false;
            next.b[j] = v;
            bSeen[j] = true;
        }
        else if (i >= 0 && (version == 2 || id < kLegacyCount))
        {
            if (aSeen[i] || !std::isfinite(v) || (version == 2 && v != clamp(i,v))) return false;
            values[i] = v;
            aSeen[i] = true;
        }
        else if (version == 2) return false;
    }
    if (version == 2 && (metadata != 7 || aSeen.count() != def_.paramCount ||
                         bSeen.count() != (next.hasB ? def_.paramCount : 0))) return false;
    extras_ = next;
    if (version < def_.stateVersion)
        upgradeState(version, values);
    setAllFromMain(values); // all or nothing: nothing was applied before this point
    onStateLoaded(note);
    return true;
}

// ---- The CLAP entry points: static functions that forward to the object ----------------------------------------

struct Glue
{
    static PluginBase& self(const clap_plugin_t* p) { return *PluginBase::from(p); }

    // clap_plugin_t
    static bool init(const clap_plugin_t* p)
    {
        auto& s = self(p);
        // Host extensions are asked for here, on the main thread. A plug-in may rely on clap.log and clap.params at
        // most; this one also works when any of these is missing (SPEC 14.2).
        const clap_host_t* h = s.host_;
        s.hostParams_ = static_cast<const clap_host_params_t*>(h->get_extension(h, CLAP_EXT_PARAMS));
        s.hostPresetLoad_ = static_cast<const clap_host_preset_load_t*>(h->get_extension(h, CLAP_EXT_PRESET_LOAD));
        if (! s.hostPresetLoad_)
            s.hostPresetLoad_ =
                static_cast<const clap_host_preset_load_t*>(h->get_extension(h, CLAP_EXT_PRESET_LOAD_COMPAT));
        s.hostRemote_ =
            static_cast<const clap_host_remote_controls_t*>(h->get_extension(h, CLAP_EXT_REMOTE_CONTROLS));
        if (! s.hostRemote_)
            s.hostRemote_ =
                static_cast<const clap_host_remote_controls_t*>(h->get_extension(h, CLAP_EXT_REMOTE_CONTROLS_COMPAT));
        const auto* screen = static_cast<const sixteen_host_screen_t*>(h->get_extension(h, SIXTEEN_EXT_SCREEN_HOST));
        if (screen && screen->struct_size >= sizeof(sixteen_host_screen_t) && screen->request_redraw)
            s.hostScreen_ = screen;
        return true;
    }
    static void destroy(const clap_plugin_t* p) { delete &self(p); }
    static bool activate(const clap_plugin_t* p, double rate, uint32_t minFrames, uint32_t maxFrames)
    {
        auto& s = self(p);
        if (!(rate >= 1000 && rate <= 768000)) return false;
        s.sampleRate_ = rate;
        for (uint32_t i = 0; i < s.def_.paramCount; ++i)
            s.applied_[i] = s.value(i);
        s.receiveExtras();
        s.commitExtras();
        s.active_ = s.onActivate(rate);
        return s.active_;
    }
    static void deactivate(const clap_plugin_t* p) { self(p).active_ = false; }
    static bool startProcessing(const clap_plugin_t*) { return true; }
    static void stopProcessing(const clap_plugin_t*) {}
    static void reset(const clap_plugin_t* p) { self(p).onReset(); }
    static clap_process_status process(const clap_plugin_t* p, const clap_process_t* pr)
    {
        if (!pr)
            return CLAP_PROCESS_ERROR;
        auto& s = self(p);
        const bool sent = s.sendScreenEdits(pr->out_events, pr->in_events);
        s.syncParams();
        const auto result = s.onProcess(pr);
        return !sent && result == CLAP_PROCESS_SLEEP ? CLAP_PROCESS_CONTINUE : result;
    }
    static const void* getExtension(const clap_plugin_t* p, const char* id);
    static void onMainThread(const clap_plugin_t* p) { self(p).onMainThread(); }

    // clap.params
    static uint32_t paramCount(const clap_plugin_t* p) { return self(p).def_.paramCount; }
    static bool paramInfo(const clap_plugin_t* p, uint32_t index, clap_param_info_t* info)
    {
        if (!info)
            return false;
        const auto& s = self(p);
        if (index >= s.def_.paramCount)
            return false;
        const ParamInfo& d = s.def_.params[index];
        *info = {};
        info->id = d.id;
        info->flags = d.flags;
        std::snprintf(info->name, sizeof info->name, "%s", d.name);
        info->min_value = d.min;
        info->max_value = d.max;
        info->default_value = d.def;
        return true;
    }
    static bool paramValue(const clap_plugin_t* p, clap_id id, double* out)
    {
        if (!out)
            return false;
        const int i = self(p).indexOf(id);
        if (i < 0)
            return false;
        *out = self(p).value(static_cast<uint32_t>(i));
        return true;
    }
    static bool valueToText(const clap_plugin_t* p, clap_id id, double v, char* out, uint32_t size)
    {
        const int i = self(p).indexOf(id);
        if (i < 0 || !out || size == 0 || !std::isfinite(v))
            return false;
        self(p).valueText(static_cast<uint32_t>(i), v, out, size);
        return true;
    }
    static bool textToValue(const clap_plugin_t* p, clap_id id, const char* text, double* out)
    {
        if (!text || !out)
            return false;
        const int i = self(p).indexOf(id);
        if (i < 0)
            return false;
        const ParamInfo& d = self(p).def_.params[i];
        double v = 0;
        if (d.fromText)
        {
            if (! d.fromText(text, &v))
                return false;
        }
        else
        {
            char* end = nullptr;
            v = std::strtod(text, &end);
            if (end == text)
                return false;
        }
        if (! std::isfinite(v))
            return false;
        *out = self(p).clamp(static_cast<uint32_t>(i), v);
        return true;
    }
    // [audio] while active, [main] while not (SPEC 10, Threads and lifecycle): parameter edits outside process.
    static void flush(const clap_plugin_t* p, const clap_input_events_t* in, const clap_output_events_t* out)
    {
        auto& s = self(p);
        const uint32_t n = in ? in->size(in) : 0;
        for (uint32_t i = 0; i < n; ++i)
            s.paramEvent(in->get(in, i));
        if (!s.sendScreenEdits(out, in) && s.host_->request_callback)
            s.host_->request_callback(s.host_);
    }

    // clap.state
    static bool stateSave(const clap_plugin_t* p, const clap_ostream_t* st) { return self(p).saveState(st); }
    static bool stateLoad(const clap_plugin_t* p, const clap_istream_t* st) { return self(p).loadState(st); }

    // clap.remote-controls
    static uint32_t pageCount(const clap_plugin_t* p) { return self(p).def_.pageCount; }
    static bool page(const clap_plugin_t* p, uint32_t index, clap_remote_controls_page_t* out)
    {
        const auto& s = self(p);
        if (index >= s.def_.pageCount)
            return false;
        const RemotePage& page = s.def_.pages[index];
        *out = {};
        out->page_id = index;
        std::snprintf(out->page_name, sizeof out->page_name, "%s", page.name);
        for (uint32_t k = 0; k < CLAP_REMOTE_CONTROLS_COUNT; ++k)
            out->param_ids[k] = page.params[k];
        return true;
    }

    // clap.audio-ports: an instrument has one main stereo output; an effect also one main stereo input, which the
    // host may give as the same buffer as the output ("in place").
    static uint32_t portCount(const clap_plugin_t* p, bool input) { return input ? (self(p).def_.effect ? 1 : 0) : 1; }
    static bool port(const clap_plugin_t* p, uint32_t index, bool input, clap_audio_port_info_t* info)
    {
        if (index != 0 || (input && ! self(p).def_.effect))
            return false;
        *info = {};
        info->id = 0;
        std::snprintf(info->name, sizeof info->name, "%s", input ? "Input" : "Output");
        info->flags = CLAP_AUDIO_PORT_IS_MAIN;
        info->channel_count = 2;
        info->port_type = CLAP_PORT_STEREO;
        info->in_place_pair = self(p).def_.effect ? 0 : CLAP_INVALID_ID;
        return true;
    }
};

namespace
{
const clap_plugin_params_t kParams = {Glue::paramCount, Glue::paramInfo, Glue::paramValue,
                                      Glue::valueToText, Glue::textToValue, Glue::flush};
const clap_plugin_state_t kState = {Glue::stateSave, Glue::stateLoad};
const clap_plugin_remote_controls_t kRemoteControls = {Glue::pageCount, Glue::page};
const clap_plugin_audio_ports_t kAudioPorts = {Glue::portCount, Glue::port};
} // namespace

const void* Glue::getExtension(const clap_plugin_t* p, const char* id)
{
    if (! std::strcmp(id, CLAP_EXT_PARAMS))
        return &kParams;
    if (! std::strcmp(id, CLAP_EXT_STATE))
        return &kState;
    if (! std::strcmp(id, CLAP_EXT_REMOTE_CONTROLS) || ! std::strcmp(id, CLAP_EXT_REMOTE_CONTROLS_COMPAT))
        return &kRemoteControls;
    if (! std::strcmp(id, CLAP_EXT_AUDIO_PORTS))
        return &kAudioPorts;
    return self(p).onExtension(id);
}

void installGlue(clap_plugin_t& p)
{
    p.init = Glue::init;
    p.destroy = Glue::destroy;
    p.activate = Glue::activate;
    p.deactivate = Glue::deactivate;
    p.start_processing = Glue::startProcessing;
    p.stop_processing = Glue::stopProcessing;
    p.reset = Glue::reset;
    p.process = Glue::process;
    p.get_extension = Glue::getExtension;
    p.on_main_thread = Glue::onMainThread;
}

} // namespace tpl

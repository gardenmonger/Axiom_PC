/*
  ==============================================================================

    SynthEngine.h

    The playable instrument: 16-voice polyphonic engine consuming an
    InstrumentPatch, with sample-accurate MIDI, pitch bend, mod wheel,
    sustain pedal, glide, and the post-voice EffectsChain.

    Threading contract
    ------------------
      - processBlock() runs on the audio thread only. No locks, no
        allocations, no system calls.
      - setPatch() runs on the message thread. The patch (trivially
        copyable) is written into the inactive slot of a two-slot buffer,
        then the slot index is flipped atomically. The caller (PluginProcessor)
        coalesces updates to at most one per timer tick, so a slot is never
        rewritten while the audio thread could still be reading it. The DDSP
        timbre block (heap-backed control frames, see Core/DdspTimbre.h)
        rides in a parallel slot pair guarded by the same index flip, so
        patch, wavetables and timbre always swap together.
      - Continuous user/host parameters (cutoff, ADSR, FX sends…) arrive
        through RuntimeOverrides: raw atomic floats owned by the APVTS,
        merged over the patch at block start. Offline rendering passes no
        overrides and hears the pure patch.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>

#include "Voice.h"
#include "EffectsChain.h"
#include "../Core/InstrumentPatch.h"
#include "../Core/DdspTimbre.h"

namespace axiom
{

/** Raw parameter taps from the APVTS (message/audio-thread safe by design of
    juce::AudioProcessorValueTreeState::getRawParameterValue). Null pointers
    mean "no override — use the patch value". */
struct RuntimeOverrides
{
    std::atomic<float>* cutoff        = nullptr;
    std::atomic<float>* resonance     = nullptr;
    std::atomic<float>* drive         = nullptr;
    std::atomic<float>* filterType    = nullptr;
    std::atomic<float>* filterEnvAmt  = nullptr;

    std::atomic<float>* ampAttack     = nullptr;
    std::atomic<float>* ampDecay      = nullptr;
    std::atomic<float>* ampSustain    = nullptr;
    std::atomic<float>* ampRelease    = nullptr;

    std::atomic<float>* fltAttack     = nullptr;
    std::atomic<float>* fltDecay      = nullptr;
    std::atomic<float>* fltSustain    = nullptr;
    std::atomic<float>* fltRelease    = nullptr;

    std::atomic<float>* lfoRate       = nullptr;
    std::atomic<float>* lfoPitch      = nullptr;
    std::atomic<float>* lfoCutoff     = nullptr;

    std::atomic<float>* detune        = nullptr;
    std::atomic<float>* noiseLevel    = nullptr;
    std::atomic<float>* glide         = nullptr;

    std::atomic<float>* satDrive      = nullptr;
    std::atomic<float>* chorusMix     = nullptr;
    std::atomic<float>* delayMix      = nullptr;
    std::atomic<float>* delayTime     = nullptr;
    std::atomic<float>* delayFeedback = nullptr;
    std::atomic<float>* reverbMix     = nullptr;
    std::atomic<float>* reverbSize    = nullptr;
    std::atomic<float>* width         = nullptr;

    std::atomic<float>* masterGain    = nullptr;

    /** EngineMode choice index (Recipe / DDSP / Both). */
    std::atomic<float>* engineMode    = nullptr;

    // SK-1 pitch-stretch layer toggle/blend + per-layer levels.
    std::atomic<float>* stretchOn     = nullptr;
    std::atomic<float>* recipeLevel   = nullptr;
    std::atomic<float>* ddspLevel     = nullptr;
    std::atomic<float>* stretchLevel  = nullptr;
    std::atomic<float>* stretchCrush  = nullptr;

    /** Sample-layer engine choice index (SK-1 Lo-Fi / Modern HQ). */
    std::atomic<float>* samplerEngine = nullptr;

    // Motion FX: tempo-synced reverse + granular.
    std::atomic<float>* revOn         = nullptr;
    std::atomic<float>* revDiv        = nullptr;
    std::atomic<float>* grainOn       = nullptr;
    std::atomic<float>* grainDiv      = nullptr;
    std::atomic<float>* motionTexture = nullptr;
    std::atomic<float>* motionMix     = nullptr;
};

//==============================================================================
class SynthEngine
{
public:
    static constexpr int maxVoices = 16;

    void prepare (double sampleRate, int maxBlockSize);
    void releaseResources();

    /** Message thread. Copies the patch into the inactive slot and flips.
        The current DDSP timbre is carried over unchanged (knob edits and
        preset saves must not drop the resynthesis layer). */
    void setPatch (const InstrumentPatch& newPatch);

    /** Message thread. Installs a patch AND new DDSP timbre / SK-1 sample
        blocks in one atomic flip (pass default-constructed blocks to clear
        a layer — e.g. a preset that never carried one). */
    void setPatch (const InstrumentPatch& newPatch, DdspTimbre newTimbre,
                   SamplerSource newSample);

    /** Returns a copy of the patch the audio thread currently plays. */
    InstrumentPatch getPatch() const noexcept;

    /** Message thread only: the active DDSP timbre (for state/preset
        serialization). The reference is invalidated by the next setPatch. */
    const DdspTimbre& getDdspTimbre() const noexcept;

    /** Message thread only: the active SK-1 sample (for state/preset
        serialization). The reference is invalidated by the next setPatch. */
    const SamplerSource& getSamplerSource() const noexcept;

    void setOverrides (const RuntimeOverrides* o) noexcept   { overrides = o; }

    /** Audio thread, before processBlock: host tempo/position for the
        tempo-synced FX. Defaults (120 BPM, stopped) apply when never set. */
    void setTransport (const TransportInfo& t) noexcept      { transport = t; }

    /** Audio thread. Renders synth + FX into `buffer` (replaces content). */
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi);

    int  getActiveVoiceCount() const noexcept   { return activeVoiceCount.load (std::memory_order_relaxed); }

    /** Offline utility (export/audition): renders one note through a private
        engine instance. Safe to call from any background thread. */
    static juce::AudioBuffer<float> renderNoteOffline (const InstrumentPatch& patch,
                                                       int midiNote, float velocity,
                                                       double holdSeconds, double tailSeconds,
                                                       double sampleRate);

private:
    void handleMidiEvent (const juce::MidiMessage& m);
    void noteOn  (int note, float velocity);
    void noteOff (int note);
    void renderSegment (int startSample, int numSamples);
    InstrumentPatch buildEffectivePatch (const InstrumentPatch& base) const noexcept;

    Voice* findVoiceToSteal() noexcept;

    std::array<Voice, maxVoices> voices;
    std::array<bool, maxVoices>  sustainHeld {};   // released while pedal down

    EffectsChain fx;

    // Two-slot lock-free patch handoff (see header comment). Spectral
    // wavetables, the DDSP timbre and the SK-1 sample are built into the
    // matching slot before the index flips, so they all swap together.
    std::array<InstrumentPatch, 2>     patchSlots;
    std::array<dsp::WavetableSet, 2>   tableSlots;
    std::array<DdspTimbre, 2>          ddspSlots;
    std::array<SamplerSource, 2>       samplerSlots;
    std::atomic<int> activePatchSlot { 0 };

    /** Writes patch + wavetables into the inactive slot and returns its
        index; callers fill the matching ddsp slot, then flip. */
    int prepareInactiveSlot (const InstrumentPatch& newPatch);

    // Effective (patch + overrides) + tables for the current block; audio
    // thread only, refreshed from a single slot-index load per block.
    InstrumentPatch effective;
    const dsp::WavetableSet* currentTables  = nullptr;
    const DdspTimbre*        currentTimbre  = nullptr;
    const SamplerSource*     currentSampler = nullptr;
    LayerMix layerMix;

    const RuntimeOverrides* overrides = nullptr;

    TransportInfo transport;              // set per block by the processor

    juce::AudioBuffer<float> mixBuffer;   // preallocated stereo scratch

    double  sr = 44100.0;
    float   bendSemis   = 0.0f;
    float   modWheel    = 0.0f;
    bool    sustainPedal = false;
    float   lastNoteHz  = 0.0f;
    int64_t noteCounter = 0;

    std::atomic<int> activeVoiceCount { 0 };
};

} // namespace axiom

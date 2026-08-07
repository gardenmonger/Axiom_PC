/*
  ==============================================================================

    EffectsChain.h

    Post-voice stereo effects rack:

        saturation -> motion FX (reverse -> granular) -> chorus
                   -> stereo delay -> reverb -> width (M/S) -> gain

    The motion FX are tempo-synced buffer processors: reverse replays the
    previous sync division backwards, granular rebuilds the signal from
    windowed grains one division long. Both phase-lock to the host beat
    grid while the transport runs and free-run otherwise.

    All memory is allocated in prepare(); process() is allocation- and
    lock-free. Delay time changes are slewed (one-pole toward target) to
    avoid zipper clicks; reverb/chorus parameters are set per block.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>
#include <vector>

#include "../Core/InstrumentPatch.h"

namespace axiom
{

/** Host transport snapshot handed to the FX chain each block so the
    tempo-synced processors can size and phase-lock their windows.
    Defaults describe a stopped 120 BPM host (standalone / offline). */
struct TransportInfo
{
    double bpm         = 120.0;
    double ppqPosition = 0.0;
    bool   playing     = false;
};

class EffectsChain
{
public:
    void prepare (double sampleRate, int maxBlockSize, int numChannels = 2)
    {
        sr = sampleRate;

        juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) maxBlockSize,
                                      (juce::uint32) numChannels };
        chorus.prepare (spec);
        chorus.setCentreDelay (7.0f);
        chorus.setFeedback (0.0f);

        reverb.setSampleRate (sampleRate);

        const int delayCapacity = (int) (2.0 * sampleRate) + 8;
        for (auto& d : delayBuf)
            d.assign ((size_t) delayCapacity, 0.0f);
        delayWrite = 0;
        delaySamplesSmoothed = (float) (0.35 * sampleRate);

        // Motion FX: reverse needs 2x its longest window (read the previous
        // slice while recording the current one); grains reach back up to
        // one window + spray into their history.
        const int revCapacity = (int) (2.0 * maxRevWindowSeconds * sampleRate) + 8;
        for (auto& b : revBuf)
            b.assign ((size_t) revCapacity, 0.0f);

        const int grainCapacity = (int) (grainHistorySeconds * sampleRate) + 8;
        for (auto& b : grainBuf)
            b.assign ((size_t) grainCapacity, 0.0f);

        motionDry.setSize (2, maxBlockSize, false, true, true);

        revAmt.reset (sampleRate, 0.015);
        grainAmt.reset (sampleRate, 0.015);
        motionMixSmoothed.reset (sampleRate, 0.02);

        gainSmoothed.reset (sampleRate, 0.02);
        reset();
    }

    void reset()
    {
        chorus.reset();
        reverb.reset();
        for (auto& d : delayBuf)
            std::fill (d.begin(), d.end(), 0.0f);
        chorusWasOn = delayWasOn = reverbWasOn = false;

        for (auto& b : revBuf)
            std::fill (b.begin(), b.end(), 0.0f);
        for (auto& b : grainBuf)
            std::fill (b.begin(), b.end(), 0.0f);
        revWrite = revPhase = revLatch = 0;
        grainWrite = 0;
        grainSpawnCountdown = 0;
        grains.fill ({});
        revWasEnabled = false;
    }

    /** `numSamples` may be smaller than the buffer's allocated size — only
        that many samples are processed. Passing the allocated size for a
        short host block would cycle stale samples through the delay/reverb
        state and feed them back into the audible region. */
    void process (juce::AudioBuffer<float>& buffer, const FxParams& fx, int numSamples,
                  const TransportInfo& transport = {}) noexcept
    {
        const int n = juce::jmin (numSamples, buffer.getNumSamples());
        if (n <= 0 || buffer.getNumChannels() < 2)
            return;

        float* l = buffer.getWritePointer (0);
        float* r = buffer.getWritePointer (1);

        // --- Saturation ------------------------------------------------------
        if (fx.satDrive > 0.001f)
        {
            const float pre  = 1.0f + 6.0f * fx.satDrive;
            const float post = 1.0f / std::tanh (pre * 0.8f);
            for (int i = 0; i < n; ++i)
            {
                l[i] = std::tanh (l[i] * pre * 0.8f) * post * 0.8f;
                r[i] = std::tanh (r[i] * pre * 0.8f) * post * 0.8f;
            }
        }

        // --- Motion FX (tempo-synced reverse -> granular) --------------------
        processMotionFx (l, r, n, fx, transport);

        // --- Chorus ----------------------------------------------------------
        const bool chorusOn = fx.chorusMix > 0.001f;
        if (chorusOn)
        {
            if (! chorusWasOn)
                chorus.reset();               // don't replay a stale mod buffer

            chorus.setRate (juce::jlimit (0.05f, 10.0f, fx.chorusRateHz));
            chorus.setDepth (juce::jlimit (0.0f, 1.0f, fx.chorusDepth));
            chorus.setMix (juce::jlimit (0.0f, 1.0f, fx.chorusMix));

            juce::dsp::AudioBlock<float> block (buffer);
            auto sub = block.getSubBlock (0, (size_t) n);
            juce::dsp::ProcessContextReplacing<float> ctx (sub);
            chorus.process (ctx);
        }
        chorusWasOn = chorusOn;

        // --- Stereo delay (cross-fed ping-pong flavour) -----------------------
        const bool delayOn = fx.delayMix > 0.001f;
        if (delayOn)
        {
            if (! delayWasOn)                 // don't replay echoes from last time
                for (auto& d : delayBuf)
                    std::fill (d.begin(), d.end(), 0.0f);

            const float targetSamples = juce::jlimit (1.0f, (float) delayBuf[0].size() - 4.0f,
                                                      fx.delayTimeMs * 0.001f * (float) sr);
            const float fb  = juce::jlimit (0.0f, 0.9f, fx.delayFeedback);
            const float mix = juce::jlimit (0.0f, 1.0f, fx.delayMix);
            const int   cap = (int) delayBuf[0].size();

            for (int i = 0; i < n; ++i)
            {
                delaySamplesSmoothed += 0.0005f * (targetSamples - delaySamplesSmoothed);

                const float readPos = (float) delayWrite - delaySamplesSmoothed;
                const int   idx0    = ((int) readPos % cap + cap) % cap;
                const int   idx1    = (idx0 + 1) % cap;
                const float frac    = readPos - std::floor (readPos);

                const float dl = delayBuf[0][(size_t) idx0] * (1.0f - frac)
                               + delayBuf[0][(size_t) idx1] * frac;
                const float dr = delayBuf[1][(size_t) idx0] * (1.0f - frac)
                               + delayBuf[1][(size_t) idx1] * frac;

                // Cross feedback L<->R for width.
                delayBuf[0][(size_t) delayWrite] = l[i] + dr * fb;
                delayBuf[1][(size_t) delayWrite] = r[i] + dl * fb;
                delayWrite = (delayWrite + 1) % cap;

                l[i] += dl * mix;
                r[i] += dr * mix;
            }
        }
        delayWasOn = delayOn;

        // --- Reverb ------------------------------------------------------------
        const bool reverbOn = fx.reverbMix > 0.001f;
        if (reverbOn)
        {
            if (! reverbWasOn)
                reverb.reset();               // don't replay a stale tail

            juce::Reverb::Parameters rp;
            rp.roomSize   = juce::jlimit (0.0f, 1.0f, fx.reverbSize);
            rp.damping    = 0.45f;
            rp.wetLevel   = juce::jlimit (0.0f, 1.0f, fx.reverbMix) * 0.8f;
            rp.dryLevel   = 1.0f;
            rp.width      = 1.0f;
            reverb.setParameters (rp);
            reverb.processStereo (l, r, n);
        }
        reverbWasOn = reverbOn;

        // --- Width (mid/side) ---------------------------------------------------
        {
            const float w = juce::jlimit (0.0f, 2.0f, fx.stereoWidth);
            if (std::abs (w - 1.0f) > 0.01f)
            {
                for (int i = 0; i < n; ++i)
                {
                    const float mid  = 0.5f * (l[i] + r[i]);
                    const float side = 0.5f * (l[i] - r[i]) * w;
                    l[i] = mid + side;
                    r[i] = mid - side;
                }
            }
        }

        // --- Output gain -----------------------------------------------------------
        gainSmoothed.setTargetValue (juce::Decibels::decibelsToGain (fx.gainDb));
        for (int i = 0; i < n; ++i)
        {
            const float g = gainSmoothed.getNextValue();
            l[i] *= g;
            r[i] *= g;
        }

        // --- Soft-clip safety --------------------------------------------------
        // Chord peaks that exceed full scale would hard-clip in the host and
        // read as pops. Transparent below the knee, tanh above, asymptote 1.0.
        for (int i = 0; i < n; ++i)
        {
            l[i] = softClip (l[i]);
            r[i] = softClip (r[i]);
        }
    }

private:
    static float softClip (float x) noexcept
    {
        constexpr float knee = 0.8f;
        const float a = std::abs (x);
        if (a <= knee)
            return x;
        const float y = knee + (1.0f - knee) * std::tanh ((a - knee) / (1.0f - knee));
        return x < 0.0f ? -y : y;
    }

    static int wrapIndex (int i, int cap) noexcept
    {
        i %= cap;
        return i < 0 ? i + cap : i;
    }

    //==============================================================================
    // Motion FX: tempo-synced reverse + granular.
    //
    // Both history buffers record continuously — even while their effect is
    // bypassed — so toggling one on mid-performance plays real audio
    // immediately instead of a division of silence. Toggle transitions ride
    // 15 ms amount ramps (revAmt/grainAmt) so switching never clicks, and
    // the whole section is blended against a dry snapshot by motionMix.
    //==============================================================================
    void processMotionFx (float* l, float* r, int n, const FxParams& fx,
                          const TransportInfo& t) noexcept
    {
        // Defensive: hosts occasionally exceed the promised block size
        // (same guard SynthEngine keeps on its mix buffer).
        if (n > motionDry.getNumSamples())
            motionDry.setSize (2, n, false, true, true);

        revAmt.setTargetValue (fx.revOn ? 1.0f : 0.0f);
        grainAmt.setTargetValue (fx.grainOn ? 1.0f : 0.0f);
        motionMixSmoothed.setTargetValue (juce::jlimit (0.0f, 1.0f, fx.motionMix));

        const bool revActive   = fx.revOn   || revAmt.getCurrentValue()   > 0.001f;
        const bool grainActive = fx.grainOn || grainAmt.getCurrentValue() > 0.001f;
        const bool sectionOn   = revActive || grainActive;

        const double bpm            = juce::jlimit (20.0, 999.0, t.bpm > 0.0 ? t.bpm : 120.0);
        const double secondsPerBeat = 60.0 / bpm;

        if (sectionOn)
        {
            motionDry.copyFrom (0, 0, l, n);
            motionDry.copyFrom (1, 0, r, n);
        }

        // --- Reverse: replay the previous sync window backwards --------------
        {
            const float beats  = revDivisionBeats[juce::jlimit (0, 4, fx.revDiv)];
            const int   cap    = (int) revBuf[0].size();
            const int   window = juce::jlimit (256, cap / 2 - 4,
                                               (int) (beats * secondsPerBeat * sr));

            // Phase-lock slices to the host beat grid while playing so they
            // land on the beat; resync only on real jumps (transport loop,
            // tempo change) — steady playback tracks the grid by itself.
            if (t.playing)
            {
                double phaseBeats = std::fmod (t.ppqPosition, (double) beats);
                if (phaseBeats < 0.0)
                    phaseBeats += beats;
                const int gridPhase = juce::jlimit (0, window - 1,
                                                    (int) (phaseBeats / beats * window));
                if (std::abs (gridPhase - revPhase) > 1024)
                {
                    revPhase = gridPhase;
                    revLatch = wrapIndex (revWrite - revPhase, cap);
                }
            }
            else if (fx.revOn && ! revWasEnabled)
            {
                revPhase = 0;                  // free-run: fresh slice on enable
                revLatch = revWrite;
            }
            revWasEnabled = fx.revOn;

            if (revPhase >= window)            // division shortened under us
            {
                revPhase = 0;
                revLatch = revWrite;
            }

            // Raised-cosine edge gates hide the seam between slices.
            const int fadeLen = juce::jmax (32, juce::jmin (window / 8, (int) (0.008 * sr)));

            for (int i = 0; i < n; ++i)
            {
                const float a = revAmt.getNextValue();

                revBuf[0][(size_t) revWrite] = l[i];
                revBuf[1][(size_t) revWrite] = r[i];

                if (a > 0.0001f)
                {
                    float env = 1.0f;
                    if (revPhase < fadeLen)
                        env = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi
                                                      * (float) revPhase / (float) fadeLen);
                    else if (window - revPhase <= fadeLen)
                        env = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi
                                                      * (float) (window - revPhase) / (float) fadeLen);

                    const int read = wrapIndex (revLatch - 1 - revPhase, cap);
                    const float wl = revBuf[0][(size_t) read] * env;
                    const float wr = revBuf[1][(size_t) read] * env;
                    l[i] += (wl - l[i]) * a;
                    r[i] += (wr - r[i]) * a;
                }

                revWrite = revWrite + 1 == cap ? 0 : revWrite + 1;
                if (++revPhase >= window)
                {
                    revPhase = 0;
                    revLatch = revWrite;
                }
            }
        }

        // --- Granular: rebuild the signal from windowed grains ---------------
        {
            const float beats   = grainDivisionBeats[juce::jlimit (0, 3, fx.grainDiv)];
            const int   cap     = (int) grainBuf[0].size();
            const float texture = juce::jlimit (0.0f, 1.0f, fx.motionTexture);

            const int grainLen = juce::jlimit (128, cap / 4,
                                               (int) (beats * secondsPerBeat * sr));

            // Texture macro: low = tight beat-locked repeats (Hann at 50%
            // overlap sums flat), high = dense spray cloud with reversed grains.
            const int   overlap  = 2 + (int) std::lround (texture * 3.0f);   // 2..5 voices
            const int   interval = juce::jmax (64, grainLen / overlap);
            const int   sprayMax = (int) (texture * texture * 0.35 * sr);
            const float revProb  = texture * 0.5f;
            const float norm     = 1.0f / std::sqrt ((float) overlap * 0.5f);

            if (t.playing && grainActive)
            {
                const double spawnBeats = (double) beats / overlap;
                double ph = std::fmod (t.ppqPosition, spawnBeats);
                if (ph < 0.0)
                    ph += spawnBeats;
                const int untilNext = (int) ((1.0 - ph / spawnBeats) * interval);
                if (std::abs (untilNext - grainSpawnCountdown) > 1024)
                    grainSpawnCountdown = untilNext;
            }

            for (int i = 0; i < n; ++i)
            {
                const float a = grainAmt.getNextValue();

                grainBuf[0][(size_t) grainWrite] = l[i];
                grainBuf[1][(size_t) grainWrite] = r[i];

                if (a > 0.0001f)
                {
                    if (--grainSpawnCountdown <= 0)
                    {
                        grainSpawnCountdown = interval;
                        for (auto& g : grains)
                        {
                            if (g.active)
                                continue;
                            g.active   = true;
                            g.reversed = rng.nextFloat() < revProb;
                            g.age      = 0;
                            g.length   = grainLen;
                            const int spray = sprayMax > 0 ? rng.nextInt (sprayMax) : 0;
                            g.start    = wrapIndex (grainWrite - grainLen - spray, cap);
                            break;
                        }
                    }

                    float accL = 0.0f, accR = 0.0f;
                    for (auto& g : grains)
                    {
                        if (! g.active)
                            continue;
                        const int offset = g.reversed ? g.length - 1 - g.age : g.age;
                        const int idx    = g.start + offset >= cap ? g.start + offset - cap
                                                                   : g.start + offset;
                        const float w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi
                                                                * ((float) g.age + 0.5f) / (float) g.length);
                        accL += grainBuf[0][(size_t) idx] * w;
                        accR += grainBuf[1][(size_t) idx] * w;
                        if (++g.age >= g.length)
                            g.active = false;
                    }
                    l[i] += (accL * norm - l[i]) * a;
                    r[i] += (accR * norm - r[i]) * a;
                }

                grainWrite = grainWrite + 1 == cap ? 0 : grainWrite + 1;
            }

            // Fully faded out: drop leftover grains so a later re-enable
            // doesn't resume stale voices pointing at overwritten history.
            if (! fx.grainOn && grainAmt.getCurrentValue() <= 0.0001f)
                for (auto& g : grains)
                    g.active = false;
        }

        // --- Section wet/dry --------------------------------------------------
        if (sectionOn)
        {
            const float* dl = motionDry.getReadPointer (0);
            const float* dr = motionDry.getReadPointer (1);
            for (int i = 0; i < n; ++i)
            {
                const float m = motionMixSmoothed.getNextValue();
                l[i] = dl[i] + (l[i] - dl[i]) * m;
                r[i] = dr[i] + (r[i] - dr[i]) * m;
            }
        }
        else
        {
            motionMixSmoothed.skip (n);
        }
    }

    double sr = 44100.0;

    juce::dsp::Chorus<float> chorus;
    juce::Reverb             reverb;

    std::array<std::vector<float>, 2> delayBuf;
    int   delayWrite = 0;
    float delaySamplesSmoothed = 0.0f;

    // Motion FX state (see processMotionFx). Division tables are indexed by
    // the revDiv/grainDiv patch fields — order frozen with the parameters.
    static constexpr double maxRevWindowSeconds = 4.0;
    static constexpr double grainHistorySeconds = 4.0;
    static constexpr float  revDivisionBeats[5]   = { 0.25f, 0.5f, 1.0f, 2.0f, 4.0f };  // 1/16 .. 1 bar
    static constexpr float  grainDivisionBeats[4] = { 0.125f, 0.25f, 0.5f, 1.0f };      // 1/32 .. 1/4

    struct Grain
    {
        bool active = false, reversed = false;
        int  age = 0, length = 0, start = 0;
    };

    std::array<std::vector<float>, 2> revBuf, grainBuf;
    int  revWrite = 0, revPhase = 0, revLatch = 0;
    bool revWasEnabled = false;

    std::array<Grain, 16> grains {};
    int grainWrite = 0, grainSpawnCountdown = 0;

    juce::Random rng { 0x9e3779b9 };   // fixed seed: offline renders reproducible

    juce::AudioBuffer<float> motionDry;
    juce::SmoothedValue<float> revAmt, grainAmt, motionMixSmoothed { 1.0f };

    // Off->on edge detection so a section entered mid-performance starts
    // from silence instead of replaying whatever it held when last active.
    bool chorusWasOn = false, delayWasOn = false, reverbWasOn = false;

    juce::SmoothedValue<float> gainSmoothed { 1.0f };
};

} // namespace axiom

#pragma once
#include <algorithm>
#include <cmath>

// Rack-free envelope/LFO/tracker engines for Collider Synth (design SS8, SS10).
// Segment shapes follow the firmware envelope (exponential interpolation
// between segment endpoints); times are the clone's real-second values.

static inline float csdVeClamp01(float v) { return std::isfinite(v) ? (v < 0.f ? 0.f : (v > 1.f ? 1.f : v)) : 0.f; }
static inline float csdVeSanitize(float v) { return std::isfinite(v) ? v : 0.f; }

// Synced LFO divisions (design SS8 clone table), beats per cycle.
static const float kCsdDivisionBeats[15] = {
	4.f, 3.f, 2.f, 1.5f, 1.f, 0.75f, 0.5f, 1.f / 3.f, 0.25f, 1.f / 6.f,
	0.125f, 1.f / 12.f, 0.0625f, 1.f / 24.f, 1.f / 96.f
};
static const char* kCsdDivisionNames[15] = {
	"Whole note (4 beats)", "Dotted half (3 beats)", "Half note (2 beats)",
	"Dotted quarter (1.5 beats)", "Quarter note (1 beat)", "Dotted eighth (0.75 beats)",
	"Eighth note (0.5 beats)", "Eighth triplet (1/3 beat)", "Sixteenth (0.25 beats)",
	"Sixteenth triplet (1/6 beat)", "Thirty-second (0.125 beats)",
	"Thirty-second triplet (1/12 beat)", "Sixty-fourth (0.0625 beats)",
	"Sixty-fourth triplet (1/24 beat)", "1/96 note (0.0417 beats)"
};

// ADSR envelope: exponential segment interpolation (firmware env_expo curve).
struct CsdEnvelope {
	enum Stage { ATTACK = 0, DECAY = 1, SUSTAIN = 2, RELEASE = 3, DEAD = 4 };
	int stage = DEAD;
	float value = 0.f;
	float segStart = 0.f;
	float segTarget = 0.f;
	float segPhase = 0.f; // 0..1 through current segment
	float attack = 0.001f, decay = 0.033f, sustain = 0.f, release = 0.033f;

	void reset() { *this = CsdEnvelope(); }
	bool isDead() const { return stage == DEAD; }
	void triggerAttack() {
		stage = ATTACK;
		segStart = value;
		segTarget = 1.f;
		segPhase = 0.f;
	}
	void triggerRelease() {
		if (stage == DEAD)
			return;
		stage = RELEASE;
		segStart = value;
		segTarget = 0.f;
		segPhase = 0.f;
	}
	static float expoCurve(float p) {
		// (1-exp(-4p)) normalised to 1 at p=1 (firmware env_expo table shape).
		return (1.f - std::exp(-4.f * p)) / 0.9816843611f;
	}
	float process(float dt) {
		if (stage == DEAD) {
			value = 0.f;
			return 0.f;
		}
		if (stage == SUSTAIN) {
			value = csdVeClamp01(sustain);
			return value;
		}
		float segTime = 0.001f;
		if (stage == ATTACK)
			segTime = std::max(0.001f, attack);
		else if (stage == DECAY)
			segTime = std::max(0.001f, decay);
		else if (stage == RELEASE)
			segTime = std::max(0.001f, release);
		if (dt > 0.f)
			segPhase += dt / segTime;
		if (segPhase >= 1.f) {
			value = segTarget;
			if (stage == ATTACK) {
				stage = DECAY;
				segStart = 1.f;
				segTarget = csdVeClamp01(sustain);
				segPhase = 0.f;
			} else if (stage == DECAY) {
				stage = SUSTAIN;
				value = csdVeClamp01(sustain);
			} else if (stage == RELEASE) {
				stage = DEAD;
				value = 0.f;
			}
			return csdVeClamp01(value);
		}
		float mapped = expoCurve(std::min(1.f, segPhase));
		value = segStart + (segTarget - segStart) * mapped;
		return csdVeClamp01(csdVeSanitize(value));
	}
};

// LFO: shapes 0 Triangle, 1 Square, 2 Sample & Hold, 3 Ramp ascending,
// 4-19 Wavetable LFO 1-16 (LfoData.hpp tables, included by the module).
struct CsdLfo {
	float phase = 0.f;
	float shValue = 0.f;
	bool loopedFlag = false;
	uint32_t rng = 2463534242u;
	void reset() { *this = CsdLfo(); }
	void setPhase(float p) {
		loopedFlag = p <= phase;
		phase = std::isfinite(p) ? p - std::floor(p) : 0.f;
	}
	bool looped() const { return loopedFlag; }
	float random01() {
		rng = rng * 1664525u + 1013904223u;
		return (float)(rng >> 9) / (float)(1 << 23);
	}
	// Advance by phaseAdvance cycles, return bipolar -1..1.
	// Wavetable lookup is supplied by the caller via wavetableValue(phase).
	template <typename WaveFn>
	float process(int shape, float phaseAdvance, WaveFn wavetableValue) {
		float adv = std::max(0.f, csdVeSanitize(phaseAdvance));
		loopedFlag = (phase + adv) >= 1.f;
		phase += adv;
		phase -= std::floor(phase);
		if (loopedFlag && shape == 2)
			shValue = random01() * 2.f - 1.f;
		switch (shape) {
			case 0: return phase < 0.5f ? 1.f - phase * 4.f : phase * 4.f - 3.f;
			case 1: return phase < 0.5f ? -1.f : 1.f;
			case 2: return shValue;
			case 3: return phase * 2.f - 1.f;
			default: return csdVeSanitize(wavetableValue(phase));
		}
	}
};

// Suite BPM tracker (design SS10): 30-300 BPM valid range, measurement
// valid while age <= 2x last interval, long gap discards and the next
// edge re-measures, unpatch clears.
struct CsdBpmTracker {
	double time = 0.0;        // accumulated engine time (seconds)
	double lastEdgeTime = -1.0;
	double lastInterval = 0.0;
	float bpm = 0.f;
	bool valid = false;
	void reset() {
		time = 0.0;
		lastEdgeTime = -1.0;
		lastInterval = 0.0;
		bpm = 0.f;
		valid = false;
	}
	void clear() {
		lastEdgeTime = -1.0;
		lastInterval = 0.0;
		bpm = 0.f;
		valid = false;
	}
	void advanceTime(float dt) {
		if (std::isfinite(dt) && dt > 0.f)
			time += (double)dt;
		if (valid && lastInterval > 0.0 && lastEdgeTime >= 0.0) {
			if (time - lastEdgeTime > 2.0 * lastInterval)
				valid = false;
		}
	}
	void onEdge() {
		if (lastEdgeTime >= 0.0) {
			double interval = time - lastEdgeTime;
			if (interval > 0.0) {
				if (lastInterval > 0.0 && interval > 2.0 * lastInterval) {
					// Long gap: discard; next edge re-measures.
					valid = false;
					bpm = 0.f;
					lastInterval = 0.0;
				} else {
					double cand = 60.0 / interval;
					if (cand >= 30.0 && cand <= 300.0) {
						lastInterval = interval;
						bpm = (float)cand;
						valid = true;
					} else {
						valid = false;
						bpm = 0.f;
						lastInterval = 0.0;
					}
				}
			}
		}
		lastEdgeTime = time;
	}
};

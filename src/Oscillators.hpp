#pragma once
#include "WavetableData.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

// Rack-free oscillator bank for Collider Synth (design SS7).
// Float reimplementations following the Ambika firmware structures
// (voicecard/oscillator.cc, oscillator.h, sub_oscillator.h,
// transient_generator.h; GPL-3.0, Mutable Instruments). Where the
// firmware's 8-bit fixed-point tricks have no float equivalent, the
// clone formalisation is documented inline.

static inline float csdClamp01(float v) { return std::isfinite(v) ? (v < 0.f ? 0.f : (v > 1.f ? 1.f : v)) : 0.f; }
static inline float csdSanitize(float v) { return std::isfinite(v) ? v : 0.f; }
static inline float csdWrap(float p) {
	float w = p - std::floor(p);
	return std::isfinite(w) ? w : 0.f;
}

// PolyBLEP correction (standard closed form).
static inline float csdPolyBlep(float t, float dt) {
	if (!(dt > 0.f))
		return 0.f;
	if (t < dt) {
		float x = t / dt;
		return 2.f * x - x * x - 1.f;
	}
	if (t > 1.f - dt) {
		float x = (t - 1.f) / dt;
		return x * x + 2.f * x + 1.f;
	}
	return 0.f;
}

// Firmware FM modulator ratios (lookup_tables.py fm_frequency_ratios).
static const float kCsdFmRatios[25] = {
	0.125f, 0.25f, 0.5f, 0.504575f, 0.707107f, 0.785398f, 1.0f, 1.004614f,
	1.414214f, 1.570796f, 1.75f, 2.0f, 2.009228f, 2.25f, 2.75f, 2.828427f,
	3.0f, 3.141593f, 3.464102f, 4.0f, 4.242641f, 4.712389f, 5.0f, 5.656854f, 8.0f
};
// Firmware CZ secondary-phase reset values (cz_phase_reset LUT, in cycles).
static const float kCsdCzReset[4] = {0.f, 0.5f, 0.25f, 0.5f};

struct CsdOscState {
	float phase = 0.f;
	float phase2 = 0.f;
	float quadPhase[3] = {0.f, 0.f, 0.f};
	uint16_t filtNoiseRng = 1;
	float filtNoiseLp = 0.5f;
	// Vowel resonator states (two-pole bandpass low/band per formant).
	float vowelLow[3] = {0.f, 0.f, 0.f};
	float vowelBand[3] = {0.f, 0.f, 0.f};
	void reset() { *this = CsdOscState(); }
};

// Waveform indexes (design SS7 spoken order):
// 0 None, 1 Saw, 2 Square, 3 Triangle, 4 Sine, 5 CZ Saw,
// 6 CZ Saw LP, 7 CZ Saw PK, 8 CZ Saw BP, 9 CZ Saw HP,
// 10 CZ Pulse LP, 11 CZ Pulse PK, 12 CZ Pulse BP, 13 CZ Pulse HP,
// 14 CZ Triangle LP, 15 Quad Saw Pad, 16 FM, 17 8-Bitland,
// 18 Dirty PWM, 19 Filtered Noise, 20 Vowel,
// 21-36 Wavetable 1-16, 37 Wavequence.
static inline float csdProcessOscillator(CsdOscState& st, int shape, float paramIn,
		float freqHz, float dt, float rangeSemis, bool syncReset) {
	float param = csdClamp01(paramIn);
	float p127 = param * 127.f;
	if (shape == 0)
		return 0.f;
	float inc = std::max(0.f, csdSanitize(freqHz)) * dt;
	if (syncReset)
		st.phase = 0.f;
	float prevPhase = st.phase;
	st.phase = csdWrap(st.phase + inc);
	bool wrapped = st.phase < prevPhase;
	float t = st.phase;
	const float TWO_PI = 6.283185307179586f;
	float out = 0.f;

	switch (shape) {
		case 1: { // Saw (PolyBLEP) + firmware bottom-lift waveshape
			float sig = 2.f * t - 1.f - csdPolyBlep(t, inc);
			float u = sig * 0.5f + 0.5f;
			if (u * 255.f < p127)
				u = std::min(1.f, u + (p127 * 0.5f) / 255.f);
			out = u * 2.f - 1.f;
			break;
		}
		case 2: { // Square: band-limited PWM (firmware hack: param 0 -> plain square)
			float width = (p127 < 0.5f) ? 0.5f : std::min(0.98f, std::max(0.02f, (p127 + 128.f) / 255.f));
			float sig = (t < width) ? 1.f : -1.f;
			sig += csdPolyBlep(t, inc);
			sig -= csdPolyBlep(std::fmod(t - width + 1.f, 1.f), inc);
			float u = sig * 0.5f + 0.5f;
			if (p127 >= 0.5f && u * 255.f < p127)
				u = std::min(1.f, u + (p127 * 0.5f) / 255.f);
			out = u * 2.f - 1.f;
			break;
		}
		case 3: { // Triangle (naive, as firmware tables) + bottom clip
			float sig = 4.f * std::fabs(t - 0.5f) - 1.f;
			float u = sig * 0.5f + 0.5f;
			if (u * 255.f < p127)
				u = p127 / 255.f;
			out = u * 2.f - 1.f;
			break;
		}
		case 4: // Sine
			out = std::sin(t * TWO_PI);
			break;
		case 5: { // CZ Saw: sine read between phase and clipped phase
			float clipped = (t < 0.125f) ? t * 8.f : 1.f;
			float w = std::min(1.f, 2.f * param);
			float readPos = csdWrap(t + (clipped - t) * w);
			out = std::sin(readPos * TWO_PI);
			break;
		}
		case 6: case 7: case 8: case 9:   // CZ Reso Saw LP/PK/BP/HP
		case 10: case 11: case 12: case 13: // CZ Reso Pulse LP/PK/BP/HP
		case 14: { // CZ Reso Triangle LP
			int type = shape - 6; // 0..8 in firmware terms (saw 0-3, pulse 4-7, tri 8)
			if (wrapped)
				st.phase2 = kCsdCzReset[type & 3];
			// Clone detune factor (firmware fixed-point >>2 form is extreme when ported literally).
			st.phase2 = csdWrap(st.phase2 + inc * (1.f + param * 7.f));
			float carrier = std::sin(st.phase2 * TWO_PI);
			float window;
			if (shape <= 9) {
				window = 1.f - t;
			} else if (shape <= 13) {
				window = (t < 0.25f) ? 1.f : (t < 0.5f ? (0.5f - t) * 4.f : 0.f);
			} else {
				window = (t < 0.5f) ? t * 2.f : (1.f - t) * 2.f;
			}
			if (shape >= 10 && shape <= 13 && type == 5) {
				// Firmware CZ Pulse PK: carrier byte >>=1 then +=128 (upper-half remap).
				carrier = carrier * 0.25f + 0.75f;
			}
			if (type & 2) {
				out = carrier * window;
			} else {
				float u = (carrier * 0.5f + 0.5f) * window; // firmware unsigned multiply
				out = u * 2.f - 1.f;
			}
			break;
		}
		case 15: { // Quad Saw Pad: main + 3 detuned saws (firmware spread steps)
			float sum = 2.f * t - 1.f;
			for (int i = 0; i < 3; i++) {
				float f = 1.f + (float)(i + 1) * param * 0.0155f;
				st.quadPhase[i] = csdWrap(st.quadPhase[i] + inc * f);
				sum += 2.f * st.quadPhase[i] - 1.f;
			}
			out = sum * 0.25f;
			break;
		}
		case 16: { // FM: ratio from this oscillator's Range knob (firmware fm_parameter window)
			int idx = (int)std::round(csdSanitize(rangeSemis)) + 12;
			idx = idx < 0 ? 0 : (idx > 24 ? 24 : idx);
			st.phase2 = csdWrap(st.phase2 + inc * kCsdFmRatios[idx]);
			float mod = std::sin(st.phase2 * TWO_PI);
			out = std::sin((t + mod * param * 2.f) * TWO_PI);
			break;
		}
		case 17: { // 8-Bitland (byte-exact structure from firmware)
			int x = (int)std::round(p127);
			int pb = (int)std::floor(t * 256.f) & 255;
			int v = ((pb ^ ((x << 1) & 255)) & (~x & 255)) + (x >> 1);
			if (v > 255)
				v = 255;
			out = v / 127.5f - 1.f;
			break;
		}
		case 18: { // Dirty PWM (naive square, aliased by design)
			float thr = (127.f + p127) / 255.f;
			out = (t < thr) ? -1.f : 1.f;
			break;
		}
		case 19: { // Filtered Noise (clone mapping: param<0.5 low-passed, >=0.5 high-passed)
			uint16_t s = st.filtNoiseRng ? st.filtNoiseRng : 1;
			bool bit = (s & 1) != 0;
			s >>= 1;
			if (bit)
				s ^= 0xB400;
			st.filtNoiseRng = s;
			float noise01 = (float)(s >> 8) / 255.f;
			float coeff;
			if (param < 0.5f)
				coeff = 0.02f + (param / 0.5f) * 0.95f;
			else
				coeff = 0.97f - ((param - 0.5f) / 0.5f) * 0.95f;
			st.filtNoiseLp += (noise01 - st.filtNoiseLp) * coeff;
			if (param < 0.5f)
				out = st.filtNoiseLp * 2.f - 1.f;
			else
				out = (noise01 - st.filtNoiseLp) * 2.f;
			break;
		}
		case 20: { // Vowel (clone formant table; resonators excited by the carrier saw)
			// Classic vowel formants (F1,F2,F3 Hz), 9 rows interpolated by parameter.
			static const float formants[9][3] = {
				{730.f, 1090.f, 2440.f}, {530.f, 1840.f, 2480.f}, {270.f, 2290.f, 3010.f},
				{570.f, 840.f, 2800.f}, {440.f, 1020.f, 2240.f}, {235.f, 2100.f, 2800.f},
				{290.f, 1870.f, 2800.f}, {400.f, 1620.f, 2700.f}, {320.f, 640.f, 2300.f}
			};
			// Firmware amplitude columns (vowel_data bytes 3..5 per row), normalised.
			static const float gains[9][3] = {
				{15.f, 13.f, 1.f}, {13.f, 12.f, 6.f}, {14.f, 12.f, 7.f},
				{13.f, 10.f, 8.f}, {15.f, 12.f, 1.f}, {13.f, 8.f, 0.f},
				{12.f, 3.f, 0.f}, {15.f, 3.f, 0.f}, {7.f, 3.f, 14.f}
			};
			float pos = param * 8.f;
			int r0 = std::min(7, (int)std::floor(pos));
			float frac = pos - (float)r0;
			float excite = 2.f * t - 1.f; // saw excitation window base
			float sum = 0.f;
			float sr = dt > 0.f ? 1.f / dt : 48000.f;
			for (int i = 0; i < 3; i++) {
				float fc = formants[r0][i] * (1.f - frac) + formants[r0 + 1][i] * frac;
				float g = (gains[r0][i] * (1.f - frac) + gains[r0 + 1][i] * frac) / 15.f;
				float f = std::min(0.99f, 2.f * std::sin(3.141592653589793f * std::min(0.45f, fc / sr)));
				float q = 0.12f; // Q ~ 8
				st.vowelLow[i] += f * st.vowelBand[i];
				float high = excite - st.vowelLow[i] - q * st.vowelBand[i];
				st.vowelBand[i] += f * high;
				sum += st.vowelBand[i] * g;
			}
			out = csdSanitize(sum * 3.f);
			break;
		}
		default: { // Wavetables 21-36 and Wavequence 37
			auto readWave = [&](int waveIdx) {
				waveIdx = waveIdx < 0 ? 0 : (waveIdx >= kAmbikaNumWaves ? kAmbikaNumWaves - 1 : waveIdx);
				float pos = t * 128.f;
				int i0 = (int)std::floor(pos);
				float fr = pos - (float)i0;
				const float* w = kAmbikaWaves[waveIdx];
				return w[i0] * (1.f - fr) + w[i0 + 1] * fr;
			};
			if (shape >= 21 && shape <= 36) {
				const int* def = kAmbikaWavetables[shape - 21];
				int steps = def[0] < 1 ? 1 : def[0];
				float ppos = param * (float)steps;
				int i0 = std::min(steps - 1, (int)std::floor(ppos));
				float fr = ppos - (float)i0;
				if (fr < 0.f) fr = 0.f;
				if (fr > 1.f) fr = 1.f;
				int w1 = def[1 + i0];
				int w2 = def[2 + i0];
				out = readWave(w1) * (1.f - fr) + readWave(w2) * fr;
			} else {
				int w = (int)std::round(param * (float)(kAmbikaNumWaves - 1));
				out = readWave(w);
			}
			break;
		}
	}
	return csdClamp01(out * 0.5f + 0.5f) * 2.f - 1.f;
}

// --- Sub-oscillator / transient generator (mixer group) --------------------
// Shapes 0-5: Square/Triangle/Pulse at -1 octave (0-2) and -2 octaves (3-5),
// continuous waves tracking Oscillator 1 pitch.
// Shapes 6-10: Click, Glitch, Blow, Metallic, Pop transients fired on trigger.

struct CsdSubState {
	float phase = 0.f;
	int counter = 0;
	uint8_t rng = 1;
	int decimate = 0;
	float gain = 0.f;
	void reset() { *this = CsdSubState(); }
	void trigger() { counter = 255; }
};

struct CsdSubResult {
	float value = 0.f; // waveform/transient sample -1..1
	float gain = 0.f;  // crossfade weight multiplier (transients: envelope; sub: 1)
	bool isTransient = false;
};

static inline CsdSubResult csdProcessSub(CsdSubState& st, int shape, float osc1FreqHz, float dt, bool triggered) {
	CsdSubResult r;
	float freq = std::max(0.f, csdSanitize(osc1FreqHz)) * dt;
	if (shape < 6) {
		float f = (shape >= 3) ? freq * 0.5f : freq;
		st.phase = csdWrap(st.phase + f);
		int s = shape % 3;
		if (s == 0)
			r.value = (st.phase < 0.5f) ? -1.f : 1.f;
		else if (s == 1)
			r.value = 4.f * std::fabs(st.phase - 0.5f) - 1.f;
		else
			r.value = (st.phase < 0.25f) ? -1.f : 1.f;
		r.gain = 1.f;
		return r;
	}
	r.isTransient = true;
	if (triggered)
		st.trigger();
	if (st.counter <= 0) {
		r.gain = 0.f;
		return r;
	}
	int shapeT = shape - 6;
	if (shapeT > 4)
		shapeT = 4;
	switch (shapeT) {
		case 0: // Click
			st.gain = st.counter / 255.f;
			st.counter--;
			r.value = (st.counter < 32) ? 1.f : -1.f;
			break;
		case 1: // Glitch
			st.gain = st.counter / 255.f;
			st.counter--;
			st.rng = (uint8_t)(st.rng * 73 + st.counter);
			r.value = st.rng / 127.5f - 1.f;
			break;
		case 2: // Blow
			st.decimate += 2;
			if (st.decimate >= 16) {
				st.decimate -= 17;
				st.rng = (uint8_t)(st.rng * 73 + st.counter);
				if (st.decimate == 0) {
					st.counter--;
					st.gain = (st.counter & 0x80) ? (255 - st.counter) / 255.f : st.counter / 255.f;
				}
			}
			r.value = st.rng / 127.5f - 1.f;
			break;
		case 3: // Metallic
			st.counter--;
			st.gain = (st.counter >= 64) ? 1.f : std::min(1.f, st.counter * 4.f / 255.f);
			r.value = ((st.counter * 57) & 255) / 127.5f - 1.f;
			break;
		default: // Pop
			st.counter--;
			st.gain = (st.counter > 0) ? 1.f : 0.f;
			r.value = -1.f;
			break;
	}
	r.gain = csdClamp01(st.gain);
	r.value = csdSanitize(r.value);
	return r;
}

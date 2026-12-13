#pragma once
#include <algorithm>
#include <cmath>

// Rack-free filter models for Collider Synth (design SS9): three
// flavours behind one global Filter Type switch. All are digital
// models of analogue topologies, not circuit clones.
//
// 0: SMR4-style Ladder (four one-pole stages, feedback k=4*res)
// 1: 4P-style OTA (four cascaded one-poles, global feedback, stronger saturation)
// 2: SVF Multimode (Chamberlin state variable; mode LP/BP/HP/Notch)

static inline float csdFilterSanitize(float v) { return std::isfinite(v) ? v : 0.f; }

struct CsdFilter {
	int flavour = 0;
	// Ladder/OTA stage states.
	float stage[4] = {0.f, 0.f, 0.f, 0.f};
	// SVF states.
	float svfLow = 0.f;
	float svfBand = 0.f;
	void reset() { *this = CsdFilter(); }

	float process(float in, float cutoffHz, float resonance, int svfMode, float dt) {
		float x = csdFilterSanitize(in);
		float sr = dt > 0.f ? 1.f / dt : 48000.f;
		float fc = std::min(std::max(csdFilterSanitize(cutoffHz), 1.f), sr * 0.45f);
		float res = std::min(1.f, std::max(0.f, csdFilterSanitize(resonance)));
		if (flavour == 2) {
			float f = std::min(0.99f, 2.f * std::sin(3.141592653589793f * std::min(0.45f, fc / sr)));
			float q = 0.5f * std::pow(40.f, res); // Q 0.5..20 log
			float damp = 1.f / q;
			svfLow += f * svfBand;
			float high = x - svfLow - damp * svfBand;
			svfBand += f * high;
			svfLow = csdFilterSanitize(svfLow);
			svfBand = csdFilterSanitize(svfBand);
			float out;
			switch (svfMode) {
				case 1: out = svfBand; break;
				case 2: out = high; break;
				case 3: out = svfLow + high; break; // Notch
				default: out = svfLow; break;
			}
			return csdFilterSanitize(out);
		}
		// Ladder / OTA: four one-pole stages with global feedback, each
		// pole at fc (as on the analogue prototypes; the cascade -3 dB
		// point therefore sits below fc and the resonance peak sits at fc).
		// Saturation sits on the drive signal (never overwriting
		// integrator state, which would destabilise the poles).
		float g = 1.f - std::exp(-6.283185307179586f * fc / sr);
		if (flavour == 0) {
			// Saturation in the feedback tap bounds self-oscillation
			// without compressing the forward drive.
			float k = 4.f * res;
			float driven = x - k * std::tanh(stage[3]);
			for (int i = 0; i < 4; i++) {
				stage[i] += g * (driven - stage[i]);
				stage[i] = csdFilterSanitize(stage[i]);
				driven = stage[i];
			}
			return csdFilterSanitize(stage[3]);
		}
		// OTA flavour: stronger saturation in the drive and between stages.
		float k = 3.6f * res;
		float driven = std::tanh(2.f * (x - k * stage[3]));
		for (int i = 0; i < 4; i++) {
			stage[i] += g * (driven - stage[i]);
			stage[i] = csdFilterSanitize(stage[i]);
			driven = std::tanh(stage[i] * 2.f) * 0.8f;
		}
		return csdFilterSanitize(stage[3]);
	}
};

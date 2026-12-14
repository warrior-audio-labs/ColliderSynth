#include "plugin.hpp"
#include "AmbikaPresetLoader.hpp"
#include "Filters.hpp"
#include "LfoData.hpp"
#include "Oscillators.hpp"
#include "VoiceEngine.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <osdialog.h>

static inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
static inline float sanitizef(float v) { return std::isfinite(v) ? v : 0.f; }
static inline float clamp01f(float v) { return clampf(sanitizef(v), 0.f, 1.f); }

static const char* kShapeLabels[38] = {
	"None", "Saw", "Square", "Triangle", "Sine",
	"CZ Saw", "CZ Saw LP", "CZ Saw PK", "CZ Saw BP", "CZ Saw HP",
	"CZ Pulse LP", "CZ Pulse PK", "CZ Pulse BP", "CZ Pulse HP", "CZ Triangle LP",
	"Quad Saw Pad", "FM", "8-Bitland", "Dirty PWM", "Filtered Noise", "Vowel",
	"Wavetable 1", "Wavetable 2", "Wavetable 3", "Wavetable 4", "Wavetable 5",
	"Wavetable 6", "Wavetable 7", "Wavetable 8", "Wavetable 9", "Wavetable 10",
	"Wavetable 11", "Wavetable 12", "Wavetable 13", "Wavetable 14", "Wavetable 15",
	"Wavetable 16", "Wavequence"
};
static const char* kSubLabels[11] = {
	"Square -1 octave", "Triangle -1 octave", "Pulse -1 octave",
	"Square -2 octaves", "Triangle -2 octaves", "Pulse -2 octaves",
	"Click", "Glitch", "Blow", "Metallic", "Pop"
};
static const char* kCrossmodLabels[6] = {"Mix", "Sync", "Ring", "XOR", "Fold", "Bits"};
static const char* kFilterTypeLabels[3] = {"SMR4-style Ladder", "4P-style OTA", "SVF Multimode"};
static const char* kFilterModeLabels[4] = {"Low-pass", "Band-pass", "High-pass", "Notch"};
static const char* kGenLabels[7] = {"Envelope 1 (assignable)", "Envelope 2 (filter and assignable)", "Envelope 3 (assignable)", "LFO 1", "LFO 2", "LFO 3", "Voice LFO"};
static const char* kLfoWaveLabels[20] = {
	"Triangle", "Square", "Sample and Hold", "Ramp ascending",
	"Wavetable LFO 1", "Wavetable LFO 2", "Wavetable LFO 3", "Wavetable LFO 4",
	"Wavetable LFO 5", "Wavetable LFO 6", "Wavetable LFO 7", "Wavetable LFO 8",
	"Wavetable LFO 9", "Wavetable LFO 10", "Wavetable LFO 11", "Wavetable LFO 12",
	"Wavetable LFO 13", "Wavetable LFO 14", "Wavetable LFO 15", "Wavetable LFO 16"
};
static const char* kTriggerModeLabels[3] = {"Free", "Envelope resets LFO", "LFO retriggers envelope"};
static const char* kRateModeLabels[2] = {"Free", "Synced"};
static const char* kVoiceModeLabels[3] = {"Poly", "Mono unison", "Duo"};
static const char* kSourceLabels[28] = {
	"Envelope 1 (assignable)", "Envelope 2 (filter and assignable)", "Envelope 3 (assignable)", "LFO 1", "LFO 2", "LFO 3", "Voice LFO",
	"Modifier 1", "Modifier 2", "Modifier 3", "Modifier 4",
	"Velocity", "Aftertouch", "Pitch bend", "Wheel", "Wheel 2", "Expression",
	"Note", "Gate", "Noise", "Random",
	"Constant 256", "Constant 128", "Constant 64", "Constant 32", "Constant 16", "Constant 8", "Constant 4"
};
static const char* kDestLabels[19] = {
	"Oscillator 1 parameter", "Oscillator 2 parameter", "Oscillator 1 pitch",
	"Oscillator 2 pitch", "Oscillators 1+2 coarse pitch", "Oscillators 1+2 fine pitch",
	"Oscillator mix balance", "Crossmod amount", "Noise level", "Sub-oscillator level",
	"Fuzz", "Crush", "Filter cutoff", "Filter resonance",
	"Envelope attack time", "Envelope decay time", "Envelope release time",
	"Voice LFO rate", "VCA"
};
static const char* kModOpLabels[11] = {
	"Off", "Sum", "Product", "Attenuate", "Maximum", "Minimum", "XOR",
	"Greater or equal", "Less or equal", "Quantize", "Lag"
};

struct CsGenStore {
	float attackSec = 0.001f, decaySec = 0.0329f, sustain = 0.f, releaseSec = 0.0329f;
	float rateNorm = 0.189f;
	int waveform = 0;
	int triggerMode = 0;
	int rateMode = 0; // 0 Free, 1 Synced
	int division = 4;
};
struct CsSlotStore {
	int source = 0, destination = 0, amount = 0;
};
struct CsModStore {
	int in1 = 3, in2 = 4, op = 0;
};

struct ColliderSynth : Module {
	enum ParamId {
		OSC1_SHAPE, OSC1_PARAM, OSC1_RANGE, OSC1_DETUNE,
		OSC2_SHAPE, OSC2_PARAM, OSC2_RANGE, OSC2_DETUNE,
		MIX_BALANCE, CROSSMOD_OP, CROSSMOD_AMT, SUB_SHAPE, SUB_LEVEL, NOISE_LEVEL, FUZZ, CRUSH,
		FILTER_TYPE, CUTOFF, RESONANCE, FILTER_MODE, FILT_ENV2_AMT, FILT_LFO2_AMT,
		GEN_SEL, GEN_ATTACK, GEN_DECAY, GEN_SUSTAIN, GEN_RELEASE, GEN_RATE, GEN_WAVEFORM, GEN_TRIGGER, GEN_RATEMODE,
		SLOT_SEL, MOD_SRC, MOD_DST, MOD_AMT,
		MODIFIER_SEL, MOD_IN1, MOD_IN2, MOD_OP,
		VOICE_MODE, LEGATO, GLIDE, SPREAD, OCTAVE, TUNE, VOLUME, MASTER_TUNE, CLOCK_COUNTING,
		PARAMS_LEN
	};
	enum InputId {
		PITCH_IN, GATE_IN, VELOCITY_IN, AFTERTOUCH_IN,
		PITCHBEND_IN, WHEEL_IN, WHEEL2_IN, EXPRESSION_IN, CLOCK_IN,
		INPUTS_LEN
	};
	enum OutputId { VOICE1_OUT, VOICE2_OUT, VOICE3_OUT, VOICE4_OUT, VOICE5_OUT, VOICE6_OUT, MAIN_OUT, OUTPUTS_LEN };
	enum LightId { LIGHTS_LEN };

	CsGenStore gens[7];
	CsSlotStore slots[14];
	CsModStore modifiers[4];
	int lastGenSel = -1;
	int lastSlotSel = -1;
	int lastModifierSel = -1;
	bool prevClockHigh = false;
	CsdBpmTracker tracker;
	CsdLfo partLfo[3];
	float noiseShValue = 0.f;
	float noiseShTimer = 0.f;
	uint32_t moduleRng = 2244668899u;

	struct CsVoice {
		CsdOscState osc1, osc2;
		CsdSubState sub;
		CsdFilter filter;
		CsdEnvelope env[3];
		CsdLfo voiceLfo;
		int channel = -1;
		bool gateHeld = false;
		bool releasing = false;
		float noteSemis = 60.f;
		float curSemis = 60.f;
		float velocity = 1.f;
		float aftertouch = 0.f;
		float randomValue = 0.f;
		uint64_t trigSeq = 0, relSeq = 0;
		float lagState[4] = {0.f, 0.f, 0.f, 0.f};
		float vlfoMulNext = 1.f;
		float crushHeld = 0.f;
		int crushCounter = 0;
		uint8_t noiseByte = 1;
		bool triggered = false;
		void reset() { *this = CsVoice(); }
	};
	CsVoice voices[6];
	int channelVoice[16];
	bool prevGate[16];
	uint64_t seqCounter = 0;
	int lastAlloc = -1;
	int monoStack[16];
	int monoCount = 0;
	struct DuoNote {
		int channel = -1;
		int pair = 0;
		float semis = 60.f;
		float velocity = 1.f;
	};
	DuoNote duoNotes[3];
	int duoCount = 0;
	int duoNextPair = 0;
	float monoTargetSemis = 60.f;
	bool monoHasNote = false;

	ColliderSynth() {
		for (int i = 0; i < 16; i++) {
			channelVoice[i] = -1;
			prevGate[i] = false;
		}
		resetStores();
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		configParam<ShapeQuantity>(OSC1_SHAPE, 0.f, 37.f, 1.f, "Oscillator 1 shape");
		configParam(OSC1_PARAM, 0.f, 1.f, 0.f, "Oscillator 1 parameter");
		configParam(OSC1_RANGE, -36.f, 36.f, 0.f, "Oscillator 1 range", " semitones");
		configParam(OSC1_DETUNE, -50.f, 50.f, 0.f, "Oscillator 1 detune", " cents");
		configParam<ShapeQuantity>(OSC2_SHAPE, 0.f, 37.f, 2.f, "Oscillator 2 shape");
		configParam(OSC2_PARAM, 0.f, 1.f, 0.25197f, "Oscillator 2 parameter");
		configParam(OSC2_RANGE, -36.f, 36.f, -12.f, "Oscillator 2 range", " semitones");
		configParam(OSC2_DETUNE, -50.f, 50.f, 9.375f, "Oscillator 2 detune", " cents");
		configParam(MIX_BALANCE, -1.f, 1.f, -0.50f, "Oscillator mix balance");
		configParam<CrossmodQuantity>(CROSSMOD_OP, 0.f, 5.f, 0.f, "Crossmod operator");
		configParam(CROSSMOD_AMT, 0.f, 1.f, 0.243f, "Crossmod amount", "%", 0.f, 100.f);
		configParam<SubShapeQuantity>(SUB_SHAPE, 0.f, 10.f, 0.f, "Sub-oscillator shape");
		configParam(SUB_LEVEL, 0.f, 1.f, 0.f, "Sub-oscillator level", "%", 0.f, 100.f);
		configParam(NOISE_LEVEL, 0.f, 1.f, 0.f, "Noise level", "%", 0.f, 100.f);
		configParam(FUZZ, 0.f, 1.f, 0.f, "Fuzz", "%", 0.f, 100.f);
		configParam(CRUSH, 0.f, 1.f, 0.f, "Crush", "%", 0.f, 100.f);
		configParam<FilterTypeQuantity>(FILTER_TYPE, 0.f, 2.f, 0.f, "Filter type");
		configParam<CutoffQuantity>(CUTOFF, 0.f, 1.f, 0.7559f, "Filter cutoff");
		configParam(RESONANCE, 0.f, 1.f, 0.f, "Filter resonance", "%", 0.f, 100.f);
		configParam<FilterModeQuantity>(FILTER_MODE, 0.f, 3.f, 0.f, "Filter mode");
		configParam(FILT_ENV2_AMT, -1.f, 1.f, 0.381f, "Filter envelope 2 amount");
		configParam(FILT_LFO2_AMT, -1.f, 1.f, 0.f, "Filter LFO 2 amount");
		configParam<GenSelQuantity>(GEN_SEL, 0.f, 6.f, 0.f, "Generator selector");
		configParam<EnvTimeQuantity>(GEN_ATTACK, 0.f, 1.f, 0.f, "Generator attack time");
		configParam<EnvTimeQuantity>(GEN_DECAY, 0.f, 1.f, 0.3148f, "Generator decay time");
		configParam<SustainQuantity>(GEN_SUSTAIN, 0.f, 1.f, 0.1575f, "Generator sustain level", "%", 0.f, 100.f);
		configParam<EnvTimeQuantity>(GEN_RELEASE, 0.f, 1.f, 0.4722f, "Generator release time");
		configParam<RateQuantity>(GEN_RATE, 0.f, 1.f, 0.189f, "Generator rate");
		configParam<LfoWaveQuantity>(GEN_WAVEFORM, 0.f, 19.f, 0.f, "Generator waveform");
		configParam<TriggerModeQuantity>(GEN_TRIGGER, 0.f, 2.f, 0.f, "Generator trigger mode");
		configParam<RateModeQuantity>(GEN_RATEMODE, 0.f, 1.f, 0.f, "Generator rate mode");
		configParam<SlotSelQuantity>(SLOT_SEL, 0.f, 13.f, 0.f, "Modulation slot selector");
		configParam<SourceQuantity>(MOD_SRC, 0.f, 27.f, 0.f, "Modulation source");
		configParam<DestQuantity>(MOD_DST, 0.f, 18.f, 0.f, "Modulation destination");
		configParam(MOD_AMT, -1.f, 1.f, 0.f, "Modulation amount");
		configParam<ModifierSelQuantity>(MODIFIER_SEL, 0.f, 3.f, 0.f, "Modifier selector");
		configParam<SourceQuantity>(MOD_IN1, 0.f, 27.f, 3.f, "Modifier input 1 source");
		configParam<SourceQuantity>(MOD_IN2, 0.f, 27.f, 4.f, "Modifier input 2 source");
		configParam<ModOpQuantity>(MOD_OP, 0.f, 10.f, 0.f, "Modifier operation");
		configParam<VoiceModeQuantity>(VOICE_MODE, 0.f, 2.f, 0.f, "Voice mode");
		configSwitch(LEGATO, 0.f, 1.f, 0.f, "Legato", {"Off", "On"});
		configParam<GlideQuantity>(GLIDE, 0.f, 1.f, 0.f, "Glide");
		configParam(SPREAD, 0.f, 50.f, 0.f, "Spread", " cents");
		configParam<OctaveQuantity>(OCTAVE, -5.f, 5.f, 0.f, "Octave");
		configParam(TUNE, -100.f, 100.f, 0.f, "Voice tune", " cents");
		configParam(VOLUME, 0.f, 1.f, 0.9449f, "Master volume", "%", 0.f, 100.f);
		configParam(MASTER_TUNE, -100.f, 100.f, 0.f, "Master tune", " cents");
		configSwitch(CLOCK_COUNTING, 0.f, 1.f, 0.f, "Clock counting", {"Pulse counting", "BPM counting"});

		const int snapIds[] = {OSC1_SHAPE, OSC2_SHAPE, CROSSMOD_OP, SUB_SHAPE, FILTER_TYPE, FILTER_MODE,
			GEN_SEL, GEN_WAVEFORM, GEN_TRIGGER, GEN_RATEMODE, SLOT_SEL, MOD_SRC, MOD_DST,
			MODIFIER_SEL, MOD_IN1, MOD_IN2, MOD_OP, VOICE_MODE, OCTAVE};
		for (int id : snapIds)
			getParamQuantity(id)->snapEnabled = true;
		const int noRandom[] = {OSC1_SHAPE, OSC2_SHAPE, CROSSMOD_OP, SUB_SHAPE, FILTER_TYPE, FILTER_MODE,
			GEN_SEL, GEN_WAVEFORM, GEN_TRIGGER, GEN_RATEMODE, SLOT_SEL, MOD_SRC, MOD_DST,
			MODIFIER_SEL, MOD_IN1, MOD_IN2, MOD_OP, VOICE_MODE, LEGATO, OCTAVE, CLOCK_COUNTING};
		for (int id : noRandom)
			paramQuantities[id]->randomizeEnabled = false;

		configInput(PITCH_IN, "Pitch CV input, 1 volt per octave, polyphonic");
		configInput(GATE_IN, "Gate input, polyphonic");
		configInput(VELOCITY_IN, "Velocity CV input, polyphonic");
		configInput(AFTERTOUCH_IN, "Aftertouch CV input, polyphonic");
		configInput(PITCHBEND_IN, "Pitch bend CV input");
		configInput(WHEEL_IN, "Wheel CV input");
		configInput(WHEEL2_IN, "Wheel 2 CV input");
		configInput(EXPRESSION_IN, "Expression CV input");
		configInput(CLOCK_IN, "Clock input");
		for (int i = 0; i < 6; i++)
			configOutput(VOICE1_OUT + i, string::f("Voice %d output", i + 1));
		configOutput(MAIN_OUT, "Main output");
	}

	void resetStores() {
		// Envelopes (firmware init patch, design SS8 translations).
		gens[0] = CsGenStore();
		gens[0].sustain = 20.f / 127.f;
		gens[0].releaseSec = 0.1887f;
		gens[1] = CsGenStore();
		gens[1].sustain = 0.f;
		gens[1].releaseSec = 0.0329f;
		gens[1].rateNorm = 32.f / 127.f;
		gens[2] = CsGenStore();
		gens[2].sustain = 100.f / 127.f;
		gens[2].releaseSec = 0.0329f;
		gens[2].rateNorm = 48.f / 127.f;
		for (int i = 3; i < 7; i++)
			gens[i] = CsGenStore();
		gens[3].rateNorm = 24.f / 127.f;
		gens[6].rateNorm = 72.f / 127.f;
		// Modulation slots (firmware init patch with SS11 slot 9/10 resolution).
		for (int i = 0; i < 14; i++)
			slots[i] = CsSlotStore();
		slots[0].source = 0; slots[0].destination = 0; slots[0].amount = 0;
		slots[1].source = 0; slots[1].destination = 1; slots[1].amount = 0;
		slots[2].source = 3; slots[2].destination = 2; slots[2].amount = 0;
		slots[3].source = 3; slots[3].destination = 3; slots[3].amount = 0;
		slots[4].source = 4; slots[4].destination = 0; slots[4].amount = 0;
		slots[5].source = 4; slots[5].destination = 1; slots[5].amount = 0;
		slots[6].source = 5; slots[6].destination = 6; slots[6].amount = 0;
		slots[7].source = 6; slots[7].destination = 12; slots[7].amount = 0;
		slots[8].source = 17; slots[8].destination = 12; slots[8].amount = 63; // Note -> Filter Cutoff (keyboard tracking)
		slots[9].source = 18; slots[9].destination = 18; slots[9].amount = 0;  // Gate -> VCA
		slots[10].source = 2; slots[10].destination = 18; slots[10].amount = 63;
		slots[11].source = 11; slots[11].destination = 18; slots[11].amount = 16;
		slots[12].source = 13; slots[12].destination = 4; slots[12].amount = 5;
		slots[13].source = 6; slots[13].destination = 4; slots[13].amount = 16;
		modifiers[0].in1 = 3; modifiers[0].in2 = 4; modifiers[0].op = 0;
		modifiers[1].in1 = 4; modifiers[1].in2 = 5; modifiers[1].op = 0;
		modifiers[2].in1 = 5; modifiers[2].in2 = 22; modifiers[2].op = 0;
		modifiers[3].in1 = 22; modifiers[3].in2 = 23; modifiers[3].op = 0;
	}

	float pv(int id, float lo, float hi) { return clampf(sanitizef(params[id].getValue()), lo, hi); }
	int pi(int id, int lo, int hi) { return clamp((int)std::round(sanitizef(params[id].getValue())), lo, hi); }
	bool switchOn(int id) { return sanitizef(params[id].getValue()) > 0.5f; }
	float envNormToSec(float v) { return 0.001f * std::pow(66000.f, clamp01f(v)); }
	float envSecToNorm(float s) {
		return clamp01f(std::log(std::max(s, 0.001f) / 0.001f) / std::log(66000.f));
	}
	float rateNormToHz(float v) { return 0.0625f * std::pow(1600.f, clamp01f(v)); }
	float moduleRandom01() {
		moduleRng = moduleRng * 1664525u + 1013904223u;
		return (float)(moduleRng >> 9) / (float)(1 << 23);
	}
	int selectedGen() { return pi(GEN_SEL, 0, 6); }

	struct ShapeQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			return kShapeLabels[clamp((int)std::round(sanitizef(getValue())), 0, 37)];
		}
	};
	struct SubShapeQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			return kSubLabels[clamp((int)std::round(sanitizef(getValue())), 0, 10)];
		}
	};
	struct CrossmodQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			return kCrossmodLabels[clamp((int)std::round(sanitizef(getValue())), 0, 5)];
		}
	};
	struct FilterTypeQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			return kFilterTypeLabels[clamp((int)std::round(sanitizef(getValue())), 0, 2)];
		}
	};
	struct FilterModeQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			return kFilterModeLabels[clamp((int)std::round(sanitizef(getValue())), 0, 3)];
		}
	};
	struct GenSelQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			return kGenLabels[clamp((int)std::round(sanitizef(getValue())), 0, 6)];
		}
	};
	struct CutoffQuantity : ParamQuantity {
		float hz() { return 10.f * std::pow(2000.f, clamp01f(getValue())); }
		std::string getDisplayValueString() override {
			float h = hz();
			if (h < 1000.f)
				return string::f("%.0f Hz", (double)h);
			return string::f("%.3g kHz", (double)(h / 1000.f));
		}
		float getDisplayValue() override { return hz(); }
		void setDisplayValue(float hIn) override {
			float h = clampf(sanitizef(hIn), 10.f, 20000.f);
			setValue(clampf(std::log(h / 10.f) / std::log(2000.f), 0.f, 1.f));
		}
	};
	struct GlideQuantity : ParamQuantity {
		float seconds() { float v = clamp01f(getValue()); return 2.f * v * v; }
		std::string getDisplayValueString() override {
			float s = seconds();
			if (s < 0.005f)
				return "Off";
			return string::f("%.3g s", (double)s);
		}
		float getDisplayValue() override { return seconds(); }
		void setDisplayValue(float sec) override {
			setValue(clampf(std::sqrt(std::max(0.f, sanitizef(sec)) / 2.f), 0.f, 1.f));
		}
	};
	struct OctaveQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			int v = clamp((int)std::round(sanitizef(getValue())), -5, 5);
			return string::f("%+d octaves", v);
		}
	};
	struct EnvTimeQuantity : ParamQuantity {
		bool applies() {
			auto* m = dynamic_cast<ColliderSynth*>(module);
			return !m || m->selectedGen() < 3;
		}
		float seconds() { return 0.001f * std::pow(66000.f, clamp01f(getValue())); }
		std::string getDisplayValueString() override {
			if (!applies())
				return "Not applicable";
			float s = seconds();
			if (s < 1.f)
				return string::f("%.0f ms", (double)(s * 1000.f));
			return string::f("%.3g s", (double)s);
		}
		float getDisplayValue() override { return seconds(); }
		void setDisplayValue(float sec) override {
			float s = clampf(sanitizef(sec), 0.001f, 66.f);
			setValue(clampf(std::log(s / 0.001f) / std::log(66000.f), 0.f, 1.f));
		}
	};
	struct SustainQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			auto* m = dynamic_cast<ColliderSynth*>(module);
			if (m && m->selectedGen() >= 3)
				return "Not applicable";
			return ParamQuantity::getDisplayValueString();
		}
	};
	struct LfoWaveQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			auto* m = dynamic_cast<ColliderSynth*>(module);
			if (m && m->selectedGen() < 3)
				return "Not applicable";
			return kLfoWaveLabels[clamp((int)std::round(sanitizef(getValue())), 0, 19)];
		}
	};
	struct TriggerModeQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			auto* m = dynamic_cast<ColliderSynth*>(module);
			int g = m ? m->selectedGen() : 0;
			if (m && (g < 3 || g == 6))
				return "Not applicable";
			return kTriggerModeLabels[clamp((int)std::round(sanitizef(getValue())), 0, 2)];
		}
	};
	struct RateModeQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			auto* m = dynamic_cast<ColliderSynth*>(module);
			int g = m ? m->selectedGen() : 0;
			if (m && (g < 3 || g == 6))
				return "Not applicable";
			return kRateModeLabels[clamp((int)std::round(sanitizef(getValue())), 0, 1)];
		}
	};
	struct RateQuantity : ParamQuantity {
		bool applies() {
			auto* m = dynamic_cast<ColliderSynth*>(module);
			return !m || m->selectedGen() >= 3;
		}
		bool synced() {
			auto* m = dynamic_cast<ColliderSynth*>(module);
			if (!m)
				return false;
			int g = m->selectedGen();
			return g >= 3 && g <= 5 && m->gens[g].rateMode == 1;
		}
		int divisionIdx() {
			float v = clamp01f(getValue());
			return clamp((int)std::round(v * 14.f), 0, 14);
		}
		float hz() { return 0.0625f * std::pow(1600.f, clamp01f(getValue())); }
		std::string getDisplayValueString() override {
			if (!applies())
				return "Not applicable";
			if (synced())
				return kCsdDivisionNames[divisionIdx()];
			float h = hz();
			if (h < 10.f)
				return string::f("%.3g Hz", (double)h);
			return string::f("%.3g Hz", (double)h);
		}
		float getDisplayValue() override {
			if (synced())
				return kCsdDivisionBeats[divisionIdx()];
			return hz();
		}
		void setDisplayValue(float v) override {
			if (synced()) {
				float best = 1e30f;
				int bestIdx = 4;
				for (int i = 0; i < 15; i++) {
					float d = std::fabs(kCsdDivisionBeats[i] - sanitizef(v));
					if (d < best) { best = d; bestIdx = i; }
				}
				setValue((float)bestIdx / 14.f);
			} else {
				float h = clampf(sanitizef(v), 0.0625f, 100.f);
				setValue(clampf(std::log(h / 0.0625f) / std::log(1600.f), 0.f, 1.f));
			}
		}
	};
	struct SlotSelQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			auto* m = dynamic_cast<ColliderSynth*>(module);
			int s = clamp((int)std::round(sanitizef(getValue())), 0, 13);
			if (!m)
				return string::f("Slot %d", s + 1);
			const CsSlotStore& sl = m->slots[s];
			int pct = (int)std::round(sl.amount == 0 ? 0.f : (float)sl.amount / 63.f * 100.f);
			if (s == 13)
				return string::f("Slot %d: %s to %s, amount %+d%% (scaled by Wheel)",
					s + 1, kSourceLabels[clamp(sl.source, 0, 27)], kDestLabels[clamp(sl.destination, 0, 18)], pct);
			return string::f("Slot %d: %s to %s, amount %+d%%",
				s + 1, kSourceLabels[clamp(sl.source, 0, 27)], kDestLabels[clamp(sl.destination, 0, 18)], pct);
		}
	};
	struct SourceQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			return kSourceLabels[clamp((int)std::round(sanitizef(getValue())), 0, 27)];
		}
	};
	struct DestQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			return kDestLabels[clamp((int)std::round(sanitizef(getValue())), 0, 18)];
		}
	};
	struct ModOpQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			return kModOpLabels[clamp((int)std::round(sanitizef(getValue())), 0, 10)];
		}
	};
	struct ModifierSelQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			int v = clamp((int)std::round(sanitizef(getValue())), 0, 3);
			return string::f("Modifier %d", v + 1);
		}
	};
	struct VoiceModeQuantity : ParamQuantity {
		std::string getDisplayValueString() override {
			return kVoiceModeLabels[clamp((int)std::round(sanitizef(getValue())), 0, 2)];
		}
	};

	void onReset(const Module::ResetEvent& e) override {
		Module::onReset(e);
		resetStores();
		lastGenSel = -1;
		lastSlotSel = -1;
		lastModifierSel = -1;
		tracker.reset();
		prevClockHigh = false;
		for (int i = 0; i < 3; i++)
			partLfo[i].reset();
		for (int i = 0; i < 6; i++)
			voices[i].reset();
		for (int i = 0; i < 16; i++) {
			channelVoice[i] = -1;
			prevGate[i] = false;
		}
		monoCount = 0;
		monoHasNote = false;
		duoCount = 0;
		duoNextPair = 0;
		seqCounter = 0;
		lastAlloc = -1;
	}

	// Focused-editor sync (generator / slot / modifier), suite pattern.
	void syncEditors() {
		int gen = selectedGen();
		if (gen != lastGenSel) {
			const CsGenStore& g = gens[gen];
			params[GEN_ATTACK].setValue(envSecToNorm(g.attackSec));
			params[GEN_DECAY].setValue(envSecToNorm(g.decaySec));
			params[GEN_SUSTAIN].setValue(clamp01f(g.sustain));
			params[GEN_RELEASE].setValue(envSecToNorm(g.releaseSec));
			params[GEN_RATE].setValue(clamp01f(g.rateNorm));
			params[GEN_WAVEFORM].setValue((float)g.waveform);
			params[GEN_TRIGGER].setValue((float)g.triggerMode);
			params[GEN_RATEMODE].setValue((float)g.rateMode);
			lastGenSel = gen;
		}
		{
			CsGenStore& g = gens[gen];
			g.attackSec = envNormToSec(params[GEN_ATTACK].getValue());
			g.decaySec = envNormToSec(params[GEN_DECAY].getValue());
			g.sustain = clamp01f(params[GEN_SUSTAIN].getValue());
			g.releaseSec = envNormToSec(params[GEN_RELEASE].getValue());
			float rn = clamp01f(params[GEN_RATE].getValue());
			g.rateMode = pi(GEN_RATEMODE, 0, 1);
			if (g.rateMode == 1 && gen >= 3 && gen <= 5) {
				int div = clamp((int)std::round(rn * 14.f), 0, 14);
				g.division = div;
				rn = (float)div / 14.f;
			}
			g.rateNorm = rn;
			g.waveform = pi(GEN_WAVEFORM, 0, 19);
			g.triggerMode = pi(GEN_TRIGGER, 0, 2);
		}
		int slot = pi(SLOT_SEL, 0, 13);
		if (slot != lastSlotSel) {
			params[MOD_SRC].setValue((float)slots[slot].source);
			params[MOD_DST].setValue((float)slots[slot].destination);
			params[MOD_AMT].setValue(clampf((float)slots[slot].amount / 63.f, -1.f, 1.f));
			lastSlotSel = slot;
		}
		{
			CsSlotStore& sl = slots[slot];
			sl.source = pi(MOD_SRC, 0, 27);
			sl.destination = pi(MOD_DST, 0, 18);
			sl.amount = clamp((int)std::round(clampf(sanitizef(params[MOD_AMT].getValue()), -1.f, 1.f) * 63.f), -64, 63);
		}
		int modSel = pi(MODIFIER_SEL, 0, 3);
		if (modSel != lastModifierSel) {
			params[MOD_IN1].setValue((float)modifiers[modSel].in1);
			params[MOD_IN2].setValue((float)modifiers[modSel].in2);
			params[MOD_OP].setValue((float)modifiers[modSel].op);
			lastModifierSel = modSel;
		}
		{
			CsModStore& md = modifiers[modSel];
			md.in1 = pi(MOD_IN1, 0, 27);
			md.in2 = pi(MOD_IN2, 0, 27);
			md.op = pi(MOD_OP, 0, 10);
		}
	}

	float lfoWavetableValue(int shape, float phase) {
		if (shape < 4 || shape > 19)
			return 0.f;
		const float* tab = kAmbikaLfoWaves[shape - 4];
		float pos = phase * 256.f;
		int i0 = (int)std::floor(pos);
		float fr = pos - (float)i0;
		i0 = ((i0 % 256) + 256) % 256;
		int i1 = (i0 + 1) % 256;
		return tab[i0] * (1.f - fr) + tab[i1] * fr;
	}

	float noteSemisForChannel(int ch) {
		// Note number = round(volts*12)+60, 0 V = C4 (design SS6).
		float semis = std::round(sanitizef(inputs[PITCH_IN].getVoltage(ch)) * 12.f) + 60.f;
		semis += (float)pi(OCTAVE, -5, 5) * 12.f;
		semis += pv(TUNE, -100.f, 100.f) / 100.f;
		return semis;
	}
	float velocityForChannel(int ch) {
		if (!inputs[VELOCITY_IN].isConnected())
			return 1.f;
		return clamp01f(sanitizef(inputs[VELOCITY_IN].getVoltage(ch)) / 10.f);
	}

	void triggerVoiceEnvelopes(int v, bool withTransientRandom) {
		CsVoice& vc = voices[v];
		for (int i = 0; i < 3; i++)
			vc.env[i].triggerAttack();
		vc.triggered = true;
		if (withTransientRandom)
			vc.randomValue = moduleRandom01() * 2.f - 1.f;
	}
	void releaseVoiceEnvelopes(int v) {
		for (int i = 0; i < 3; i++)
			voices[v].env[i].triggerRelease();
		voices[v].gateHeld = false;
		voices[v].releasing = true;
		voices[v].relSeq = ++seqCounter;
	}

	void processAllocations(float dt) {
		(void)dt;
		int mode = pi(VOICE_MODE, 0, 2); // 0 Poly, 1 Mono, 2 Duo
		int channels = inputs[PITCH_IN].getChannels();
		if (channels < 1)
			channels = 1;
		if (channels > 16)
			channels = 16;
		bool anyTrigger = false;
		bool anyRelease = false;

		if (mode == 0) { // Poly
			for (int ch = 0; ch < 16; ch++) {
				bool high = ch < channels && sanitizef(inputs[GATE_IN].getVoltage(ch)) > 0.5f;
				bool prev = prevGate[ch];
				if (high && !prev) {
					anyTrigger = true;
					int v = -1;
					for (int k = 1; k <= 6; k++) {
						int cand = (lastAlloc + k) % 6;
						if (cand < 0)
							cand += 6;
						if (voices[cand].channel < 0) { v = cand; break; }
					}
					if (v < 0) {
						// Steal longest-releasing, else oldest triggered.
						uint64_t bestRel = UINT64_MAX;
						uint64_t bestTrig = UINT64_MAX;
						for (int i = 0; i < 6; i++) {
							if (voices[i].releasing) {
								if (voices[i].relSeq < bestRel) { bestRel = voices[i].relSeq; v = i; }
							}
						}
						if (v < 0) {
							for (int i = 0; i < 6; i++)
								if (voices[i].trigSeq < bestTrig) { bestTrig = voices[i].trigSeq; v = i; }
						}
						if (v >= 0 && voices[v].channel >= 0)
							channelVoice[voices[v].channel] = -1;
					}
					if (v >= 0) {
						lastAlloc = v;
						CsVoice& vc = voices[v];
						vc.channel = ch;
						vc.gateHeld = true;
						vc.releasing = false;
						vc.noteSemis = noteSemisForChannel(ch);
						vc.curSemis = vc.noteSemis;
						vc.velocity = velocityForChannel(ch);
						vc.trigSeq = ++seqCounter;
						channelVoice[ch] = v;
						triggerVoiceEnvelopes(v, true);
					}
				} else if (!high && prev) {
					anyRelease = true;
					int v = channelVoice[ch];
					if (v >= 0) {
						releaseVoiceEnvelopes(v);
						voices[v].channel = -1;
						channelVoice[ch] = -1;
					}
				}
				prevGate[ch] = high;
			}
		} else if (mode == 1) { // Mono unison
			bool stackChanged = false;
			bool overlap = false;
			for (int ch = 0; ch < channels; ch++) {
				bool high = sanitizef(inputs[GATE_IN].getVoltage(ch)) > 0.5f;
				bool prev = prevGate[ch];
				if (high && !prev) {
					overlap = monoCount > 0;
					if (monoCount < 16)
						monoStack[monoCount++] = ch;
					stackChanged = true;
				} else if (!high && prev) {
					overlap = monoCount > 1;
					for (int i = 0; i < monoCount; i++) {
						if (monoStack[i] == ch) {
							for (int j = i + 1; j < monoCount; j++)
								monoStack[j - 1] = monoStack[j];
							monoCount--;
							break;
						}
					}
					stackChanged = true;
				}
				prevGate[ch] = high;
			}
			if (stackChanged) {
				bool legato = switchOn(LEGATO);
				if (monoCount > 0) {
					int top = monoStack[monoCount - 1];
					float semis = noteSemisForChannel(top);
					float vel = velocityForChannel(top);
					bool glideapplies = !(legato && !overlap);
					monoTargetSemis = semis;
					monoHasNote = true;
					anyTrigger = true;
					for (int v = 0; v < 6; v++) {
						CsVoice& vc = voices[v];
						vc.channel = top;
						vc.gateHeld = true;
						vc.releasing = false;
						vc.noteSemis = semis;
						if (!glideapplies)
							vc.curSemis = semis;
						vc.velocity = vel;
						bool retrigger = !(legato && overlap);
						if (retrigger) {
							vc.trigSeq = ++seqCounter;
							triggerVoiceEnvelopes(v, true);
						}
					}
				} else if (monoHasNote) {
					monoHasNote = false;
					anyRelease = true;
					for (int v = 0; v < 6; v++) {
						releaseVoiceEnvelopes(v);
						voices[v].channel = -1;
					}
				}
			}
		} else { // Duo
			for (int ch = 0; ch < channels; ch++) {
				bool high = sanitizef(inputs[GATE_IN].getVoltage(ch)) > 0.5f;
				bool prev = prevGate[ch];
				if (high && !prev) {
					anyTrigger = true;
					if (duoCount >= 3) {
						for (int v = duoNotes[0].pair * 2; v < duoNotes[0].pair * 2 + 2; v++) {
							releaseVoiceEnvelopes(v);
							voices[v].channel = -1;
						}
						duoNotes[0] = duoNotes[1];
						duoNotes[1] = duoNotes[2];
						duoCount = 2;
					}
					int pair = duoNextPair++ % 3;
					DuoNote& dn = duoNotes[duoCount++];
					dn.channel = ch;
					dn.pair = pair;
					dn.semis = noteSemisForChannel(ch);
					dn.velocity = velocityForChannel(ch);
					for (int v = pair * 2; v < pair * 2 + 2; v++) {
						CsVoice& vc = voices[v];
						vc.channel = ch;
						vc.gateHeld = true;
						vc.releasing = false;
						vc.noteSemis = dn.semis;
						vc.curSemis = dn.semis;
						vc.velocity = dn.velocity;
						vc.trigSeq = ++seqCounter;
						triggerVoiceEnvelopes(v, true);
					}
				} else if (!high && prev) {
					anyRelease = true;
					for (int i = 0; i < duoCount; i++) {
						if (duoNotes[i].channel == ch) {
							for (int v = duoNotes[i].pair * 2; v < duoNotes[i].pair * 2 + 2; v++) {
								releaseVoiceEnvelopes(v);
								voices[v].channel = -1;
							}
							for (int j = i + 1; j < duoCount; j++)
								duoNotes[j - 1] = duoNotes[j];
							duoCount--;
							break;
						}
					}
				}
				prevGate[ch] = high;
			}
		}
		(void)anyRelease;

		// Part-LFO Env->LFO resets on any new note trigger.
		if (anyTrigger) {
			for (int i = 0; i < 3; i++)
				if (gens[i + 3].triggerMode == 1)
					partLfo[i].setPhase(0.f);
		}
	}

	void processPartLfoRetriggersToEnvelopes() {
		for (int i = 0; i < 3; i++) {
			if (gens[i + 3].triggerMode == 2 && partLfo[i].looped()) {
				for (int v = 0; v < 6; v++) {
					CsVoice& vc = voices[v];
					if ((vc.gateHeld || vc.releasing) && !vc.env[i].isDead())
						vc.env[i].triggerAttack();
				}
			}
		}
	}

	void process(const ProcessArgs& args) override {
		float dt = sanitizef(args.sampleTime);
		if (!(dt > 0.f))
			dt = 1.f / 48000.f;
		syncEditors();

		// Clock + tracker.
		tracker.advanceTime(dt);
		bool clockHigh = sanitizef(inputs[CLOCK_IN].getVoltage()) > 0.5f;
		bool clockEdge = clockHigh && !prevClockHigh;
		prevClockHigh = clockHigh;
		if (!inputs[CLOCK_IN].isConnected())
			tracker.clear();
		else if (clockEdge)
			tracker.onEdge();
		bool bpmCounting = pi(CLOCK_COUNTING, 0, 1) == 1;

		// Noise source (sample-and-held at 1 kHz, global).
		noiseShTimer += dt;
		if (noiseShTimer >= 0.001f) {
			noiseShTimer = 0.f;
			noiseShValue = moduleRandom01() * 2.f - 1.f;
		}

		// Part LFOs advance.
		float partLfoValue[3] = {0.f, 0.f, 0.f};
		for (int i = 0; i < 3; i++) {
			const CsGenStore& g = gens[i + 3];
			float adv = 0.f;
			if (g.rateMode == 1) {
				float beats = kCsdDivisionBeats[clamp(g.division, 0, 14)];
				if (!bpmCounting) {
					if (clockEdge)
						adv = 1.f / beats;
				} else if (tracker.valid) {
					adv = (tracker.bpm / 60.f / beats) * dt;
				}
			} else {
				adv = rateNormToHz(g.rateNorm) * dt;
			}
			partLfoValue[i] = partLfo[i].process(g.waveform, adv,
				[&](float p) { return lfoWavetableValue(g.waveform, p); });
		}
		processPartLfoRetriggersToEnvelopes();

		for (int v = 0; v < 6; v++)
			voices[v].triggered = false;
		processAllocations(dt);

		// Global patch snapshot.
		int osc1Shape = pi(OSC1_SHAPE, 0, 37);
		int osc2Shape = pi(OSC2_SHAPE, 0, 37);
		float osc1Param = pv(OSC1_PARAM, 0.f, 1.f);
		float osc2Param = pv(OSC2_PARAM, 0.f, 1.f);
		float osc1Range = pv(OSC1_RANGE, -36.f, 36.f);
		float osc2Range = pv(OSC2_RANGE, -36.f, 36.f);
		float detune1 = pv(OSC1_DETUNE, -50.f, 50.f) / 100.f;
		float detune2 = pv(OSC2_DETUNE, -50.f, 50.f) / 100.f;
		float mixBalance = pv(MIX_BALANCE, -1.f, 1.f);
		int crossmodOp = pi(CROSSMOD_OP, 0, 5);
		float crossmodAmtBase = pv(CROSSMOD_AMT, 0.f, 1.f);
		int subShape = pi(SUB_SHAPE, 0, 10);
		float subLevelBase = pv(SUB_LEVEL, 0.f, 1.f);
		float noiseLevelBase = pv(NOISE_LEVEL, 0.f, 1.f);
		float fuzzBase = pv(FUZZ, 0.f, 1.f);
		float crushBase = pv(CRUSH, 0.f, 1.f);
		int filterType = pi(FILTER_TYPE, 0, 2);
		float cutoffBaseHz = 10.f * std::pow(2000.f, pv(CUTOFF, 0.f, 1.f));
		float resonanceBase = pv(RESONANCE, 0.f, 1.f);
		int filterMode = pi(FILTER_MODE, 0, 3);
		float filtEnv2Amt = pv(FILT_ENV2_AMT, -1.f, 1.f);
		float filtLfo2Amt = pv(FILT_LFO2_AMT, -1.f, 1.f);
		int voiceMode = pi(VOICE_MODE, 0, 2);
		float glideKnob = pv(GLIDE, 0.f, 1.f);
		float glideSec = 2.f * glideKnob * glideKnob;
		float spreadCents = pv(SPREAD, 0.f, 50.f);
		float masterTuneCents = pv(MASTER_TUNE, -100.f, 100.f);
		float volumeKnob = pv(VOLUME, 0.f, 1.f);
		float pitchBend = clampf(sanitizef(inputs[PITCHBEND_IN].getVoltage()) / 10.f, -1.f, 1.f);
		float wheel = clamp01f(sanitizef(inputs[WHEEL_IN].getVoltage()) / 10.f);
		float wheel2 = clampf(sanitizef(inputs[WHEEL2_IN].getVoltage()) / 10.f * 2.f - 1.f, -1.f, 1.f);
		float expression = clamp01f(sanitizef(inputs[EXPRESSION_IN].getVoltage()) / 10.f);
		bool legato = switchOn(LEGATO);

		float mainSum = 0.f;
		for (int v = 0; v < 6; v++) {
			CsVoice& vc = voices[v];
			// Envelope outputs from the previous sample feed this sample's matrix
			// (1-sample source lag); effective segment times from the matrix are
			// applied below before this sample's envelope processing.
			float envVals[3] = {vc.env[0].value, vc.env[1].value, vc.env[2].value};
			// Voice LFO (free-running per voice; rate multiplier from previous sample).
			float voiceLfoVal = [&]() {
				const CsGenStore& g = gens[6];
				float hz = rateNormToHz(g.rateNorm) * vc.vlfoMulNext;
				return vc.voiceLfo.process(g.waveform, hz * dt,
					[&](float p) { return lfoWavetableValue(g.waveform, p); });
			}();

			// Aftertouch (live from the voice's channel).
			if (vc.channel >= 0 && inputs[AFTERTOUCH_IN].isConnected())
				vc.aftertouch = clamp01f(sanitizef(inputs[AFTERTOUCH_IN].getVoltage(vc.channel)) / 10.f);

			// --- Modulation sources (design SS11) ---
			float src[28];
			src[0] = envVals[0];
			src[1] = envVals[1];
			src[2] = envVals[2];
			src[3] = partLfoValue[0];
			src[4] = partLfoValue[1];
			src[5] = partLfoValue[2];
			src[6] = voiceLfoVal;
			src[11] = vc.velocity;
			src[12] = vc.aftertouch;
			src[13] = pitchBend;
			src[14] = wheel;
			src[15] = wheel2;
			src[16] = expression;
			src[17] = clampf((vc.noteSemis - 60.f) / 48.f, -1.f, 1.f);
			src[18] = vc.gateHeld ? 1.f : 0.f;
			src[19] = noiseShValue;
			src[20] = vc.randomValue;
			src[21] = 1.f;
			src[22] = 0.5f;
			src[23] = 0.25f;
			src[24] = 0.125f;
			src[25] = 0.0625f;
			src[26] = 0.03125f;
			src[27] = 0.015625f;
			// Modifiers (sequential, may reference earlier modifiers).
			for (int mi = 0; mi < 4; mi++) {
				const CsModStore& md = modifiers[mi];
				float a = src[clamp(md.in1, 0, 27)];
				float b = src[clamp(md.in2, 0, 27)];
				float r = 0.f;
				switch (clamp(md.op, 0, 10)) {
					case 0: r = 0.f; break;
					case 1: r = clampf(a + b, -1.f, 1.f); break;
					case 2: r = clampf(a * b, -1.f, 1.f); break;
					case 3: r = clampf(a * (b * 0.5f + 0.5f) * 2.f - 1.f, -1.f, 1.f); break; // Attenuate (bipolar-ised)
					case 4: r = std::max(a, b); break;
					case 5: r = std::min(a, b); break;
					case 6: r = ((a >= 0.f) == (b >= 0.f)) ? 1.f : -1.f; break; // XOR sign clone
					case 7: r = (a >= b) ? a : 0.f; break;
					case 8: r = (a <= b) ? a : 0.f; break;
					case 9: {
						int levels = 2 + (int)std::round(std::fabs(b) * 126.f);
						float q = std::round(a * (float)levels) / (float)levels;
						r = clampf(q, -1.f, 1.f);
						break;
					}
					default: { // Lag (one-pole smoothing of in1, coefficient from in2)
						float coeff = clamp01f((b + 1.f) * 0.5f) * 0.9f + 0.001f;
						float alpha = 1.f - std::exp(-dt * (0.1f + coeff * 200.f));
						vc.lagState[mi] += (a - vc.lagState[mi]) * alpha;
						r = vc.lagState[mi];
						break;
					}
				}
				src[7 + mi] = clampf(sanitizef(r), -1.f, 1.f);
			}

			// --- Matrix accumulation ---
			float accOsc1Param = 0.f, accOsc2Param = 0.f, accOsc1Pitch = 0.f, accOsc2Pitch = 0.f;
			float accCoarse = 0.f, accFine = 0.f, accMixBal = 0.f, accCrossAmt = 0.f;
			float accNoise = 0.f, accSub = 0.f, accFuzz = 0.f, accCrush = 0.f;
			float accRes = 0.f, accVcaLin = 0.f;
			float logCutOct = 0.f, logAtk = 0.f, logDec = 0.f, logRel = 0.f, logVlfoRate = 0.f;
			float vcaMul = 1.f;
			bool vcaTouched = false;
			for (int s = 0; s < 14; s++) {
				const CsSlotStore& sl = slots[s];
				float amtF = (float)sl.amount / 63.f;
				if (std::fabs(amtF) < 1e-6f)
					continue;
				float contrib = src[clamp(sl.source, 0, 27)] * amtF;
				if (s == 13)
					contrib *= wheel; // slot 14 scaled by Wheel (firmware quirk)
				switch (clamp(sl.destination, 0, 18)) {
					case 0: accOsc1Param += contrib * 0.5f; break;
					case 1: accOsc2Param += contrib * 0.5f; break;
					case 2: accOsc1Pitch += contrib * 24.f; break;
					case 3: accOsc2Pitch += contrib * 24.f; break;
					case 4: accCoarse += contrib * 24.f; break;
					case 5: accFine += contrib * 1.f; break;
					case 6: accMixBal += contrib; break;
					case 7: accCrossAmt += contrib; break;
					case 8: accNoise += contrib; break;
					case 9: accSub += contrib; break;
					case 10: accFuzz += contrib; break;
					case 11: accCrush += contrib; break;
					case 12: logCutOct += contrib * 4.f; break;
					case 13: accRes += contrib * 0.5f; break;
					case 14: logAtk += contrib * 3.f; break;
					case 15: logDec += contrib * 3.f; break;
					case 16: logRel += contrib * 3.f; break;
					case 17: logVlfoRate += contrib * 3.f; break;
					case 18: {
						vcaTouched = true;
						float f01 = clamp01f(src[clamp(sl.source, 0, 27)] * 0.5f + 0.5f);
						if (sl.source <= 2 || sl.source == 11 || sl.source == 12 || sl.source == 14 || sl.source == 16 || sl.source == 18)
							f01 = clamp01f(src[clamp(sl.source, 0, 27)]);
						float a2 = amtF;
						if (a2 < 0.f) {
							a2 = -a2;
							f01 = 1.f - f01;
						}
						float factor = 1.f - (1.f - f01) * clamp01f(a2);
						vcaMul *= factor;
						break;
					}
				}
			}
			(void)accVcaLin;
			(void)vcaTouched;
			vc.vlfoMulNext = clampf(std::pow(2.f, logVlfoRate), 0.01f, 100.f);

			// Effective envelope times for this sample (matrix multipliers),
			// then advance envelopes.
			for (int i = 0; i < 3; i++) {
				vc.env[i].attack = clampf(gens[i].attackSec * std::pow(2.f, logAtk), 0.001f, 66.f);
				vc.env[i].decay = clampf(gens[i].decaySec * std::pow(2.f, logDec), 0.001f, 66.f);
				vc.env[i].release = clampf(gens[i].releaseSec * std::pow(2.f, logRel), 0.001f, 66.f);
				vc.env[i].sustain = gens[i].sustain;
				vc.env[i].process(dt);
			}

			// Effective destination values.
			float effOsc1Param = clamp01f(osc1Param + accOsc1Param);
			float effOsc2Param = clamp01f(osc2Param + accOsc2Param);
			float effMixBal = clampf(mixBalance + accMixBal, -1.f, 1.f);
			float effCrossAmt = clamp01f(crossmodAmtBase + accCrossAmt);
			float effNoise = clamp01f(noiseLevelBase + accNoise);
			float effSub = clamp01f(subLevelBase + accSub);
			float effFuzz = clamp01f(fuzzBase + accFuzz);
			float effCrush = clamp01f(crushBase + accCrush);
			float effRes = clamp01f(resonanceBase + accRes);
			float hwCutOct = (envVals[1] * filtEnv2Amt + partLfoValue[1] * filtLfo2Amt) * 4.f;
			float effCutoffHz = clampf(cutoffBaseHz * std::pow(2.f, logCutOct + hwCutOct), 10.f, 20000.f);

			// Pitch: glide slew (Mono only), then snapshots + live master tune.
			{
				float target = vc.noteSemis;
				if (voiceMode == 1 && glideSec > 0.001f && vc.gateHeld) {
					float coeff = 1.f - std::exp(-dt / (glideSec / 3.f));
					vc.curSemis += (target - vc.curSemis) * coeff;
				} else {
					vc.curSemis = target;
				}
			}
			float spreadOff = 0.f;
			if (voiceMode == 2) {
				spreadOff = ((v % 2) == 0 ? -0.5f : 0.5f) * spreadCents;
			} else {
				spreadOff = ((float)v - 2.5f) * spreadCents;
			}
			float baseSemis = vc.curSemis + accCoarse + accFine + masterTuneCents / 100.f + spreadOff / 100.f;
			auto oscFreq = [&](float rangeSemis, float detuneSemi, float pitchMod, int shape) {
				float semis = baseSemis + pitchMod + detuneSemi;
				if (shape != 16) // FM: Range sets modulator ratio, not carrier pitch (firmware)
					semis += rangeSemis;
				float f = 440.f * std::pow(2.f, (semis - 69.f) / 12.f);
				return clampf(f, 5.f, 18000.f);
			};
			float f1 = oscFreq(osc1Range, detune1, accOsc1Pitch, osc1Shape);
			float f2 = oscFreq(osc2Range, detune2, accOsc2Pitch, osc2Shape);

			float phase1Prev = vc.osc1.phase;
			float o1 = csdProcessOscillator(vc.osc1, osc1Shape, effOsc1Param, f1, dt, osc1Range, false);
			bool syncNow = (crossmodOp == 1) && (phase1Prev + f1 * dt >= 1.f);
			float o2 = csdProcessOscillator(vc.osc2, osc2Shape, effOsc2Param, f2, dt, osc2Range, syncNow);

			float g2 = (effMixBal + 1.f) * 0.5f;
			float g1 = 1.f - g2;
			float mix = o1 * g1 + o2 * g2;
			float sig;
			switch (crossmodOp) {
				case 2: { // Ring
					float ring = o1 * o2;
					sig = mix * (1.f - effCrossAmt) + ring * effCrossAmt;
					break;
				}
				case 3: { // XOR (byte-domain clone)
					int u1 = (int)std::round((clampf(o1, -1.f, 1.f) * 0.5f + 0.5f) * 255.f);
					int u2 = (int)std::round((clampf(o2, -1.f, 1.f) * 0.5f + 0.5f) * 255.f);
					float wet = ((u1 ^ u2) & 255) / 127.5f - 1.f;
					sig = mix * (1.f - effCrossAmt) + wet * effCrossAmt;
					break;
				}
				case 4: { // Fold (firmware byte-wrap blend)
					float u = (clampf(mix, -2.f, 2.f) * 0.5f + 0.5f) * 255.f;
					float w = std::fmod(u + 128.f, 256.f);
					if (w < 0.f)
						w += 256.f;
					float wet = w / 127.5f - 1.f;
					sig = mix * (1.f - effCrossAmt) + wet * effCrossAmt;
					break;
				}
				case 5: { // Bits (crush via bit-depth mask clone)
					float steps = std::pow(2.f, 1.f + 7.f * (1.f - effCrossAmt));
					steps = clampf(steps, 2.f, 256.f);
					sig = std::floor((clampf(mix, -1.f, 1.f) * 0.5f + 0.5f) * steps) / steps * 2.f - 1.f;
					break;
				}
				default:
					sig = mix;
					break;
			}

			// Sub-oscillator / transient generator mix.
			{
				CsdSubResult sr = csdProcessSub(vc.sub, subShape, f1, dt, vc.triggered);
				if (sr.isTransient) {
					float w = clamp01f(sr.gain * effSub * 2.f);
					sig = sig * (1.f - w) + sr.value * w;
				} else {
					sig = sig * (1.f - effSub) + sr.value * effSub;
				}
			}
			// Noise mix (firmware byte LCG).
			{
				vc.noiseByte = (uint8_t)(vc.noiseByte * 73 + 1);
				float nz = vc.noiseByte / 127.5f - 1.f;
				sig = sig * (1.f - effNoise) + nz * effNoise;
			}
			// Fuzz (tanh waveshaper blend, firmware distortion table shape).
			sig = sig * (1.f - effFuzz) + std::tanh(6.f * sig) * effFuzz;

			// Filter (global flavour; cutoff/resonance effective values).
			vc.filter.flavour = filterType;
			sig = vc.filter.process(sig, effCutoffHz, effRes, filterMode, dt);

			// VCA: multiplicative matrix chain (firmware), scaled by Volume.
			float vca = volumeKnob * vcaMul;
			sig *= clamp01f(vca);

			// Crush: output sample-and-hold decimation (firmware voicecard behaviour).
			{
				int divisor = 1 + (int)std::round(clamp01f(effCrush) * 255.f);
				if (vc.crushCounter <= 0) {
					vc.crushHeld = sig;
					vc.crushCounter = divisor - 1;
				} else {
					vc.crushCounter--;
				}
				sig = vc.crushHeld;
			}

			sig = sanitizef(sig);
			if (!std::isfinite(sig))
				sig = 0.f;
			outputs[VOICE1_OUT + v].setChannels(1);
			outputs[VOICE1_OUT + v].setVoltage(clampf(sig * 5.f, -10.f, 10.f));
			mainSum += sig;
		}

		outputs[MAIN_OUT].setChannels(1);
		outputs[MAIN_OUT].setVoltage(clampf(mainSum * 5.f, -10.f, 10.f));
		(void)legato;
	}

	// --- Ambika preset application (menu loader; see widget) ---
	static int remapSource(int fwSource) {
		if (fwSource >= 14)
			return clampi(fwSource - 3, 0, 27);
		if (fwSource == 11 || fwSource == 12 || fwSource == 13)
			return 22; // sequencer/arp removed: Constant 128 fallback (slot 9 default handled separately)
		return clampi(fwSource, 0, 27);
	}
	static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

	void applyAmbikaSettings(const CsAmbikaSettings& s) {
		params[OSC1_SHAPE].setValue((float)clampi(s.oscShape[0], 0, 37));
		params[OSC1_PARAM].setValue(clampf(s.oscParam[0] / 127.f, 0.f, 1.f));
		params[OSC1_RANGE].setValue(clampf((float)s.oscRange[0], -36.f, 36.f));
		params[OSC1_DETUNE].setValue(clampf(s.oscDetune[0] * 100.f / 128.f, -50.f, 50.f));
		params[OSC2_SHAPE].setValue((float)clampi(s.oscShape[1], 0, 37));
		params[OSC2_PARAM].setValue(clampf(s.oscParam[1] / 127.f, 0.f, 1.f));
		params[OSC2_RANGE].setValue(clampf((float)s.oscRange[1], -36.f, 36.f));
		params[OSC2_DETUNE].setValue(clampf(s.oscDetune[1] * 100.f / 128.f, -50.f, 50.f));
		params[MIX_BALANCE].setValue(clampf((s.mixBalance - 63.5f) / 63.5f, -1.f, 1.f));
		params[CROSSMOD_OP].setValue((float)clampi(s.mixOp, 0, 5));
		params[CROSSMOD_AMT].setValue(clampf(s.mixParam / 127.f, 0.f, 1.f));
		params[SUB_SHAPE].setValue((float)clampi(s.subShape, 0, 10));
		params[SUB_LEVEL].setValue(clampf(s.subLevel / 127.f, 0.f, 1.f));
		params[NOISE_LEVEL].setValue(clampf(s.noiseLevel / 127.f, 0.f, 1.f));
		params[FUZZ].setValue(clampf(s.fuzz / 127.f, 0.f, 1.f));
		params[CRUSH].setValue(clampf(s.crush / 127.f, 0.f, 1.f));
		// Filter: primary set; if second set differs materially use SVF flavour (design SS14).
		bool secondDiffers = (s.filterCutoff[1] != s.filterCutoff[0] || s.filterRes[1] != s.filterRes[0] || s.filterMode[1] != s.filterMode[0]);
		if (secondDiffers) {
			params[FILTER_TYPE].setValue(2.f);
			params[CUTOFF].setValue(clampf(s.filterCutoff[1] / 127.f, 0.f, 1.f));
			params[RESONANCE].setValue(clampf(s.filterRes[1] / 127.f, 0.f, 1.f));
			params[FILTER_MODE].setValue((float)clampi(s.filterMode[1], 0, 3));
		} else {
			params[FILTER_TYPE].setValue(0.f);
			params[CUTOFF].setValue(clampf(s.filterCutoff[0] / 127.f, 0.f, 1.f));
			params[RESONANCE].setValue(clampf(s.filterRes[0] / 127.f, 0.f, 1.f));
			params[FILTER_MODE].setValue((float)clampi(s.filterMode[0], 0, 3));
		}
		params[FILT_ENV2_AMT].setValue(clampf(s.filterEnv / 63.f, -1.f, 1.f));
		params[FILT_LFO2_AMT].setValue(clampf(s.filterLfo / 63.f, -1.f, 1.f));

		for (int i = 0; i < 3; i++) {
			CsGenStore& g = gens[i];
			auto sec = [](uint8_t v) { return 0.001f * std::pow(66000.f, (float)v / 127.f); };
			g.attackSec = sec(s.envLfo[i].attack);
			g.decaySec = sec(s.envLfo[i].decay);
			g.sustain = clamp01f(s.envLfo[i].sustain / 127.f);
			g.releaseSec = sec(s.envLfo[i].release);
			g.waveform = clampi(s.envLfo[i].shape, 0, 19);
			if (s.envLfo[i].rate < 15) {
				g.rateMode = 1;
				g.division = clampi(s.envLfo[i].rate, 0, 14);
				g.rateNorm = (float)g.division / 14.f;
			} else {
				g.rateMode = 0;
				g.rateNorm = clamp01f(((int)s.envLfo[i].rate - 15) / 127.f);
			}
			g.triggerMode = clampi(s.envLfo[i].retrigger, 0, 2);
		}
		{
			CsGenStore& g = gens[6];
			g.waveform = clampi(s.voiceLfoShape, 0, 19);
			g.rateNorm = clamp01f(s.voiceLfoRate / 127.f);
			g.rateMode = 0;
			g.triggerMode = 0;
		}
		for (int i = 0; i < 14; i++) {
			CsSlotStore& sl = slots[i];
			int fwSrc = s.mods[i].source;
			if ((fwSrc == 11 || fwSrc == 12) && s.mods[i].destination == 12) {
				sl.source = 17; // Seq->Cutoff becomes Note->Cutoff (keyboard tracking)
			} else {
				sl.source = remapSource(fwSrc);
			}
			sl.destination = clampi(s.mods[i].destination, 0, 18);
			sl.amount = clampi((int)s.mods[i].amount, -64, 63);
		}
		for (int i = 0; i < 4; i++) {
			modifiers[i].in1 = remapSource(s.modifiers[i].in1);
			modifiers[i].in2 = remapSource(s.modifiers[i].in2);
			modifiers[i].op = clampi(s.modifiers[i].op, 0, 10);
		}
		if (s.hasPart) {
			params[VOLUME].setValue(clampf(s.volume / 127.f, 0.f, 1.f));
			params[OCTAVE].setValue((float)clampi(s.octave, -5, 5));
			params[TUNE].setValue(clampf(s.tuning * 100.f / 127.f, -100.f, 100.f));
			params[SPREAD].setValue(clampf(s.spread * 50.f / 127.f, 0.f, 50.f));
			params[LEGATO].setValue(s.legato ? 1.f : 0.f);
			params[GLIDE].setValue(clampf(s.portamento / 127.f, 0.f, 1.f));
			int vm = 0; // Poly
			if (s.polyMode == 0)
				vm = 1; // firmware MONO -> Mono unison
			else if (s.polyMode == 2)
				vm = 2; // UNISON_2X -> Duo
			else
				vm = 0; // POLY/CYCLIC/CHAIN -> Poly
			params[VOICE_MODE].setValue((float)vm);
		}
		lastGenSel = -1;
		lastSlotSel = -1;
		lastModifierSel = -1;
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_t* gensJ = json_array();
		for (int i = 0; i < 7; i++) {
			json_t* o = json_object();
			json_object_set_new(o, "a", json_real(gens[i].attackSec));
			json_object_set_new(o, "d", json_real(gens[i].decaySec));
			json_object_set_new(o, "s", json_real(gens[i].sustain));
			json_object_set_new(o, "r", json_real(gens[i].releaseSec));
			json_object_set_new(o, "rn", json_real(gens[i].rateNorm));
			json_object_set_new(o, "wf", json_integer(gens[i].waveform));
			json_object_set_new(o, "tm", json_integer(gens[i].triggerMode));
			json_object_set_new(o, "rm", json_integer(gens[i].rateMode));
			json_object_set_new(o, "dv", json_integer(gens[i].division));
			json_array_append_new(gensJ, o);
		}
		json_object_set_new(rootJ, "gens", gensJ);
		json_t* slotsJ = json_array();
		for (int i = 0; i < 14; i++) {
			json_t* o = json_object();
			json_object_set_new(o, "src", json_integer(slots[i].source));
			json_object_set_new(o, "dst", json_integer(slots[i].destination));
			json_object_set_new(o, "amt", json_integer(slots[i].amount));
			json_array_append_new(slotsJ, o);
		}
		json_object_set_new(rootJ, "slots", slotsJ);
		json_t* modsJ = json_array();
		for (int i = 0; i < 4; i++) {
			json_t* o = json_object();
			json_object_set_new(o, "in1", json_integer(modifiers[i].in1));
			json_object_set_new(o, "in2", json_integer(modifiers[i].in2));
			json_object_set_new(o, "op", json_integer(modifiers[i].op));
			json_array_append_new(modsJ, o);
		}
		json_object_set_new(rootJ, "modifiers", modsJ);
		return rootJ;
	}

	static bool jsonNum(json_t* o, const char* key, float& out) {
		json_t* v = json_object_get(o, key);
		if (!v || !(json_is_real(v) || json_is_integer(v)))
			return false;
		float f = (float)json_number_value(v);
		if (!std::isfinite(f))
			return false;
		out = f;
		return true;
	}
	static bool jsonInt(json_t* o, const char* key, int& out) {
		json_t* v = json_object_get(o, key);
		if (!v || !json_is_integer(v))
			return false;
		out = (int)json_integer_value(v);
		return true;
	}

	void dataFromJson(json_t* rootJ) override {
		if (!rootJ || !json_is_object(rootJ))
			return;
		json_t* gensJ = json_object_get(rootJ, "gens");
		if (gensJ && json_is_array(gensJ)) {
			size_t n = std::min((size_t)7, json_array_size(gensJ));
			for (size_t i = 0; i < n; i++) {
				json_t* o = json_array_get(gensJ, i);
				if (!o || !json_is_object(o))
					continue;
				CsGenStore tmp = gens[i];
				float f;
				int iv;
				if (jsonNum(o, "a", f)) tmp.attackSec = clampf(f, 0.001f, 66.f);
				if (jsonNum(o, "d", f)) tmp.decaySec = clampf(f, 0.001f, 66.f);
				if (jsonNum(o, "s", f)) tmp.sustain = clamp01f(f);
				if (jsonNum(o, "r", f)) tmp.releaseSec = clampf(f, 0.001f, 66.f);
				if (jsonNum(o, "rn", f)) tmp.rateNorm = clamp01f(f);
				if (jsonInt(o, "wf", iv)) tmp.waveform = clamp(iv, 0, 19);
				if (jsonInt(o, "tm", iv)) tmp.triggerMode = clamp(iv, 0, 2);
				if (jsonInt(o, "rm", iv)) tmp.rateMode = clamp(iv, 0, 1);
				if (jsonInt(o, "dv", iv)) tmp.division = clamp(iv, 0, 14);
				gens[i] = tmp;
			}
		}
		json_t* slotsJ = json_object_get(rootJ, "slots");
		if (slotsJ && json_is_array(slotsJ)) {
			size_t n = std::min((size_t)14, json_array_size(slotsJ));
			for (size_t i = 0; i < n; i++) {
				json_t* o = json_array_get(slotsJ, i);
				if (!o || !json_is_object(o))
					continue;
				CsSlotStore tmp = slots[i];
				int iv;
				if (jsonInt(o, "src", iv)) tmp.source = clamp(iv, 0, 27);
				if (jsonInt(o, "dst", iv)) tmp.destination = clamp(iv, 0, 18);
				if (jsonInt(o, "amt", iv)) tmp.amount = clamp(iv, -64, 63);
				slots[i] = tmp;
			}
		}
		json_t* modsJ = json_object_get(rootJ, "modifiers");
		if (modsJ && json_is_array(modsJ)) {
			size_t n = std::min((size_t)4, json_array_size(modsJ));
			for (size_t i = 0; i < n; i++) {
				json_t* o = json_array_get(modsJ, i);
				if (!o || !json_is_object(o))
					continue;
				CsModStore tmp = modifiers[i];
				int iv;
				if (jsonInt(o, "in1", iv)) tmp.in1 = clamp(iv, 0, 27);
				if (jsonInt(o, "in2", iv)) tmp.in2 = clamp(iv, 0, 27);
				if (jsonInt(o, "op", iv)) tmp.op = clamp(iv, 0, 10);
				modifiers[i] = tmp;
			}
		}
		lastGenSel = -1;
		lastSlotSel = -1;
		lastModifierSel = -1;
	}
};

struct RoundSmallBlackSnapKnob : RoundSmallBlackKnob {
	RoundSmallBlackSnapKnob() { snap = true; }
};

struct ColliderSynthWidget : ModuleWidget {
	ColliderSynthWidget(ColliderSynth* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/ColliderSynth.svg")));

		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		// Panel redesign (2026-12-12, Chunk 4): horizontal bands in signal-flow
		// order. Creation order matches panel-position (RackAccess) order:
		// Oscillators -> Mixer -> Filter -> Voice -> Generator editor ->
		// Matrix editor -> Modifiers editor -> Inputs (Clock beside Gate) ->
		// Outputs (Main first). Columns x = 45 + 70*col, rows every 24px from y58.
		auto addKnob = [&](float x, float y, int id, bool snap) {
			if (snap)
				addParam(createParamCentered<RoundSmallBlackSnapKnob>(Vec(x, y), module, id));
			else
				addParam(createParamCentered<RoundSmallBlackKnob>(Vec(x, y), module, id));
		};

		// Oscillators
		addKnob(45.f, 58.f, ColliderSynth::OSC1_SHAPE, true);
		addKnob(115.f, 58.f, ColliderSynth::OSC1_PARAM, false);
		addKnob(185.f, 58.f, ColliderSynth::OSC1_RANGE, true);
		addKnob(255.f, 58.f, ColliderSynth::OSC1_DETUNE, false);
		addKnob(45.f, 82.f, ColliderSynth::OSC2_SHAPE, true);
		addKnob(115.f, 82.f, ColliderSynth::OSC2_PARAM, false);
		addKnob(185.f, 82.f, ColliderSynth::OSC2_RANGE, true);
		addKnob(255.f, 82.f, ColliderSynth::OSC2_DETUNE, false);

		// Mixer
		addKnob(45.f, 106.f, ColliderSynth::MIX_BALANCE, false);
		addKnob(115.f, 106.f, ColliderSynth::CROSSMOD_OP, true);
		addKnob(185.f, 106.f, ColliderSynth::CROSSMOD_AMT, false);
		addKnob(255.f, 106.f, ColliderSynth::SUB_SHAPE, true);
		addKnob(325.f, 106.f, ColliderSynth::SUB_LEVEL, false);
		addKnob(45.f, 130.f, ColliderSynth::NOISE_LEVEL, false);
		addKnob(115.f, 130.f, ColliderSynth::FUZZ, false);
		addKnob(185.f, 130.f, ColliderSynth::CRUSH, false);

		// Filter
		addKnob(45.f, 154.f, ColliderSynth::FILTER_TYPE, true);
		addKnob(115.f, 154.f, ColliderSynth::CUTOFF, false);
		addKnob(185.f, 154.f, ColliderSynth::RESONANCE, false);
		addKnob(255.f, 154.f, ColliderSynth::FILTER_MODE, true);
		addKnob(325.f, 154.f, ColliderSynth::FILT_ENV2_AMT, false);
		addKnob(395.f, 154.f, ColliderSynth::FILT_LFO2_AMT, false);

		// Voice (Master volume first in band)
		addKnob(45.f, 178.f, ColliderSynth::VOLUME, false);
		addKnob(115.f, 178.f, ColliderSynth::VOICE_MODE, true);
		addParam(createParamCentered<CKSS>(Vec(185.f, 178.f), module, ColliderSynth::LEGATO));
		addKnob(255.f, 178.f, ColliderSynth::GLIDE, false);
		addKnob(325.f, 178.f, ColliderSynth::SPREAD, false);
		addKnob(45.f, 202.f, ColliderSynth::OCTAVE, true);
		addKnob(115.f, 202.f, ColliderSynth::TUNE, false);
		addKnob(185.f, 202.f, ColliderSynth::MASTER_TUNE, false);
		addParam(createParamCentered<CKSS>(Vec(255.f, 202.f), module, ColliderSynth::CLOCK_COUNTING));

		// Generator editor (focused: selector, then envelope/LFO fields)
		addKnob(45.f, 226.f, ColliderSynth::GEN_SEL, true);
		addKnob(115.f, 226.f, ColliderSynth::GEN_ATTACK, false);
		addKnob(185.f, 226.f, ColliderSynth::GEN_DECAY, false);
		addKnob(255.f, 226.f, ColliderSynth::GEN_SUSTAIN, false);
		addKnob(325.f, 226.f, ColliderSynth::GEN_RELEASE, false);
		addKnob(45.f, 250.f, ColliderSynth::GEN_RATE, false);
		addKnob(115.f, 250.f, ColliderSynth::GEN_WAVEFORM, true);
		addKnob(185.f, 250.f, ColliderSynth::GEN_TRIGGER, true);
		addKnob(255.f, 250.f, ColliderSynth::GEN_RATEMODE, true);

		// Modulation matrix editor (slot row, contiguous)
		addKnob(45.f, 274.f, ColliderSynth::SLOT_SEL, true);
		addKnob(115.f, 274.f, ColliderSynth::MOD_SRC, true);
		addKnob(185.f, 274.f, ColliderSynth::MOD_DST, true);
		addKnob(255.f, 274.f, ColliderSynth::MOD_AMT, false);

		// Modifiers editor
		addKnob(45.f, 298.f, ColliderSynth::MODIFIER_SEL, true);
		addKnob(115.f, 298.f, ColliderSynth::MOD_IN1, true);
		addKnob(185.f, 298.f, ColliderSynth::MOD_IN2, true);
		addKnob(255.f, 298.f, ColliderSynth::MOD_OP, true);

		// Inputs (Pitch, Gate, Clock, Velocity, Aftertouch, Pitch Bend, Wheel, Wheel 2, Expression)
		{
			static const int inputOrder[9] = {0, 1, 8, 2, 3, 4, 5, 6, 7};
			for (int i = 0; i < 9; i++)
				addInput(createInputCentered<PJ301MPort>(Vec(40.f + 60.f * (float)i, 322.f), module, inputOrder[i]));
		}
		// Outputs (Main first, then Voice 1-6)
		{
			static const int outputOrder[7] = {6, 0, 1, 2, 3, 4, 5};
			for (int i = 0; i < 7; i++)
				addOutput(createOutputCentered<PJ301MPort>(Vec(40.f + 60.f * (float)i, 346.f), module, outputOrder[i]));
		}
	}

	void appendContextMenu(Menu* menu) override {
		ColliderSynth* m = dynamic_cast<ColliderSynth*>(module);
		if (!m)
			return;
		menu->addChild(new MenuSeparator);
		auto loadItem = [&](const char* label, bool isPro) {
			menu->addChild(createMenuItem(label, "", [=]() {
				osdialog_filters* filters = osdialog_filters_parse(isPro ? "Ambika program:pro" : "Ambika patch:pat");
				char* pathC = osdialog_file(OSDIALOG_OPEN, NULL, NULL, filters);
				osdialog_filters_free(filters);
				if (!pathC)
					return;
				std::string path = pathC;
				std::free(pathC);
				std::ifstream in(path, std::ios::binary);
				if (!in)
					return;
				std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
				CsAmbikaSettings settings;
				bool ok = isPro ? csdParseAmbikaPro(data, settings) : csdParseAmbikaPat(data, settings);
				if (!ok)
					return; // invalid files leave state unchanged
				json_t* oldJ = m->toJson();
				m->applyAmbikaSettings(settings);
				history::ModuleChange* h = new history::ModuleChange;
				h->name = "load Ambika preset";
				h->moduleId = m->id;
				h->oldModuleJ = oldJ;
				h->newModuleJ = m->toJson();
				APP->history->push(h);
			}));
		};
		loadItem("Load Ambika patch file...", false);
		loadItem("Load Ambika program file...", true);
	}
};

Model* modelColliderSynth = createModel<ColliderSynth, ColliderSynthWidget>("ColliderSynth");

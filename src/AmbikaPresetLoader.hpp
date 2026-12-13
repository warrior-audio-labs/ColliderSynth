#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// Rack-free Ambika .PAT/.PRO parser for Collider Synth (design SS14).
// Layouts from the Ambika firmware sources (common/patch.h,
// controller/part.h; GPL-3.0, Mutable Instruments):
//  - .PAT: raw 112-byte Patch at offset 0.
//  - .PRO: 256-byte RIFF container ("MBKS") with a "name" chunk and
//    two "obj " chunks: each payload has a 4-byte header, then the
//    112-byte Patch (obj 1, 116-byte payload) and the 84-byte
//    PartData (obj 2, 88-byte payload).
// Values are returned in raw firmware units; mapping to clone
// parameters happens in the module (source remapping included).

struct CsAmbikaSettings {
	uint8_t oscShape[2] = {1, 2};
	uint8_t oscParam[2] = {0, 32};
	int8_t oscRange[2] = {0, -12};
	int8_t oscDetune[2] = {0, 12};
	uint8_t mixBalance = 32;
	uint8_t mixOp = 0;
	uint8_t mixParam = 31;
	uint8_t subShape = 0;
	uint8_t subLevel = 0;
	uint8_t noiseLevel = 0;
	uint8_t fuzz = 0;
	uint8_t crush = 0;
	uint8_t filterCutoff[2] = {96, 96};
	uint8_t filterRes[2] = {0, 0};
	uint8_t filterMode[2] = {0, 0};
	int8_t filterEnv = 24;
	int8_t filterLfo = 0;
	struct EnvLfo {
		uint8_t attack = 0, decay = 40, sustain = 0, release = 40;
		uint8_t shape = 0;      // LFO waveform (envelopes ignore)
		uint8_t rate = 39;      // <15 synced division, >=15 free LUT index+15
		uint8_t retrigger = 0;  // 0 Free, 1 Env->LFO reset, 2 LFO->Env retrigger
	};
	EnvLfo envLfo[3];
	uint8_t voiceLfoShape = 0;
	uint8_t voiceLfoRate = 72;
	struct Mod {
		uint8_t source = 0, destination = 0;
		int8_t amount = 0;
	};
	Mod mods[14];
	struct Modifier {
		uint8_t in1 = 0, in2 = 0, op = 0;
	};
	Modifier modifiers[4];
	// Part settings (PRO only; hasPart false for PAT)
	bool hasPart = false;
	uint8_t volume = 120;
	int8_t octave = 0;
	int8_t tuning = 0;
	uint8_t spread = 0;
	uint8_t legato = 0;
	uint8_t portamento = 0;
	uint8_t polyMode = 0; // firmware: 0 Poly ... see module mapping
	std::string name;
};

static inline bool csdParsePatch112(const uint8_t* p, CsAmbikaSettings& out) {
	if (!p)
		return false;
	for (int i = 0; i < 2; i++) {
		out.oscShape[i] = p[i * 4 + 0];
		out.oscParam[i] = p[i * 4 + 1];
		out.oscRange[i] = (int8_t)p[i * 4 + 2];
		out.oscDetune[i] = (int8_t)p[i * 4 + 3];
	}
	out.mixBalance = p[8];
	out.mixOp = p[9];
	out.mixParam = p[10];
	out.subShape = p[11];
	out.subLevel = p[12];
	out.noiseLevel = p[13];
	out.fuzz = p[14];
	out.crush = p[15];
	for (int i = 0; i < 2; i++) {
		out.filterCutoff[i] = p[16 + i * 3 + 0];
		out.filterRes[i] = p[16 + i * 3 + 1];
		out.filterMode[i] = p[16 + i * 3 + 2];
	}
	out.filterEnv = (int8_t)p[22];
	out.filterLfo = (int8_t)p[23];
	for (int i = 0; i < 3; i++) {
		const uint8_t* e = p + 24 + i * 8;
		out.envLfo[i].attack = e[0];
		out.envLfo[i].decay = e[1];
		out.envLfo[i].sustain = e[2];
		out.envLfo[i].release = e[3];
		out.envLfo[i].shape = e[4];
		out.envLfo[i].rate = e[5];
		out.envLfo[i].retrigger = e[7];
	}
	out.voiceLfoShape = p[48];
	out.voiceLfoRate = p[49];
	for (int i = 0; i < 14; i++) {
		const uint8_t* m = p + 50 + i * 3;
		out.mods[i].source = m[0];
		out.mods[i].destination = m[1];
		out.mods[i].amount = (int8_t)m[2];
	}
	for (int i = 0; i < 4; i++) {
		const uint8_t* m = p + 92 + i * 3;
		out.modifiers[i].in1 = m[0];
		out.modifiers[i].in2 = m[1];
		out.modifiers[i].op = m[2];
	}
	return true;
}

static inline bool csdParseAmbikaPat(const std::vector<uint8_t>& data, CsAmbikaSettings& out) {
	if (data.size() != 112)
		return false;
	out = CsAmbikaSettings();
	return csdParsePatch112(data.data(), out);
}

static inline uint32_t csdReadLe32(const uint8_t* p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline bool csdParseAmbikaPro(const std::vector<uint8_t>& data, CsAmbikaSettings& out) {
	if (data.size() != 256)
		return false;
	if (std::memcmp(data.data(), "RIFF", 4) != 0 || std::memcmp(data.data() + 8, "MBKS", 4) != 0)
		return false;
	out = CsAmbikaSettings();
	bool havePatch = false;
	bool havePart = false;
	size_t pos = 12;
	while (pos + 8 <= data.size()) {
		uint32_t chunkSize = csdReadLe32(&data[pos + 4]);
		const uint8_t* payload = &data[pos + 8];
		size_t avail = data.size() - (pos + 8);
		if (chunkSize > avail)
			return false;
		if (std::memcmp(&data[pos], "name", 4) == 0) {
			std::string nm((const char*)payload, std::min<size_t>(chunkSize, 16));
			while (!nm.empty() && (nm.back() == ' ' || nm.back() == '\0'))
				nm.pop_back();
			out.name = nm;
		} else if (std::memcmp(&data[pos], "obj ", 4) == 0) {
			if (chunkSize >= 116 && !havePatch) {
				if (!csdParsePatch112(payload + 4, out))
					return false;
				havePatch = true;
			} else if (chunkSize >= 88 && havePatch && !havePart) {
				const uint8_t* part = payload + 4; // 4-byte obj header precedes PartData
				out.volume = part[0];
				out.octave = (int8_t)part[1];
				out.tuning = (int8_t)part[2];
				out.spread = part[3];
				out.legato = part[5];
				out.portamento = part[6];
				out.polyMode = part[15];
				out.hasPart = true;
				havePart = true;
			}
		}
		pos += 8 + chunkSize + (chunkSize & 1);
	}
	return havePatch;
}

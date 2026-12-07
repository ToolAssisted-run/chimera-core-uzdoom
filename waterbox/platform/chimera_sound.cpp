/* chimera_sound.cpp - UZDoom's sound for the Chimera core: a mixer of its
 * own in place of the OpenAL renderer (src/common/audio/sound/oalsound.cpp),
 * which needs a sound device, a thread to feed its streams and the host's
 * clock.
 *
 * The driver asks for exactly one tic of sound at the end of each frame,
 * 1260 stereo samples at 44100 Hz (chimera_sound_mix). Everything the game
 * can see of the sound happens there and nowhere else: a channel that comes
 * to the end of its sample during a mix is reported ended at the next
 * UpdateSounds (each tic), so whether a sound is still playing - which
 * ZScript can ask (IsActorPlayingSound) - follows from the frames run and
 * from nothing of the host's. Music and movie sound are streams: their
 * callbacks are pulled for exactly what the mix needs.
 *
 * The placement is simple stereo: a 3D sound's gain is UZDoom's own rolloff
 * (SoundEngine::GetRolloff, with OpenAL's inverse distance for logarithmic
 * rolloff) and its pan the side of the listener it is on. No reverb, no
 * Doppler, no underwater filter. Samples are resampled by linear
 * interpolation with a 32.32 fixed-point position. */
#include <math.h>
#include <string.h>

#include <vector>

#include "c_cvars.h"
#include "cmdlib.h"
#include <zmusic.h>
#include "i_sound.h"
#include "i_soundinternal.h"
#include "s_soundinternal.h"
#include "printf.h"

#include "chimera_uzdoom.h"

namespace
{

const int k_rate = 44100;
const int k_voices = 128;

struct Sample
{
	std::vector<float> data;	// interleaved, 1 or 2 channels
	int channels = 1;
	int rate = 11025;
	uint32_t frames = 0;
	uint32_t loop_start = 0, loop_end = 0;	// loop_end 0: the whole sample
};

struct Voice
{
	bool active = false;
	Sample *sample = nullptr;
	FISoundChannel *chan = nullptr;
	uint64_t pos = 0;	// 32.32 frames
	float pitch = 1.f;
	float vol = 1.f;
	float gain_l = 1.f, gain_r = 1.f;
	bool loop = false;
	bool pausable = true;
	bool is3d = false;
	bool area = false;
	bool ended = false;	// reached the end in a mix; reported in UpdateSounds
	FVector3 where;
	float distscale = 1.f;
	FRolloffInfo rolloff = {};
};

class ChimeraStream;

class ChimeraSoundRenderer : public SoundRenderer
{
public:
	Voice voices[k_voices];
	std::vector<ChimeraStream *> streams;
	SoundListener listener = {};
	float sfx_volume = 1.f, music_volume = 1.f;
	int paused_slots = 0;
	bool synced = false;	// Sync(true): every sound held
	bool muted = false;

	bool IsNull() override { return false; }
	bool IsValid() override { return true; }
	void SetSfxVolume(float volume) override { sfx_volume = volume; }
	void SetMusicVolume(float volume) override { music_volume = volume; }
	void UpdateMusicParams() override {}

	static SoundHandle Handle(Sample *s)
	{
		SoundHandle h;
		h.data = s;
		return h;
	}

	SoundHandle LoadSound(uint8_t *sfxdata, int length, int def_loop_start, int def_loop_end) override
	{
		SoundHandle none = { nullptr };
		uint32_t loop_start = 0, loop_end = ~0u;
		zmusic_bool startass = false, endass = false;
		if (def_loop_start < 0)
			FindLoopTags(sfxdata, length, &loop_start, &startass, &loop_end, &endass);
		else
		{
			loop_start = def_loop_start;
			loop_end = def_loop_end;
			startass = endass = true;
		}
		auto decoder = CreateDecoder(sfxdata, length, true);
		if (!decoder) return none;
		ChannelConfig chans;
		SampleType type;
		int srate;
		SoundDecoder_GetInfo(decoder, &srate, &chans, &type);
		TArray<uint8_t> data;
		unsigned total = 0, got;
		data.Resize(32768);
		while ((got = (unsigned)SoundDecoder_Read(decoder, (char *)&data[total], data.Size() - total)) > 0)
		{
			total += got;
			data.Resize(total * 2);
		}
		SoundDecoder_Close(decoder);
		if (total == 0) return none;
		auto *s = new Sample;
		s->channels = chans == ChannelConfig_Stereo ? 2 : 1;
		s->rate = srate;
		const int bytes = type == SampleType_UInt8 ? 1 : type == SampleType_Int16 ? 2 : 4;
		const unsigned n = total / bytes;
		s->data.resize(n);
		for (unsigned i = 0; i < n; i++)
		{
			if (type == SampleType_UInt8) s->data[i] = (data[i] - 128) / 128.f;
			else if (type == SampleType_Int16) s->data[i] = ((int16_t *)&data[0])[i] / 32768.f;
			else s->data[i] = ((float *)&data[0])[i];
		}
		s->frames = n / s->channels;
		if (!startass) loop_start = Scale(loop_start, srate, 1000);
		if (!endass && loop_end != ~0u) loop_end = Scale(loop_end, srate, 1000);
		if (loop_start > s->frames) loop_start = 0;
		if (loop_end > s->frames) loop_end = s->frames;
		if ((loop_start > 0 || loop_end > 0) && loop_end > loop_start)
		{
			s->loop_start = loop_start;
			s->loop_end = loop_end;
		}
		return Handle(s);
	}

	SoundHandle LoadSoundRaw(uint8_t *sfxdata, int length, int frequency, int channels, int bits, int loopstart, int loopend) override
	{
		SoundHandle none = { nullptr };
		if (length <= 0 || frequency <= 0 || (channels != 1 && channels != 2)) return none;
		bool is_signed8 = bits == -8;
		if (is_signed8) bits = 8;
		if (bits != 8 && bits != 16) return none;
		auto *s = new Sample;
		s->channels = channels;
		s->rate = frequency;
		const int bytes = bits / 8;
		const int n = length / bytes / channels * channels;
		s->data.resize(n);
		for (int i = 0; i < n; i++)
		{
			if (bits == 8) s->data[i] = is_signed8 ? ((int8_t)sfxdata[i]) / 128.f : (sfxdata[i] - 128) / 128.f;
			else s->data[i] = ((int16_t *)sfxdata)[i] / 32768.f;
		}
		s->frames = n / channels;
		if (loopend < 0 || (uint32_t)loopend > s->frames) loopend = s->frames;
		if (loopstart > 0 && loopstart < loopend)
		{
			s->loop_start = loopstart;
			s->loop_end = loopend;
		}
		return Handle(s);
	}

	void UnloadSound(SoundHandle sfx) override
	{
		auto *s = (Sample *)sfx.data;
		if (!s) return;
		// a voice still on it is stopped first, as OpenAL detaches a buffer
		for (auto &v : voices)
			if (v.active && v.sample == s) StopVoice(v);
		delete s;
	}

	unsigned int GetMSLength(SoundHandle sfx) override
	{
		auto *s = (Sample *)sfx.data;
		if (!s) return 0;
		return (unsigned int)((uint64_t)s->frames * 1000 / s->rate);
	}

	unsigned int GetSampleLength(SoundHandle sfx) override
	{
		auto *s = (Sample *)sfx.data;
		return s ? s->frames : 0;
	}

	float GetOutputRate() override { return (float)k_rate; }

	SoundStream *CreateStream(SoundStreamCallback callback, int buffbytes, SampleType stype, ChannelConfig chans, int samplerate, void *userdata) override;

	Voice *FreeVoice(int priority, float dist_sqr, bool replace_lower)
	{
		for (auto &v : voices)
			if (!v.active) return &v;
		// as OpenAL's: the lowest-priority, farthest channel gives way
		FSoundChan *lowest = nullptr;
		for (FSoundChan *schan = soundEngine->GetChannels(); schan; schan = schan->NextChan)
			if (schan->SysChannel != nullptr &&
			    (!lowest || schan->Priority < lowest->Priority ||
			     (schan->Priority == lowest->Priority && schan->DistanceSqr > lowest->DistanceSqr)))
				lowest = schan;
		if (lowest && (!replace_lower || lowest->Priority < priority ||
		               (lowest->Priority == priority && lowest->DistanceSqr > dist_sqr)))
			StopChannel(lowest);
		for (auto &v : voices)
			if (!v.active) return &v;
		return nullptr;
	}

	void Start(Voice &v, Sample *s, float vol, float pitch, int chanflags, float startTime)
	{
		v.active = true;
		v.ended = false;
		v.sample = s;
		v.vol = vol;
		v.pitch = pitch > 0 ? pitch : 1.f;
		v.loop = (chanflags & SNDF_LOOP) != 0;
		v.pausable = (chanflags & SNDF_NOPAUSE) == 0;
		uint64_t start = 0;
		if (startTime > 0 && s->frames)
		{
			start = (uint64_t)(startTime * s->rate);
			if (v.loop) start %= s->frames;
			else if (start > s->frames) start = s->frames;
		}
		v.pos = start << 32;
	}

	FISoundChannel *StartSound(SoundHandle sfx, float vol, float pitch, int chanflags, FISoundChannel *reuse_chan, float startTime) override
	{
		auto *s = (Sample *)sfx.data;
		if (!s) return nullptr;
		Voice *v = FreeVoice(0, 0, false);
		if (!v) return nullptr;
		Start(*v, s, vol, pitch, chanflags, ReuseStart(reuse_chan, startTime));
		v->is3d = false;
		v->gain_l = v->gain_r = 1.f;
		return Attach(*v, reuse_chan, nullptr, 0.f, false);
	}

	FISoundChannel *StartSound3D(SoundHandle sfx, SoundListener *l, float vol, FRolloffInfo *rolloff, float distscale, float pitch,
	                             int priority, const FVector3 &pos, const FVector3 &vel, int channum, int chanflags,
	                             FISoundChannel *reuse_chan, float startTime) override
	{
		auto *s = (Sample *)sfx.data;
		if (!s) return nullptr;
		const float dist_sqr = (float)(pos - l->position).LengthSquared();
		Voice *v = FreeVoice(priority, dist_sqr, true);
		if (!v) return nullptr;
		Start(*v, s, vol, pitch, chanflags, ReuseStart(reuse_chan, startTime));
		v->is3d = true;
		v->area = (chanflags & SNDF_AREA) != 0;
		v->where = pos;
		v->distscale = distscale;
		v->rolloff = *rolloff;
		Place(*v, *l);
		FISoundChannel *chan = Attach(*v, reuse_chan, rolloff, dist_sqr, true);
		if (chan) chan->DistanceScale = distscale;
		return chan;
	}

	float ReuseStart(FISoundChannel *reuse_chan, float startTime)
	{
		// a channel brought back (a saved game) starts where it was: the
		// machine's own sample clock (MarkStartTime), not the host's
		if (reuse_chan && reuse_chan->StartTime != 0)
			return (float)((double)(clock_samples - reuse_chan->StartTime) / k_rate);
		return startTime;
	}

	FISoundChannel *Attach(Voice &v, FISoundChannel *reuse_chan, FRolloffInfo *rolloff, float dist_sqr, bool manual)
	{
		FISoundChannel *chan = reuse_chan;
		if (!chan) chan = soundEngine->GetChannel(&v);
		else chan->SysChannel = &v;
		if (rolloff) chan->Rolloff = *rolloff;
		chan->DistanceSqr = dist_sqr;
		chan->ManualRolloff = manual;
		v.chan = chan;
		return chan;
	}

	void Place(Voice &v, const SoundListener &l)
	{
		const FVector3 d = v.where - l.position;
		const float dist = d.Length();
		float gain = 1.f;
		float pan = 0.f;
		if (dist >= 0.0004f)
		{
			gain = soundEngine->GetRolloff(&v.rolloff, dist * v.distscale);
			// the listener's right in OpenAL's frame (oalsound.cpp: x, y, -z;
			// forward cos, 0, -sin): (sin a, 0, cos a)
			const float right = (d.X * sinf(l.angle) - d.Z * cosf(l.angle)) / dist;
			pan = v.area ? right * 0.5f : right;
		}
		if (pan > 1.f) pan = 1.f;
		if (pan < -1.f) pan = -1.f;
		v.gain_l = gain * sqrtf((1.f - pan) * 0.5f) * 1.41421356f;
		v.gain_r = gain * sqrtf((1.f + pan) * 0.5f) * 1.41421356f;
		if (v.gain_l > gain) v.gain_l = gain;
		if (v.gain_r > gain) v.gain_r = gain;
	}

	void StopVoice(Voice &v)
	{
		v.active = false;
		v.ended = false;
		v.sample = nullptr;
		v.chan = nullptr;
	}

	void StopChannel(FISoundChannel *chan) override
	{
		if (chan == nullptr || chan->SysChannel == nullptr) return;
		Voice &v = *(Voice *)chan->SysChannel;
		// as OpenAL's: told ended first, so it is marked evicted if killed
		soundEngine->ChannelEnded(chan);
		StopVoice(v);
		if (!(chan->ChanFlags & CHANF_EVICTED))
			soundEngine->SoundDone(chan);
	}

	void ChannelVolume(FISoundChannel *chan, float volume) override
	{
		if (chan && chan->SysChannel) ((Voice *)chan->SysChannel)->vol = volume;
	}

	void ChannelPitch(FISoundChannel *chan, float pitch) override
	{
		if (chan && chan->SysChannel && pitch > 0) ((Voice *)chan->SysChannel)->pitch = pitch;
	}

	void MarkStartTime(FISoundChannel *chan, float startTime) override
	{
		chan->StartTime = clock_samples - (uint64_t)(startTime * k_rate);
		if (chan->StartTime == 0) chan->StartTime = 1;
	}

	unsigned int GetPosition(FISoundChannel *chan) override
	{
		if (chan == nullptr || chan->SysChannel == nullptr) return 0;
		return (unsigned int)(((Voice *)chan->SysChannel)->pos >> 32);
	}

	float GetAudibility(FISoundChannel *chan) override
	{
		if (chan == nullptr || chan->SysChannel == nullptr) return 0.f;
		Voice &v = *(Voice *)chan->SysChannel;
		return sfx_volume * v.vol * soundEngine->GetRolloff(&chan->Rolloff, sqrtf(chan->DistanceSqr) * chan->DistanceScale);
	}

	void Sync(bool sync) override { synced = sync; }
	void SetSfxPaused(bool paused, int slot) override
	{
		if (paused) paused_slots |= 1 << slot;
		else paused_slots &= ~(1 << slot);
	}
	void SetInactive(EInactiveState state) override { muted = state != INACTIVE_Active; }

	void UpdateSoundParams3D(SoundListener *l, FISoundChannel *chan, bool areasound, const FVector3 &pos, const FVector3 &vel) override
	{
		if (chan == nullptr || chan->SysChannel == nullptr) return;
		Voice &v = *(Voice *)chan->SysChannel;
		chan->DistanceSqr = (float)(pos - l->position).LengthSquared();
		v.where = pos;
		v.area = areasound;
		Place(v, *l);
	}

	void UpdateListener(SoundListener *l) override
	{
		if (!l->valid) return;
		listener = *l;
		for (auto &v : voices)
			if (v.active && v.is3d) Place(v, listener);
	}

	void UpdateSounds() override
	{
		// the channels that reached their end in a mix
		for (auto &v : voices)
			if (v.active && v.ended && v.chan) StopChannel(v.chan);
			else if (v.active && v.ended) StopVoice(v);
	}

	void PrintStatus() override { Printf("Chimera core mixer: %d Hz stereo, one tic a frame\n", k_rate); }
	void PrintDriversList() override { Printf("Chimera core mixer\n"); }

	// ---- the mix ----

	uint64_t clock_samples = 1;

	void MixVoice(Voice &v, float *out, int n)
	{
		const Sample &s = *v.sample;
		if (s.frames == 0) { v.ended = true; return; }
		const uint64_t step = (uint64_t)((double)s.rate / k_rate * v.pitch * 4294967296.0);
		const uint32_t end = (v.loop && s.loop_end) ? s.loop_end : s.frames;
		const uint32_t lstart = (v.loop && s.loop_end) ? s.loop_start : 0;
		const float gl = v.gain_l * v.vol * sfx_volume, gr = v.gain_r * v.vol * sfx_volume;
		for (int i = 0; i < n; i++)
		{
			uint32_t f = (uint32_t)(v.pos >> 32);
			if (f >= end)
			{
				if (!v.loop) { v.ended = true; return; }
				v.pos -= (uint64_t)(end - lstart) << 32;
				f = (uint32_t)(v.pos >> 32);
			}
			const float frac = (float)(uint32_t)v.pos / 4294967296.f;
			const uint32_t f2 = f + 1 < end ? f + 1 : (v.loop ? lstart : f);
			float l, r;
			if (s.channels == 1)
			{
				l = r = s.data[f] + (s.data[f2] - s.data[f]) * frac;
			}
			else
			{
				l = s.data[2 * f] + (s.data[2 * f2] - s.data[2 * f]) * frac;
				r = s.data[2 * f + 1] + (s.data[2 * f2 + 1] - s.data[2 * f + 1]) * frac;
			}
			out[2 * i] += l * gl;
			out[2 * i + 1] += r * gr;
			v.pos += step;
		}
	}

	void Mix(int16_t *dest, int n);
};

class ChimeraStream : public SoundStream
{
public:
	ChimeraSoundRenderer *owner;
	SoundStreamCallback callback;
	void *userdata;
	SampleType type;
	int channels, rate;
	float volume = 1.f;
	bool playing = false, paused = false, ended = false, looping = false;
	uint64_t played = 0;
	uint64_t pos = 0;	// 32.32 frames into buf
	std::vector<float> buf;	// what the callback gave, interleaved
	std::vector<uint8_t> raw;

	~ChimeraStream() override;

	bool Play(bool loop, float vol) override
	{
		looping = loop;
		volume = vol;
		playing = true;
		paused = false;
		ended = false;
		return true;
	}
	void Stop() override { playing = false; }
	void SetVolume(float vol) override { volume = vol; }
	bool SetPaused(bool p) override { paused = p; return true; }
	bool IsEnded() override { return ended || !playing; }
	Position GetPlayPosition() override { return { played, std::chrono::nanoseconds(0) }; }

	// at least `frames` source frames in buf after pos
	bool Fill(uint32_t frames)
	{
		const int bytes = type == SampleType_UInt8 ? 1 : type == SampleType_Int16 ? 2 : 4;
		while (buf.size() / channels < (pos >> 32) + frames + 1 && !ended)
		{
			const int chunk = 1024;
			raw.assign((size_t)chunk * channels * bytes, 0);
			if (!callback(this, raw.data(), (int)raw.size(), userdata))
				ended = true;
			for (int i = 0; i < chunk * channels; i++)
			{
				float x;
				if (type == SampleType_UInt8) x = (raw[i] - 128) / 128.f;
				else if (type == SampleType_Int16) x = ((int16_t *)raw.data())[i] / 32768.f;
				else x = ((float *)raw.data())[i];
				buf.push_back(x);
			}
		}
		return buf.size() / channels > (pos >> 32);
	}

	void Mix(float *out, int n, float music_volume)
	{
		if (!playing || paused || ended) return;
		const uint64_t step = (uint64_t)((double)rate / k_rate * 4294967296.0);
		const uint32_t need = (uint32_t)(((uint64_t)n * step) >> 32) + 2;
		Fill(need);
		const uint32_t have = (uint32_t)(buf.size() / channels);
		const float g = volume * music_volume;
		for (int i = 0; i < n; i++)
		{
			uint32_t f = (uint32_t)(pos >> 32);
			if (f + 1 >= have) break;
			const float frac = (float)(uint32_t)pos / 4294967296.f;
			float l, r;
			if (channels == 1)
				l = r = buf[f] + (buf[f + 1] - buf[f]) * frac;
			else
			{
				l = buf[2 * f] + (buf[2 * f + 2] - buf[2 * f]) * frac;
				r = buf[2 * f + 1] + (buf[2 * f + 3] - buf[2 * f + 1]) * frac;
			}
			out[2 * i] += l * g;
			out[2 * i + 1] += r * g;
			pos += step;
		}
		played += n;
		// keep what is still ahead
		const uint32_t used = (uint32_t)(pos >> 32);
		if (used > 0)
		{
			buf.erase(buf.begin(), buf.begin() + (size_t)used * channels);
			pos -= (uint64_t)used << 32;
		}
	}
};

// a stream the music deletes leaves the mix
ChimeraStream::~ChimeraStream()
{
	auto &v = owner->streams;
	for (size_t i = 0; i < v.size(); i++)
		if (v[i] == this) { v.erase(v.begin() + i); break; }
}

SoundStream *ChimeraSoundRenderer::CreateStream(SoundStreamCallback callback, int buffbytes, SampleType stype, ChannelConfig chans, int samplerate, void *userdata)
{
	auto *s = new ChimeraStream;
	s->owner = this;
	s->callback = callback;
	s->userdata = userdata;
	s->type = stype;
	s->channels = chans == ChannelConfig_Stereo ? 2 : 1;
	s->rate = samplerate > 0 ? samplerate : k_rate;
	streams.push_back(s);
	return s;
}

void ChimeraSoundRenderer::Mix(int16_t *dest, int n)
{
	std::vector<float> acc((size_t)n * 2, 0.f);
	for (auto &v : voices)
	{
		if (!v.active || v.ended) continue;
		if (synced) continue;
		if (v.pausable && paused_slots) continue;
		MixVoice(v, acc.data(), n);
	}
	for (auto *s : streams) s->Mix(acc.data(), n, music_volume);
	for (int i = 0; i < 2 * n; i++)
	{
		float x = muted ? 0.f : acc[i] * 32767.f;
		if (x > 32767.f) x = 32767.f;
		if (x < -32768.f) x = -32768.f;
		dest[i] = (int16_t)lrintf(x);
	}
	clock_samples += n;
}

ChimeraSoundRenderer *g_renderer;

} // namespace

EXTERN_CVAR(Int, snd_mididevice)

// patch 0009: UZDoom's I_InitSound makes this renderer
SoundRenderer *chimera_CreateSoundRenderer()
{
	// MIDI music through ZMusic's OPL synthesizer: it needs no file of the
	// host's and starts no thread (FluidSynth, the default, starts one). Set
	// here, before the music starts; a command line cannot give a negative
	// number (UZDoom takes "-3" for an option of its own).
	snd_mididevice = -3;
	g_renderer = new ChimeraSoundRenderer;
	return g_renderer;
}

/* the driver: one tic of sound, at the end of each frame */
extern "C" void chimera_sound_mix(int16_t *dest, int frames)
{
	if (!g_renderer || GSnd != g_renderer)
	{
		memset(dest, 0, (size_t)frames * 4);
		return;
	}
	g_renderer->Mix(dest, frames);
}

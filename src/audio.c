#include "audio.h"
#include "util.h"

#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

#include "fixes.h"
#include "fmsynth.h"
#include "midi.h"
#include "opl.h"
#include "rng.h"
#include "clock.h"

#include <time.h>
#include "wav.h"

bool audio_enabled = false;

static MIX_Mixer *mixer = NULL;
#define AUDIO_TRACKS 24
static MIX_Track *tracks[AUDIO_TRACKS];
static int next_track = 0;
static int video_track = -1;
static bool video_active = false;
static int output_latency_ms = 0;

typedef struct {
    char *path;
    MIX_Audio *audio;
} CacheEntry;
static CacheEntry *cache = NULL;
static int cache_count = 0, cache_cap = 0;

static char *music_sig = NULL;
static bool music_paused = false;
#define MUSIC_MAX_TRACKS 16
static char *music_paths[MUSIC_MAX_TRACKS];
static int music_count = 0;
static int music_current = -1;
static bool music_random_loop = false;

static int music_next_index(void)
{
    if (music_count <= 0)
        return -1;
    if (!music_random_loop)
        return (music_current + 1) % music_count;
    /* TRandomMediaPlayer.PlayRandom (ABC.EXE 1010:0350): Randomize, then
       Random(_Liczba); the same track may come again.  The time of day is
       the virtual clock's in scripts, so runs repeat. */
    int h, m, sec, cs;
    if (clock_is_virtual()) {
        uint64_t t = clock_ms() % 86400000u;
        h = (int)(t / 3600000u); m = (int)(t / 60000u % 60u);
        sec = (int)(t / 1000u % 60u); cs = (int)(t / 10u % 100u);
    } else {
        time_t now = time(NULL);
        struct tm *lt = localtime(&now);
        uint64_t ms = SDL_GetTicks();
        h = lt ? lt->tm_hour : 0; m = lt ? lt->tm_min : 0;
        sec = lt ? lt->tm_sec : 0; cs = (int)(ms / 10u % 100u);
    }
    rng_randomize(h, m, sec, cs);
    return (int)rng_below((uint32_t)music_count);
}

/* MIDI music: the disc's .MID files played through the vendored OPL3
   emulator (src/fmsynth.c, src/opl.cpp) on all platforms.  The synth renders
   into its own SDL audio stream at the chip's native rate; SDL resamples it
   for the device.  The stream callback runs on SDL's audio thread with the
   stream locked, so the main thread locks the stream around every synth
   call. */
#define MUSIC_GAIN 0.6f
static FmSynth *fm = NULL;
static SDL_AudioStream *fm_stream = NULL;
static int16_t fm_buf[2048 * 2];

static void synth_callback(void *userdata, SDL_AudioStream *stream, int additional, int total)
{
    (void)userdata;
    (void)total;
    if (!fm || music_paused)
        return;
    int frames = additional / (2 * (int)sizeof(int16_t));
    while (frames > 0) {
        int n = frames > 2048 ? 2048 : frames;
        fmsynth_render(fm, fm_buf, n);
        SDL_PutAudioStreamData(stream, fm_buf, n * 2 * (int)sizeof(int16_t));
        frames -= n;
    }
}

static bool synth_init(void)
{
    fm = fmsynth_create(NULL, 0);
    if (!fm)
        return false;
    SDL_AudioSpec spec = {SDL_AUDIO_S16, 2, OPL_RATE};
    fm_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, synth_callback, NULL);
    if (!fm_stream) {
        log_warn("cannot open music audio stream: %s", SDL_GetError());
        fmsynth_destroy(fm);
        fm = NULL;
        return false;
    }
    SDL_SetAudioStreamGain(fm_stream, MUSIC_GAIN);
    SDL_ResumeAudioStreamDevice(fm_stream);
    log_info("MIDI music enabled (OPL3 FM, Freedoom GENMIDI instruments)");
    return true;
}

static void synth_shutdown(void)
{
    if (fm_stream) {
        SDL_DestroyAudioStream(fm_stream);
        fm_stream = NULL;
    }
    fmsynth_destroy(fm);
    fm = NULL;
}

/* Drop audio already rendered but not yet played. */
static void synth_flush(void)
{
    if (fm_stream)
        SDL_ClearAudioStream(fm_stream);
}

static bool music_start_index(int idx)
{
    if (!fm || idx < 0 || idx >= music_count)
        return false;
    MidiSong song;
    char err[256];
    if (!midi_load_file(music_paths[idx], &song, err, sizeof(err))) {
        log_warn("music: %s: %s", music_paths[idx], err);
        return false;
    }
    SDL_LockAudioStream(fm_stream);
    fmsynth_play(fm, &song);
    SDL_UnlockAudioStream(fm_stream);
    music_current = idx;
    if (getenv("ABC_DEBUG"))
        log_info("music track: %s", music_paths[idx]);
    return true;
}

static void music_start_next(void)
{
    int idx = music_next_index();
    if (idx >= 0)
        music_start_index(idx);
}

bool audio_init(void)
{
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        log_warn("SDL audio unavailable: %s", SDL_GetError());
        return false;
    }
    if (!MIX_Init()) {
        log_warn("SDL_mixer unavailable: %s", SDL_GetError());
        return false;
    }
    mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, NULL);
    if (!mixer) {
        log_warn("cannot create mixer: %s (running silently)", SDL_GetError());
        MIX_Quit();
        return false;
    }
    for (int i = 0; i < AUDIO_TRACKS; i++)
        tracks[i] = MIX_CreateTrack(mixer);
    /* Output latency for the video clock (R4): the mixer renders one device
       buffer ahead of what is heard. */
    SDL_AudioSpec dev;
    int frames = 0;
    if (SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &dev, &frames) &&
        dev.freq > 0 && frames > 0)
        output_latency_ms = (int)((int64_t)frames * 1000 / dev.freq);
    log_info("audio output buffer %d frames (%d ms)", frames, output_latency_ms);
    audio_enabled = true;
    synth_init();
    return true;
}

void audio_shutdown(void)
{
    audio_music_stop();
    synth_shutdown();
    for (int i = 0; i < cache_count; i++) {
        free(cache[i].path);
        if (cache[i].audio)
            MIX_DestroyAudio(cache[i].audio);
    }
    free(cache);
    cache = NULL;
    cache_count = cache_cap = 0;
    if (mixer) {
        for (int i = 0; i < AUDIO_TRACKS; i++)
            if (tracks[i])
                MIX_DestroyTrack(tracks[i]);
        MIX_DestroyMixer(mixer);
        mixer = NULL;
    }
    if (audio_enabled) {
        MIX_Quit();
        audio_enabled = false;
    }
    free(music_sig);
    music_sig = NULL;
    music_paused = false;
    video_track = -1;
    video_active = false;
}

MIX_Audio *audio_load_file(const char *path)
{
    if (!audio_enabled || !path || !*path)
        return NULL;
    for (int i = 0; i < cache_count; i++)
        if (strcmp(cache[i].path, path) == 0)
            return cache[i].audio;
    MIX_Audio *a = NULL;
    if (str_iends(path, ".wav")) {
        /* Check the header before SDL_mixer sees the file (src/wav.c). */
        size_t len = 0;
        unsigned char *buf = read_file(path, &len);
        WavInfo info;
        char err[160];
        if (!buf || !wav_parse(buf, len, &info, err, sizeof(err))) {
            log_warn("cannot load audio %s: %s", path, buf ? err : "unreadable");
            free(buf);
            return NULL;
        }
        SDL_IOStream *io = SDL_IOFromConstMem(buf, len);
        a = io ? MIX_LoadAudio_IO(mixer, io, true, true) : NULL;
        free(buf);
    } else {
        a = MIX_LoadAudio(mixer, path, true);
    }
    if (!a) {
        log_warn("cannot load audio %s: %s", path, SDL_GetError());
        return NULL;
    }
    if (cache_count == cache_cap) {
        cache_cap = cache_cap ? cache_cap * 2 : 32;
        cache = xrealloc(cache, (size_t)cache_cap * sizeof(*cache));
    }
    cache[cache_count].path = xstrdup(path);
    cache[cache_count].audio = a;
    cache_count++;
    return a;
}

MIX_Audio *audio_load_mem(const void *data, int len)
{
    if (!audio_enabled || !data || len <= 0)
        return NULL;
    SDL_IOStream *io = SDL_IOFromConstMem(data, (size_t)len);
    if (!io)
        return NULL;
    MIX_Audio *a = MIX_LoadAudio_IO(mixer, io, true, true);
    if (!a)
        log_warn("cannot decode embedded audio: %s", SDL_GetError());
    return a;
}

void audio_free_mem(MIX_Audio *a)
{
    if (a)
        MIX_DestroyAudio(a);
}

void audio_play(MIX_Audio *a, float gain)
{
    if (!audio_enabled || !mixer || !a)
        return;
    if (video_active) {
        if (getenv("ABC_DEBUG"))
            log_info("audio cue blocked while video is playing");
        return;
    }
    if (gain <= 0.0f)
        gain = 1.0f;
    /* Only one spoken cue at a time.  The original uses several players, but
       the child should never hear the rules explanation and an item cue
       simultaneously; starting a new cue interrupts the previous one.
       MIDI playlists are managed separately and are not affected. */
    /* The original plays every cue with sndPlaySound (TWavePlayer,
       ABC.EXE 1010:2559/25ec): a new sound stops the one playing. */
    audio_stop_all();
    int pick = next_track;
    next_track = (next_track + 1) % AUDIO_TRACKS;
    if (!tracks[pick])
        return;
    if (getenv("ABC_DEBUG")) {
        SDL_AudioSpec spec;
        double dur = -1.0;
        if (MIX_GetAudioFormat(a, &spec) && spec.freq > 0)
            dur = (double)MIX_GetAudioDuration(a) / (double)spec.freq;
        log_info("audio cue (%.1f s), previous cue stopped", dur);
    }
    MIX_SetTrackGain(tracks[pick], gain);
    MIX_SetTrackAudio(tracks[pick], a);
    MIX_PlayTrack(tracks[pick], 0);
}

void audio_play_sfx(MIX_Audio *a, float gain)
{
    if (!audio_enabled || !mixer || !a)
        return;
    if (video_active) {
        if (getenv("ABC_DEBUG"))
            log_info("audio sfx blocked while video is playing");
        return;
    }
    if (gain <= 0.0f)
        gain = 1.0f;
    /* Non-speech effects (wrong-answer buzz, counters) may play on top of a
       spoken explanation.  Find an idle track; never stop the speech. */
    int pick = -1;
    for (int i = 0; i < AUDIO_TRACKS; i++) {
        int idx = (next_track + i) % AUDIO_TRACKS;
        if (tracks[idx] && MIX_GetTrackRemaining(tracks[idx]) <= 0) {
            pick = idx;
            break;
        }
    }
    if (pick < 0)
        pick = next_track;
    next_track = (pick + 1) % AUDIO_TRACKS;
    if (!tracks[pick])
        return;
    if (getenv("ABC_DEBUG"))
        log_info("audio sfx (overlaps speech)");
    MIX_SetTrackGain(tracks[pick], gain);
    MIX_SetTrackAudio(tracks[pick], a);
    MIX_PlayTrack(tracks[pick], 0);
}

void audio_play_video(MIX_Audio *a, float gain)
{
    if (!audio_enabled || !mixer)
        return;
    if (gain <= 0.0f)
        gain = 1.0f;
    /* Only the video is audible for its duration: pause the MIDI playlist as
       well as stopping WAV one-shots.  This also applies to a video without
       an audio stream: normal speech/SFX stay suppressed while it plays. */
    audio_music_pause();
    /* The video soundtrack is exclusive: stop the previous video and every
       one-shot, then reserve the audio mode until video_close. */
    if (video_active)
        audio_stop_video();
    audio_stop_all();
    video_track = -1;
    video_active = true;
    if (!a) {
        if (getenv("ABC_DEBUG"))
            log_info("video audio mode active (silent clip)");
        return;
    }
    int pick = next_track;
    next_track = (next_track + 1) % AUDIO_TRACKS;
    MIX_SetTrackGain(tracks[pick], gain);
    MIX_SetTrackAudio(tracks[pick], a);
    MIX_PlayTrack(tracks[pick], 0);
    video_track = pick;
    if (getenv("ABC_DEBUG"))
        log_info("video soundtrack active");
}

int64_t audio_video_position_ms(void)
{
    if (!audio_enabled || video_track < 0 || video_track >= AUDIO_TRACKS ||
        !tracks[video_track])
        return -1;
    MIX_Track *t = tracks[video_track];
    if (!MIX_TrackPlaying(t) && !MIX_TrackPaused(t))
        return -1;
    Sint64 frames = MIX_GetTrackPlaybackPosition(t);
    if (frames < 0)
        return -1;
    return (int64_t)MIX_TrackFramesToMS(t, frames);
}

int audio_output_latency_ms(void)
{
    return output_latency_ms;
}

void audio_pause_video(bool paused)
{
    if (!audio_enabled || video_track < 0 || video_track >= AUDIO_TRACKS ||
        !tracks[video_track])
        return;
    if (paused)
        MIX_PauseTrack(tracks[video_track]);
    else
        MIX_ResumeTrack(tracks[video_track]);
}

void audio_stop_video(void)
{
    if (video_track >= 0 && video_track < AUDIO_TRACKS && tracks[video_track])
        MIX_StopTrack(tracks[video_track], 0);
    video_track = -1;
    video_active = false;
}

void audio_stop_all(void)
{
    if (!audio_enabled)
        return;
    for (int i = 0; i < AUDIO_TRACKS; i++) {
        if (video_active && i == video_track)
            continue;
        if (tracks[i])
            MIX_StopTrack(tracks[i], 0);
    }
}

void audio_tick(void)
{
    if (!fm || music_paused || video_active || music_count <= 0)
        return;
    SDL_LockAudioStream(fm_stream);
    bool playing = fmsynth_playing(fm);
    SDL_UnlockAudioStream(fm_stream);
    if (!playing)
        music_start_next();
}

void audio_music_stop(void)
{
    if (fm) {
        SDL_LockAudioStream(fm_stream);
        fmsynth_stop(fm);
        SDL_UnlockAudioStream(fm_stream);
        synth_flush();
    }
    music_paused = false;
    music_current = -1;
    music_count = 0;
    for (int i = 0; i < MUSIC_MAX_TRACKS; i++) {
        free(music_paths[i]);
        music_paths[i] = NULL;
    }
    free(music_sig);
    music_sig = NULL;
}

void audio_music_pause(void)
{
    if (!fm || music_paused || music_count <= 0)
        return;
    /* The song keeps its position; held notes are released and audio not
       yet played is dropped, so the pause is immediate. */
    SDL_LockAudioStream(fm_stream);
    music_paused = true;
    fmsynth_all_notes_off(fm);
    SDL_UnlockAudioStream(fm_stream);
    synth_flush();
    log_info("music paused");
}

bool audio_music_resume(void)
{
    if (video_active)
        return false;
    if (!fm || !music_paused) {
        music_paused = false;
        return false;
    }
    SDL_LockAudioStream(fm_stream);
    music_paused = false;
    SDL_UnlockAudioStream(fm_stream);
    log_info("music resumed");
    return true;
}

const char *audio_music_signature(void)
{
    return music_sig;
}

void audio_music_play(const char *const *paths, int count, bool random_loop, const char *signature)
{
    if (!paths || count <= 0)
        return;
    if (video_active)
        return;
    if (music_sig && signature && strcmp(music_sig, signature) == 0) {
        if (music_paused)
            audio_music_resume();
        return;
    }
    if (fm) {
        SDL_LockAudioStream(fm_stream);
        fmsynth_stop(fm);
        music_paused = false;
        SDL_UnlockAudioStream(fm_stream);
        synth_flush();
    }
    music_paused = false;
    for (int i = 0; i < MUSIC_MAX_TRACKS; i++) {
        free(music_paths[i]);
        music_paths[i] = NULL;
    }
    music_count = count < MUSIC_MAX_TRACKS ? count : MUSIC_MAX_TRACKS;
    for (int i = 0; i < music_count; i++)
        music_paths[i] = xstrdup(paths[i]);
    music_current = -1;
    music_random_loop = random_loop;
    free(music_sig);
    music_sig = signature ? xstrdup(signature) : NULL;
    if (!fm)
        return;
    int idx = music_next_index();
    if (idx < 0 || !music_start_index(idx)) {
        log_warn("music: no playable MIDI track for %s", signature ? signature : "?");
        return;
    }
    log_info("music: %s (random=%d, %d tracks)", signature ? signature : "?",
             (int)random_loop, music_count);
}

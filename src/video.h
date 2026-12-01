#ifndef ABC_VIDEO_H
#define ABC_VIDEO_H

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct VideoPlayer VideoPlayer;

/* Open an AVI and decode its first frame. Returns NULL if the codec is not
   available or the file cannot be opened. Audio is decoded once and started
   together with the clip clock (unless the audio subsystem is disabled). */
VideoPlayer *video_open(SDL_Renderer *renderer, const char *path);

/* Advance playback to game time now_ms. Returns false once the clip has
   finished.  Clip time follows the soundtrack actually heard (R4,
   src/avclock.h). */
bool video_tick(VideoPlayer *v, uint64_t now_ms);

/* Freeze or continue the clip and its soundtrack (port pause). */
void video_set_paused(VideoPlayer *v, bool paused, uint64_t now_ms);

/* Clip time of the last tick, ms. */
double video_clip_time(const VideoPlayer *v);

/* Port addition: play an RGBA picture as a silent still clip lasting
   duration_ms.  The surface is copied; the caller keeps ownership. */
VideoPlayer *video_open_still(SDL_Renderer *renderer, SDL_Surface *picture,
                              uint64_t duration_ms);

/* Decode the first video frame of an AVI into a new RGBA32 surface, or
   NULL (no FFmpeg, missing file, unsupported codec). */
SDL_Surface *video_decode_first_frame(const char *path);

void video_render(VideoPlayer *v, SDL_Renderer *r, SDL_Rect dst);
void video_close(VideoPlayer *v);

int video_width(const VideoPlayer *v);
int video_height(const VideoPlayer *v);
bool video_has_audio(const VideoPlayer *v);

#endif

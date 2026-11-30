#ifndef ABC_VIEWER_H
#define ABC_VIEWER_H

#include <SDL3/SDL.h>

/* Viewer mode (abc-sdl --view [NAME]): shows any bitmap or animation of the
   disc by name, decoded by the port's own readers and drawn unkeyed, for
   checking decoders and explaining engine bugs (PORTING_GUIDELINES §3).

   NAME: a scene ("3046"), a component in it ("3046/rzecz") or a clip
   ("AVI/9_2.AVI"); none starts at the first scene.
   Keys: Left/Right previous/next bitmap, Up/Down or PgUp/PgDn previous/next
   scene, ',' '.' previous/next frame, Home/End first/last frame, Space
   play/pause frames, Esc quit.
   With `once`, draws the first view without presenting it and returns (the
   caller saves the render target, for --view NAME --out FILE.png).
   Returns a process exit status. */
int viewer_run(SDL_Window *window, SDL_Renderer *renderer, const char *data_root,
               const char *name, bool once);

#endif

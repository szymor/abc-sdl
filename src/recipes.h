#ifndef ABC_RECIPES_H
#define ABC_RECIPES_H

#include <SDL3/SDL.h>
#include <stdbool.h>

#include "video.h"

/* Port additions assembled at run time from the user's disc plus files the
   project ships in addon/ (docs/PLAN.md, "Port additions").  Nothing built
   here is ever written back to disk or packaged. */

/* True if `win_path` (e.g. "\\AVI\\46_2.AVI") is a clip the disc lacks but a
   recipe can build from the data and addon roots. */
bool recipe_has_clip(const char *data_root, const char *addon_root, const char *win_path);

/* Build and open that clip, or NULL if the recipe fails. */
VideoPlayer *recipe_open_clip(SDL_Renderer *renderer, const char *data_root,
                              const char *addon_root, const char *win_path);

/* Build the clip's picture (for tests and --shot).  Caller frees it. */
SDL_Surface *recipe_build_still(const char *data_root, const char *addon_root,
                                const char *win_path);

#endif

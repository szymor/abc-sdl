#ifndef ABC_FIXES_H
#define ABC_FIXES_H

#include <stdbool.h>

/* Port fixes: every deliberate change from the original's behaviour
   (owner decision, docs/PLAN.md: on by default, each switchable, plus an
   "original" profile that turns them all off for comparisons with the
   original, REPAIR_PLAN R5/R8).

   Each fix records what its "off" state is based on:
     data       a content anomaly of the disc, documented in abc-re
     observed   the original's behaviour as seen under Wine
     unverified the engine's behaviour without the fix; whether it matches
                the original is still to be confirmed (R3/R8) */

typedef enum {
    FIX_IGLO,              /* IGLO reachable: I arrows relinked, hotspot on the igloo */
    FIX_YETI_ARROWS,       /* YETI arrows and 2023 fallback hotspots inactive */
    FIX_REUSED_CLIPS,      /* words 6/135 do not play 9_2.AVI through their photo button */
    FIX_DUPLICATE_TAKE,    /* JAMNIK: a twice-named take loads its K/M sibling */
    FIX_VOICE_ALTERNATION, /* word title/object clicks alternate K and M takes */
    FIX_ENTRY_AUDIO,       /* word-arrow click WAV survives the scene change */
    FIX_TV_RELEASE,        /* TV media button released after playback */
    FIX_ONE_VOICE,         /* one spoken cue at a time; 250 ms pencil hover delay */
    FIX_RESET_RULES,       /* kReset speaks the rules cue instead of its hover phrase */
    FIX_PUZZLE_FEEDBACK,   /* placement click; congratulation only for the last piece */
    FIX_SOK,               /* SOK: only the three juice fruits count */
    FIX_FOKA,              /* FOKA: only the two letter-ball seals count */
    FIX_OWOCE,             /* OWOCE: each fruit uses its own voice sample */
    FIX_SZCZEGOLY,         /* Szczegoly: ellipse hit test and success cues */
    FIX_ZG1_CUE,           /* Zgadywanka 1: per-hotspot cue */
    FIX_ZG3_LEFT_FIRST,    /* Zgadywanka 3: left target must be chosen first */
    FIX_ZG_CUE_TIMING,     /* Zgadywanka 2-4: short cue per success, long one at the end */
    FIX_COLOUR_EDGES,      /* colouring also recolours anti-aliased line edges */
    FIX_MAZE_GOALS,        /* maze goal pictures are destinations, not buttons */
    FIX_NO_AUTO_RETURN,    /* a finished activity stays on screen */
    FIX_COUNT
} FixId;

typedef enum { FIX_BASIS_DATA, FIX_BASIS_OBSERVED, FIX_BASIS_UNVERIFIED } FixBasis;

bool fix_on(FixId id);
/* False for fixes whose original behaviour has no implementation yet; they
   stay on, also in the original profile. */
bool fix_switchable(FixId id);
void fix_set(FixId id, bool on);
/* All fixes off: the original's behaviour as far as it is known. */
void fixes_original_profile(void);
/* Apply "fix.<name>=0|1" lines from settings.ini. */
void fixes_load_settings(void);
/* Lookup by name ("iglo", "tv-release", ...); FIX_COUNT if unknown. */
FixId fix_by_name(const char *name);
const char *fix_name(FixId id);
const char *fix_summary(FixId id);
FixBasis fix_basis(FixId id);
/* Print the table (name, state, basis, summary) to stdout. */
void fixes_list(void);

#endif

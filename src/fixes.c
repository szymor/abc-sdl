#include "fixes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "settings.h"
#include "util.h"

typedef struct {
    const char *name;
    FixBasis basis;
    const char *summary;
    bool no_off_path;   /* the original behaviour is not implemented yet */
} FixInfo;

static const FixInfo kFixes[FIX_COUNT] = {
    [FIX_IGLO] = {"iglo", FIX_BASIS_DATA,
                  "IGLO (3046) reachable: I word arrows relinked through it, hotspot on the igloo"},
    [FIX_YETI_ARROWS] = {"yeti-arrows", FIX_BASIS_DATA,
                         "YETI's arrows (pointing at 3135 itself) and 2023's fallback hotspots inactive"},
    [FIX_REUSED_CLIPS] = {"reused-clips", FIX_BASIS_DATA,
                          "words 6 and 135 do not play the ladybird 9_2.AVI as their photo"},
    [FIX_DUPLICATE_TAKE] = {"duplicate-take", FIX_BASIS_DATA,
                            "JAMNIK names one take twice: load the K/M sibling as the other"},
    [FIX_VOICE_ALTERNATION] = {"voice-alternation", FIX_BASIS_UNVERIFIED,
                               "word title/object clicks alternate the K and M recordings"},
    [FIX_ENTRY_AUDIO] = {"entry-audio", FIX_BASIS_UNVERIFIED,
                         "a word arrow's recording is not cut by the scene change (letter objects keep theirs in the original too)"},
    [FIX_TV_RELEASE] = {"tv-release", FIX_BASIS_OBSERVED,
                        "TV media button released when its clip ends (the original keeps it pressed)"},
    [FIX_ONE_VOICE] = {"one-voice", FIX_BASIS_UNVERIFIED,
                       "one spoken cue at a time; pencil hover cue after 250 ms"},
    [FIX_RESET_RULES] = {"reset-rules", FIX_BASIS_UNVERIFIED,
                         "kReset speaks the rules cue instead of its own hover phrase"},
    [FIX_PUZZLE_FEEDBACK] = {"puzzle-feedback", FIX_BASIS_UNVERIFIED,
                             "puzzle: placement click per piece, congratulation only at the end"},
    [FIX_SOK] = {"sok", FIX_BASIS_UNVERIFIED, "SOK: only the three juice fruits count"},
    [FIX_FOKA] = {"foka", FIX_BASIS_UNVERIFIED, "FOKA: only the two letter-ball seals count"},
    [FIX_OWOCE] = {"owoce", FIX_BASIS_UNVERIFIED, "OWOCE: each fruit says its own sample"},
    [FIX_SZCZEGOLY] = {"szczegoly", FIX_BASIS_UNVERIFIED,
                       "spot the difference: ellipse hit test and success cues"},
    [FIX_ZG1_CUE] = {"zg1-cue", FIX_BASIS_UNVERIFIED, "Zgadywanka 1: cue per hotspot"},
    [FIX_ZG3_LEFT_FIRST] = {"zg3-left-first", FIX_BASIS_UNVERIFIED,
                            "Zgadywanka 3: the left target is chosen first", true},
    [FIX_ZG_CUE_TIMING] = {"zg-cue-timing", FIX_BASIS_UNVERIFIED,
                           "Zgadywanka 2-4: short cue per success, long message only at the end"},
    [FIX_COLOUR_EDGES] = {"colour-edges", FIX_BASIS_UNVERIFIED,
                          "colouring also recolours the anti-aliased halo of lines"},
    [FIX_MAZE_GOALS] = {"maze-goals", FIX_BASIS_UNVERIFIED,
                        "maze goal pictures are destinations, not buttons"},
    [FIX_NO_AUTO_RETURN] = {"no-auto-return", FIX_BASIS_UNVERIFIED,
                            "a finished activity stays on screen instead of returning"},
};

static bool state[FIX_COUNT];
static bool initialised = false;

static void init(void)
{
    if (initialised)
        return;
    for (int i = 0; i < FIX_COUNT; i++)
        state[i] = true;   /* owner decision: port fixes on by default */
    initialised = true;
}

bool fix_on(FixId id)
{
    init();
    return id >= 0 && id < FIX_COUNT && state[id];
}

bool fix_switchable(FixId id)
{
    return id >= 0 && id < FIX_COUNT && !kFixes[id].no_off_path;
}

void fix_set(FixId id, bool on)
{
    init();
    if (id < 0 || id >= FIX_COUNT)
        return;
    if (!on && kFixes[id].no_off_path) {
        log_warn("port fix %s has no off path yet; it stays on", kFixes[id].name);
        return;
    }
    state[id] = on;
}

void fixes_original_profile(void)
{
    init();
    for (int i = 0; i < FIX_COUNT; i++)
        if (!kFixes[i].no_off_path)
            state[i] = false;
    for (int i = 0; i < FIX_COUNT; i++)
        if (kFixes[i].no_off_path)
            log_warn("original profile: port fix %s stays on (no off path yet)", kFixes[i].name);
}

void fixes_load_settings(void)
{
    init();
    for (int i = 0; i < FIX_COUNT; i++) {
        char key[64];
        snprintf(key, sizeof(key), "fix.%s", kFixes[i].name);
        const char *v = settings_get(key);
        if (v)
            fix_set((FixId)i, strcmp(v, "0") != 0 && strcmp(v, "off") != 0);
    }
}

FixId fix_by_name(const char *name)
{
    for (int i = 0; i < FIX_COUNT; i++)
        if (str_ieq(name, kFixes[i].name))
            return (FixId)i;
    return FIX_COUNT;
}

const char *fix_name(FixId id)
{
    return id >= 0 && id < FIX_COUNT ? kFixes[id].name : "?";
}

const char *fix_summary(FixId id)
{
    return id >= 0 && id < FIX_COUNT ? kFixes[id].summary : "?";
}

FixBasis fix_basis(FixId id)
{
    return id >= 0 && id < FIX_COUNT ? kFixes[id].basis : FIX_BASIS_UNVERIFIED;
}

void fixes_list(void)
{
    static const char *basis[] = {"data", "observed", "unverified"};
    init();
    for (int i = 0; i < FIX_COUNT; i++)
        printf("%-18s %-3s  off-state: %-10s  %s%s\n", kFixes[i].name, state[i] ? "on" : "off",
               kFixes[i].no_off_path ? "none yet" : basis[kFixes[i].basis], kFixes[i].summary,
               kFixes[i].no_off_path ? " (cannot be turned off yet)" : "");
}

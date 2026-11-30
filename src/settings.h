#ifndef ABC_SETTINGS_H
#define ABC_SETTINGS_H

/* Port addition: a small "key=value" settings file, settings.ini in
   SDL_GetPrefPath("abc-sdl", "abc-sdl").  The original kept its data path in
   ABC.INI (Glowny=); the port remembers the user's choice here instead. */

/* Value of `key`, or NULL.  The string stays valid until the next set. */
const char *settings_get(const char *key);
/* Store `key` (NULL value removes it) and write the file at once. */
void settings_set(const char *key, const char *value);
/* Full path of the settings file (for messages), or NULL. */
const char *settings_path(void);

#endif

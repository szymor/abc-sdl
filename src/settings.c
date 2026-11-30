#include "settings.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

#define MAX_KEYS 32

static struct {
    char *key, *value;
} entries[MAX_KEYS];
static int nentries = -1;   /* -1: not loaded yet */
static char *file_path = NULL;

const char *settings_path(void)
{
    if (!file_path) {
        char *dir = SDL_GetPrefPath("abc-sdl", "abc-sdl");
        if (!dir)
            return NULL;
        file_path = path_join(dir, "settings.ini");
        SDL_free(dir);
    }
    return file_path;
}

static void load(void)
{
    if (nentries >= 0)
        return;
    nentries = 0;
    const char *path = settings_path();
    size_t len = 0;
    char *data = path ? (char *)read_file(path, &len) : NULL;
    if (!data)
        return;
    char *line = data;
    while (line && *line && nentries < MAX_KEYS) {
        char *next = strpbrk(line, "\r\n");
        if (next)
            *next++ = 0;
        char *eq = strchr(line, '=');
        if (eq && line[0] != '#' && line[0] != ';') {
            *eq = 0;
            entries[nentries].key = xstrdup(line);
            entries[nentries].value = xstrdup(eq + 1);
            nentries++;
        }
        while (next && (*next == '\r' || *next == '\n'))
            next++;
        line = next;
    }
    free(data);
}

const char *settings_get(const char *key)
{
    load();
    for (int i = 0; i < nentries; i++)
        if (strcmp(entries[i].key, key) == 0)
            return entries[i].value;
    return NULL;
}

void settings_set(const char *key, const char *value)
{
    load();
    int i = 0;
    while (i < nentries && strcmp(entries[i].key, key) != 0)
        i++;
    if (i < nentries) {
        free(entries[i].value);
        if (value) {
            entries[i].value = xstrdup(value);
        } else {
            free(entries[i].key);
            entries[i] = entries[--nentries];
        }
    } else if (value && nentries < MAX_KEYS) {
        entries[nentries].key = xstrdup(key);
        entries[nentries].value = xstrdup(value);
        nentries++;
    }
    const char *path = settings_path();
    if (!path)
        return;
    size_t cap = 64;
    for (int k = 0; k < nentries; k++)
        cap += strlen(entries[k].key) + strlen(entries[k].value) + 2;
    char *buf = xmalloc(cap);
    size_t o = (size_t)snprintf(buf, cap, "# abc-sdl settings\n");
    for (int k = 0; k < nentries; k++)
        o += (size_t)snprintf(buf + o, cap - o, "%s=%s\n", entries[k].key, entries[k].value);
    if (write_file(path, buf, o) != 0)
        log_warn("cannot write %s", path);
    free(buf);
}

#include "dfm.h"
#include "util.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Delphi binary form stream ("TPF0"), as written by Delphi 1's
   TWriter.WriteComponent:
     "TPF0", then a component: ShortString class, ShortString name,
     properties until an empty name, children until a zero byte.
   A property is ShortString name + value; the value starts with a Delphi 1
   TValueType byte: 0 vaNull, 1 vaList (values until vaNull), 2 vaInt8,
   3 vaInt16, 4 vaInt32, 5 vaExtended (80-bit), 6 vaString, 7 vaIdent,
   8 vaFalse, 9 vaTrue, 10 vaBinary (u32 length + bytes), 11 vaSet
   (identifiers until an empty one).  Later Delphi versions added more types
   (12 vaLString onwards); none occurs on the disc, and any is rejected.
   The disc's FRM files are TPF0 records separated by zero bytes. */

#define MAX_DEPTH 64

typedef struct {
    const unsigned char *b;
    size_t len;
    size_t i;
    bool failed;
    char *err;
    size_t errlen;
} Reader;

static void fail(Reader *r, const char *fmt, ...)
{
    if (r->failed)
        return;
    r->failed = true;
    if (!r->err || !r->errlen)
        return;
    char msg[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    snprintf(r->err, r->errlen, "offset %zu: %s", r->i, msg);
}

/* Pointer to the next n bytes, or NULL (and a failure) if they are not all
   there. */
static const unsigned char *take(Reader *r, size_t n, const char *what)
{
    if (r->failed)
        return NULL;
    if (n > r->len - r->i) {
        fail(r, "%s needs %zu bytes, only %zu left", what, n, r->len - r->i);
        return NULL;
    }
    const unsigned char *p = r->b + r->i;
    r->i += n;
    return p;
}

static unsigned ru8(Reader *r, const char *what)
{
    const unsigned char *p = take(r, 1, what);
    return p ? p[0] : 0;
}

static int32_t ri32(Reader *r, const char *what)
{
    const unsigned char *p = take(r, 4, what);
    if (!p)
        return 0;
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
                     ((uint32_t)p[3] << 24));
}

/* Copy n bytes into a NUL-terminated heap buffer. */
static char *rbytes(Reader *r, size_t n, const char *what)
{
    const unsigned char *p = take(r, n, what);
    char *s = xmalloc(n + 1);
    if (p)
        memcpy(s, p, n);
    else
        n = 0;
    s[n] = 0;
    return s;
}

static char *rshortstring(Reader *r, int *len_out)
{
    unsigned n = ru8(r, "string length");
    char *s = rbytes(r, n, "string");
    if (len_out)
        *len_out = r->failed ? 0 : (int)n;
    return s;
}

static double ext80(const unsigned char *p)
{
    uint64_t m = 0;
    for (int k = 7; k >= 0; k--)
        m = (m << 8) | p[k];
    unsigned se = (unsigned)p[8] | ((unsigned)p[9] << 8);
    int sign = (se & 0x8000) ? -1 : 1;
    int exp = se & 0x7fff;
    if (exp == 0 && m == 0)
        return 0.0;
    if (exp == 0x7fff)
        return sign * HUGE_VAL;
    return sign * (double)m * pow(2.0, (double)(exp - 16383 - 63));
}

static void value_free(DfmValue *v);

static void value_init(DfmValue *v, DfmType t, int wire)
{
    memset(v, 0, sizeof(*v));
    v->type = t;
    v->wire = wire;
}

static void read_value(Reader *r, DfmValue *out, int depth);

static void push_item(DfmValue *out, int *cap, const DfmValue *item)
{
    if (out->count == *cap) {
        *cap = *cap ? *cap * 2 : 8;
        out->items = xrealloc(out->items, (size_t)*cap * sizeof(*out->items));
    }
    out->items[out->count++] = *item;
}

static void read_props(Reader *r, DfmProp **props_out, int *count_out, int depth)
{
    DfmProp *props = NULL;
    int n = 0, cap = 0;
    while (!r->failed) {
        char *name = rshortstring(r, NULL);
        if (!name[0]) {
            free(name);
            break;
        }
        if (n == cap) {
            cap = cap ? cap * 2 : 8;
            props = xrealloc(props, (size_t)cap * sizeof(*props));
        }
        props[n].name = name;
        read_value(r, &props[n].v, depth + 1);
        n++;
    }
    *props_out = props;
    *count_out = n;
}

static void read_value(Reader *r, DfmValue *out, int depth)
{
    size_t start = r->i;
    unsigned t = ru8(r, "value type");
    value_init(out, DFM_NULL, (int)t);
    if (r->failed)
        return;
    if (depth > MAX_DEPTH) {
        fail(r, "values nested deeper than %d", MAX_DEPTH);
        return;
    }
    switch (t) {
    case 0:
        return;
    case 1: {
        out->type = DFM_LIST;
        int cap = 0;
        while (!r->failed) {
            DfmValue v;
            read_value(r, &v, depth + 1);
            if (v.type == DFM_NULL && v.wire == 0)
                break;
            push_item(out, &cap, &v);
        }
        return;
    }
    case 2: {
        const unsigned char *p = take(r, 1, "vaInt8");
        out->type = DFM_INT;
        out->i = p ? (int8_t)p[0] : 0;
        return;
    }
    case 3: {
        const unsigned char *p = take(r, 2, "vaInt16");
        out->type = DFM_INT;
        out->i = p ? (int16_t)(p[0] | (p[1] << 8)) : 0;
        return;
    }
    case 4:
        out->type = DFM_INT;
        out->i = ri32(r, "vaInt32");
        return;
    case 5: {
        const unsigned char *p = take(r, 10, "vaExtended");
        out->type = DFM_FLOAT;
        out->f = p ? ext80(p) : 0.0;
        return;
    }
    case 6:
    case 7:
        out->type = DFM_STR;
        out->s = rshortstring(r, &out->s_len);
        return;
    case 8:
    case 9:
        out->type = DFM_BOOL;
        out->i = t == 9;
        return;
    case 10: {
        int32_t n = ri32(r, "vaBinary length");
        if (n < 0) {
            fail(r, "negative vaBinary length %d", n);
            return;
        }
        out->type = DFM_BIN;
        out->bin = (unsigned char *)rbytes(r, (size_t)n, "vaBinary data");
        out->bin_len = r->failed ? 0 : n;
        return;
    }
    case 11: {
        out->type = DFM_SET;
        int cap = 0;
        while (!r->failed) {
            DfmValue v;
            value_init(&v, DFM_STR, 7);
            v.s = rshortstring(r, &v.s_len);
            if (!v.s[0]) {
                free(v.s);
                break;
            }
            push_item(out, &cap, &v);
        }
        return;
    }
    default:
        r->i = start;
        fail(r, "value type %u is not a Delphi 1 TValueType (0-11)", t);
        return;
    }
}

static void props_free(DfmProp *props, int n)
{
    for (int k = 0; k < n; k++) {
        free(props[k].name);
        value_free(&props[k].v);
    }
    free(props);
}

static void value_free(DfmValue *v)
{
    if (!v)
        return;
    free(v->s);
    free(v->bin);
    for (int k = 0; k < v->count; k++)
        value_free(&v->items[k]);
    free(v->items);
    memset(v, 0, sizeof(*v));
}

static void component_free(DfmComponent *c);

static DfmComponent *read_component(Reader *r, int depth)
{
    DfmComponent *c = xcalloc(1, sizeof(*c));
    if (depth > MAX_DEPTH) {
        fail(r, "components nested deeper than %d", MAX_DEPTH);
        return c;
    }
    c->cls = rshortstring(r, NULL);
    c->name = rshortstring(r, NULL);
    read_props(r, &c->props, &c->nprops, depth);
    int cap = 0;
    while (!r->failed) {
        if (r->i >= r->len) {
            fail(r, "component %s ends without its child list terminator", c->name);
            break;
        }
        if (r->b[r->i] == 0) {
            r->i++;
            break;
        }
        if (c->nchildren == cap) {
            cap = cap ? cap * 2 : 4;
            c->children = xrealloc(c->children, (size_t)cap * sizeof(*c->children));
        }
        c->children[c->nchildren++] = read_component(r, depth + 1);
    }
    return c;
}

static void component_free(DfmComponent *c)
{
    if (!c)
        return;
    free(c->cls);
    free(c->name);
    props_free(c->props, c->nprops);
    for (int k = 0; k < c->nchildren; k++)
        component_free(c->children[k]);
    free(c->children);
    free(c);
}

DfmComponent **dfm_parse_checked(const unsigned char *data, size_t len, int *count_out,
                                 char *err, size_t errlen)
{
    DfmComponent **recs = NULL;
    int n = 0, cap = 0;
    Reader r = {data, len, 0, false, err, errlen};
    if (err && errlen)
        err[0] = 0;
    while (r.i < len && !r.failed) {
        if (data[r.i] == 0) {
            r.i++;
            continue;
        }
        if (len - r.i < 4 || memcmp(data + r.i, "TPF0", 4) != 0) {
            fail(&r, "expected a TPF0 record, found byte %02X", data[r.i]);
            break;
        }
        r.i += 4;
        DfmComponent *c = read_component(&r, 0);
        if (n == cap) {
            cap = cap ? cap * 2 : 8;
            recs = xrealloc(recs, (size_t)cap * sizeof(*recs));
        }
        recs[n++] = c;
    }
    if (!r.failed && n == 0)
        fail(&r, "no TPF0 records");
    if (r.failed) {
        dfm_free(recs, n);
        *count_out = 0;
        return NULL;
    }
    *count_out = n;
    return recs;
}

DfmComponent **dfm_parse(const unsigned char *data, size_t len, int *count_out)
{
    char err[256];
    DfmComponent **recs = dfm_parse_checked(data, len, count_out, err, sizeof(err));
    if (!recs)
        log_warn("DFM: %s", err);
    return recs;
}

void dfm_free(DfmComponent **recs, int count)
{
    if (!recs)
        return;
    for (int k = 0; k < count; k++)
        component_free(recs[k]);
    free(recs);
}

DfmValue *dfm_prop(const DfmComponent *c, const char *name)
{
    if (!c)
        return NULL;
    for (int k = 0; k < c->nprops; k++)
        if (strcmp(c->props[k].name, name) == 0)
            return (DfmValue *)&c->props[k].v;
    return NULL;
}

long long dfm_int(const DfmComponent *c, const char *name, long long def)
{
    DfmValue *v = dfm_prop(c, name);
    if (!v)
        return def;
    if (v->type == DFM_INT || v->type == DFM_BOOL)
        return v->i;
    if (v->type == DFM_FLOAT)
        return (long long)v->f;
    return def;
}

bool dfm_bool(const DfmComponent *c, const char *name, bool def)
{
    DfmValue *v = dfm_prop(c, name);
    if (!v)
        return def;
    if (v->type == DFM_BOOL || v->type == DFM_INT)
        return v->i != 0;
    return def;
}

const char *dfm_str(const DfmComponent *c, const char *name, const char *def)
{
    DfmValue *v = dfm_prop(c, name);
    if (!v || v->type != DFM_STR)
        return def;
    return v->s;
}

bool dfm_has(const DfmValue *v, const char *s)
{
    if (!v || (v->type != DFM_SET && v->type != DFM_LIST))
        return false;
    for (int k = 0; k < v->count; k++)
        if (v->items[k].type == DFM_STR && strcmp(v->items[k].s, s) == 0)
            return true;
    return false;
}

#include "studio.h"

#include <assert.h>
#include <string.h>

int cq_priv_favorites_write(const CqFavorites *items, const char *path,
                            int replace)
{
    if (items->count < 1 || items->count > CQ_MAX_RECENT)
        return CQ_INVALID;
    CqWriter out;
    int status = cq_priv_writer_open(&out, path, replace);
    if (status < 0)
        return status;
    cq_priv_print(&out, "calque-favorites=1\ncount=%d\n", items->count);
    for (int i = 0; i < items->count; ++i) {
        const CqPreset *p = &items->items[i];
        assert(p->profile >= 0 && p->profile <= 8);
        assert(p->colors > 0 && p->colors <= CQ_PIXELS);
        cq_priv_print(&out, "profile=%d\ntones=%d\nname=%s\n", p->profile,
                      p->colors, p->name);
        cq_priv_settings_store(&out, &p->opts);
        cq_priv_text(&out, "end\n");
    }
    return cq_priv_writer_close(&out);
}

static int entry(FILE *file, char *line, const char *prefix)
{
    int status = cq_priv_settings_line(file, line);
    if (status < 0)
        return status;
    size_t n = strlen(prefix);
    if (!status || strncmp(line, prefix, n))
        return CQ_CORRUPT;
    return CQ_OK;
}

static int number(FILE *file, const char *prefix, int maximum)
{
    char line[CQ_PATH];
    int status = entry(file, line, prefix);
    if (status < 0)
        return status;
    return cq_priv_number_parse(line + strlen(prefix), maximum);
}

static int read_preset(FILE *file, CqPreset *p)
{
    p->profile = number(file, "profile=", 8);
    if (p->profile < 0)
        return p->profile;
    p->colors = number(file, "tones=", CQ_PIXELS);
    if (p->colors <= 0)
        return p->colors < 0 ? p->colors : CQ_INVALID;
    char line[CQ_PATH];
    int status = entry(file, line, "name=");
    if (status < 0)
        return status;
    const char *name = line + 5;
    size_t n = strlen(name);
    if (n >= sizeof(p->name))
        return CQ_LIMIT;
    for (size_t i = 0; i < n;) {
        int length;
        int code = cq_priv_utf8(name + i, &length);
        if (code < 32 || code == 127 || code == 0xfffd)
            return CQ_CORRUPT;
        i += (size_t)length;
    }
    (void)memcpy(p->name, name, n + 1);
    cq_priv_options_init(&p->opts);
    return cq_priv_settings_scan(file, &p->opts, 1);
}

static int read_list(FILE *file, CqFavorites *list)
{
    char line[CQ_PATH];
    int status = cq_priv_settings_line(file, line);
    if (status < 0)
        return status;
    if (!status || strcmp(line, "calque-favorites=1"))
        return CQ_FORMAT;
    int count = number(file, "count=", CQ_MAX_RECENT);
    if (count < 1)
        return count < 0 ? count : CQ_INVALID;
    for (int i = 0; i < count; ++i) {
        status = read_preset(file, list->items + i);
        if (status < 0)
            return status;
    }
    status = cq_priv_settings_line(file, line);
    if (status)
        return status < 0 ? status : CQ_CORRUPT;
    list->count = count;
    return CQ_OK;
}

int cq_priv_favorites_read(CqFavorites *items, const char *path)
{
    FILE *file = cq_priv_input_open(path);
    if (!file)
        return CQ_IO;
    /* A truncated library must never replace the in-memory list. */
    CqFavorites list = {0};
    int status = read_list(file, &list);
    status = cq_priv_input_close(file, status);
    if (status == CQ_OK)
        *items = list;
    return status;
}

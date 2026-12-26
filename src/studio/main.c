#include "studio.h"

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#endif

enum { CQ_MAX_ARGUMENTS = 7 };

typedef struct CqLaunch {
    const char *args[CQ_MAX_ARGUMENTS];
    int count;
} CqLaunch;

typedef struct CqStartup {
    const char *theme;
    const char *language;
    const char *capture;
    const char *input;
    int hidden;
} CqStartup;

static int config_path(char *path, const char *name, int create)
{
    char dir[CQ_PATH];
#ifdef _WIN32
    (void)create;
    wchar_t folder[CQ_PATH];
    DWORD size = GetEnvironmentVariableW(L"APPDATA", folder, CQ_PATH);
    if (!size || size >= CQ_PATH)
        return CQ_IO;
    int n = WideCharToMultiByte(CP_UTF8, 0, folder, -1, dir, CQ_PATH, NULL,
                                NULL);
    if (n <= 0)
        return CQ_LIMIT;
    int length = snprintf(path, CQ_PATH, "%s\\calque-%s.txt", dir, name);
#else
    const char *home = getenv("HOME");
#ifdef __APPLE__
    const char *suffix = "/Library/Preferences";
#else
    const char *config = getenv("XDG_CONFIG_HOME");
    const char *suffix = "/.config";
    if (config && config[0] == '/') {
        home = config;
        suffix = "";
    }
#endif
    if (!home || home[0] != '/')
        return CQ_IO;
    int n = snprintf(dir, CQ_PATH, "%s%s", home, suffix);
    if (n <= 0 || n >= CQ_PATH)
        return CQ_LIMIT;
    if (create && mkdir(dir, 0700) && errno != EEXIST)
        return CQ_IO;
    int length = snprintf(path, CQ_PATH, "%s/calque-%s.txt", dir, name);
#endif
    return length > 0 && length < CQ_PATH ? CQ_OK : CQ_LIMIT;
}

static int read_preference(const char *name, char *out)
{
    char path[CQ_PATH];
    if (config_path(path, name, 0) < 0)
        return 0;
    /* The largest preference is a CQ_PATH - 1 byte path plus a newline. */
    char line[CQ_PATH + 1];
    int len_bytes = cq_priv_read_text(path, line, sizeof line);
    if (len_bytes < 2 || line[len_bytes - 1] != '\n')
        return 0;
    line[len_bytes - 1] = '\0';
    if (strcspn(line, "\r\n") != (size_t)len_bytes - 1)
        return 0;
    memcpy(out, line, (size_t)len_bytes);
    return 1;
}

static int save_preference(const char *name, const char *value)
{
    char path[CQ_PATH];
    int status = config_path(path, name, 1);
    if (status < 0)
        return status;
    CqWriter out;
    status = cq_priv_writer_open(&out, path, 1);
    if (status < 0)
        return status;
    cq_priv_text(&out, value);
    cq_priv_text(&out, "\n");
    return cq_priv_writer_close(&out);
}

static int parse(const CqLaunch *launch, CqStartup *start)
{
    int i = 0;
    int n = launch->count;
    while (i < n) {
        const char *arg = launch->args[i];
        if (!strcmp(arg, "--theme") && !start->theme && i + 1 < n) {
            start->theme = launch->args[i + 1];
            if (strcmp(start->theme, "light") && strcmp(start->theme, "dark"))
                return CQ_INVALID;
        } else if (!strcmp(arg, "--lang") && !start->language && i + 1 < n) {
            start->language = launch->args[i + 1];
        } else {
            break;
        }
        i += 2;
    }
    if (i < n && !strcmp(launch->args[i], "--screenshot")) {
        if (i + 1 >= n)
            return CQ_INVALID;
        start->capture = launch->args[i + 1];
        i += 2;
    } else if (i < n && !strcmp(launch->args[i], "--smoke")) {
        start->hidden = 1;
        ++i;
    }
    if (i < n) {
        const char *path = launch->args[i];
        if (!strncmp(path, "--", 2) && strcmp(path, "--demo"))
            return CQ_INVALID;
        start->input = path;
        ++i;
    }
    return i == n ? CQ_OK : CQ_INVALID;
}

static int apply_settings(CqStudio *s, const CqStartup *start, int remember)
{
    char saved[CQ_PATH];
    const char *theme = start->theme;
    if (remember && !theme && read_preference("theme", saved))
        theme = saved;
    s->canvas.theme = cq_priv_theme(theme && !strcmp(theme, "light"));
    if (start->language)
        return cq_priv_studio_language(s, start->language);
    if (remember && read_preference("language", saved)) {
        int status = cq_priv_studio_language(s, saved);
        if (status < 0) {
            s->modal = CQ_NO_MODAL;
            cq_priv_notice(s, cq_priv_tr(s, CQ_MSG_LANGUAGE_LOAD_ERROR));
        }
    }
    return CQ_OK;
}

static void save_settings(const CqStudio *s, const CqStartup *start, int light,
                          unsigned revision)
{
    if (!start->theme && s->canvas.theme->light != light) {
        const char *value = s->canvas.theme->light ? "light" : "dark";
        if (save_preference("theme", value) < 0)
            (void)fprintf(stderr, "%s\n",
                          cq_priv_tr(s, CQ_MSG_THEME_SAVE_ERROR));
    }
    if (!start->language && s->language_revision != revision &&
        save_preference("language", s->language_path) < 0)
        (void)fprintf(stderr, "Calque — %s\n",
                      cq_priv_tr(s, CQ_MSG_LANGUAGE_SAVED_ERROR));
}

static int run(CqStudio *s, const CqStartup *start)
{
    int remember = !start->capture && !start->hidden;
    int status = apply_settings(s, start, remember);
    if (status < 0)
        return status;
    int light = s->canvas.theme->light;
    unsigned revision = s->language_revision;
    const char *path = start->input;
    int example = path ? !strcmp(path, "--demo") : start->hidden;
    status = cq_priv_startup(s, example ? NULL : path);
    if (!status && example)
        status = cq_priv_open(s, NULL);
    if (status < 0 && remember && s->canvas.image) {
        cq_priv_error(s, status);
        status = CQ_OK;
    }
    if (status == CQ_OK) {
        if (start->capture)
            status = cq_priv_capture(s, start->capture);
        else
            status = cq_priv_platform(s, start->hidden);
    }
    if (remember)
        save_settings(s, start, light, revision);
    return status;
}

static int finish(int code)
{
    if (code == CQ_OK)
        return EXIT_SUCCESS;
    (void)fprintf(stderr, "Calque — %s\n", cq_message(code));
    return EXIT_FAILURE;
}

static int execute(const CqLaunch *launch)
{
    assert(launch && launch->count >= 0);
    assert(launch->count <= CQ_MAX_ARGUMENTS);
    CqStartup start = {0};
    int status = parse(launch, &start);
    if (status < 0)
        return finish(status);
    CqStudio *s = cq_priv_studio_alloc(&status);
    if (!s)
        return finish(status);
    status = run(s, &start);
    if (status < 0) {
        const char *text = s->modal == CQ_ERROR_MODAL && s->message[0] ?
                               s->message :
                               cq_priv_status_text(&s->language, status);
        (void)fprintf(stderr, "Calque — %s\n", text);
    }
    cq_priv_studio_free(&s);
    return status < 0 ? EXIT_FAILURE : EXIT_SUCCESS;
}

#ifdef _WIN32
int wmain(int argc, wchar_t *argv[])
{
    if (argc < 1 || argc > CQ_MAX_ARGUMENTS + 1)
        return finish(CQ_INVALID);
    char paths[CQ_MAX_ARGUMENTS][CQ_PATH];
    CqLaunch launch = {.count = argc - 1};
    for (int i = 0; i < launch.count; ++i) {
        int n = WideCharToMultiByte(CP_UTF8, 0, argv[i + 1], -1, paths[i],
                                    CQ_PATH, NULL, NULL);
        if (n <= 0)
            return finish(CQ_LIMIT);
        launch.args[i] = paths[i];
    }
    return execute(&launch);
}
#else
int main(int argc, char *argv[])
{
    if (argc > CQ_MAX_ARGUMENTS + 1)
        return finish(CQ_INVALID);
    CqLaunch launch = {.count = argc > 0 ? argc - 1 : 0};
    for (int i = 0; i < launch.count; ++i)
        launch.args[i] = argv[i + 1];
    return execute(&launch);
}
#endif

#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "app.h"

#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(__FreeBSD__)
#include <sys/types.h>
#include <sys/sysctl.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

int cq_priv_executable(char *path)
{
#if defined(_WIN32)
    wchar_t file[CQ_PATH];
    DWORD n = GetModuleFileNameW(NULL, file, CQ_PATH);
    if (!n || n >= CQ_PATH)
        return 0;
    return WideCharToMultiByte(CP_UTF8, 0, file, -1, path, CQ_PATH, NULL,
                               NULL) > 0;
#elif defined(__APPLE__)
    uint32_t size = CQ_PATH;
    return _NSGetExecutablePath(path, &size) == 0;
#elif defined(__FreeBSD__)
    int name[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1};
    size_t size = CQ_PATH;
    return !sysctl(name, 4, path, &size, NULL, 0) && size && !path[size - 1];
#elif defined(__linux__)
    ssize_t n = readlink("/proc/self/exe", path, CQ_PATH);
    if (n <= 0 || n >= CQ_PATH)
        return 0;
    path[n] = '\0';
    return 1;
#else
    (void)path;
    return 0;
#endif
}

static CqImage *nearby(char *path, int *status)
{
    static const char *const files[] = {
#ifdef __APPLE__
        "../Resources/tiger.png",
#endif
        "examples/tiger.png", "../examples/tiger.png"};
    size_t base = strlen(path);
    while (base && path[base - 1] != '/' && path[base - 1] != '\\')
        --base;
    for (size_t i = 0; i < sizeof(files) / sizeof(*files); ++i) {
        size_t length = strlen(files[i]) + 1;
        if (length > CQ_PATH - base)
            continue;
        (void)memcpy(path + base, files[i], length);
        CqImage *image = cq_image_read(path, 0, status);
        if (image || *status != CQ_IO)
            return image;
    }
    return NULL;
}

CqImage *cq_priv_demo_alloc(int *status)
{
    int code = CQ_IO;
    char path[CQ_PATH];
    CqImage *image = cq_priv_executable(path) ? nearby(path, &code) : NULL;
    if (!image && code == CQ_IO)
        image = cq_image_read("examples/tiger.png", 0, &code);
    if (image)
        image->attributes |= CQ_IMAGE_EXAMPLE;
    cq_priv_status(status, code);
    return image;
}

/* Keep automatic settings intact for the bundled example so contour
   antialiasing and corner preservation remain active. */
void cq_priv_demo_options(CqOptions *opts)
{
    (void)opts;
}

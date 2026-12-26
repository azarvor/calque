#include "boundary.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "segment.h"

int cq_priv_picking_init(CqTrace *trace)
{
    CqPicking *pick = &trace->paths.pick;
    int count = trace->extent.outlines;
    assert(count > 0 && count <= CQ_EDGES);
    assert(!pick->map && !pick->faces && !pick->points);
    pick->faces = cq_priv_array_alloc(count, sizeof(*pick->faces));
    if (!pick->faces)
        return CQ_MEMORY;
    if (trace->mesh.rings) {
        pick->points = cq_priv_array_alloc(trace->mesh.used,
                                           sizeof(*pick->points));
        if (!pick->points)
            return CQ_MEMORY;
    }
    return CQ_OK;
}

/* Hit testing uses smoothed vertices before converting chains to cubics. The
   fitting stage will reuse the index arrays. */
void cq_priv_save_polygons(CqTrace *trace)
{
    const CqMesh *mesh = &trace->mesh;
    CqPicking *pick = &trace->paths.pick;
    assert(mesh->rings && mesh->ring_count <= trace->extent.outlines);
    assert(pick->points && pick->faces);
    for (int i = 0; i < mesh->ring_count; ++i) {
        const CqLoop *loop = &mesh->rings[i];
        CqPickFace *face = &pick->faces[i];
        face->start = loop->start;
        face->count = loop->count;
        assert(face->count >= 4 && face->start + face->count <= mesh->used);
        for (int j = face->start; j < face->start + face->count; ++j) {
            int id = abs(mesh->ids[j]) - 1;
            assert(id >= 0 && id < mesh->count);
            pick->points[j] = mesh->knots[id].point;
        }
    }
}

/* The tracing work queue has one integer per pixel. Retain it as a component
   index in scan order. */
int cq_priv_index_faces(CqTrace *trace)
{
    CqPaths *paths = &trace->paths;
    const CqDrawing *d = trace->drawing;
    assert(paths->components > 0 &&
           paths->components <= trace->extent.outlines);
    if (paths->components == 1 || paths->pick.map)
        return CQ_OK;
    int *map = trace->queue;
    assert(map && d->width > 0 && d->height > 0);
    trace->queue = NULL;
    paths->pick.map = map;
    size_t n = (size_t)d->width * (size_t)d->height;
    (void)memcpy(map, d->labels, n * sizeof(*map));
    CqImage image = {.width = d->width, .height = d->height};
    int count = cq_priv_components(&image, map, NULL);
    return count == paths->components ? CQ_OK : CQ_GEOMETRY;
}

static int contains(const CqPicking *pick, int id, CqPoint at)
{
    CqPickFace face = pick->faces[id];
    if (!face.count)
        return 1;
    const CqPoint *points = pick->points + face.start;
    int inside = 0;
    CqPoint a = points[face.count - 1];
    for (int i = 0; i < face.count; ++i) {
        CqPoint b = points[i];
        if ((a.y > at.y) != (b.y > at.y)) {
            double cut = (at.y - a.y) * (b.x - a.x) / (b.y - a.y) + a.x;
            inside ^= at.x < cut;
        }
        a = b;
    }
    return inside;
}

static int candidate(CqPaths *paths, int pixel, CqPoint at)
{
    CqPicking *pick = &paths->pick;
    int id = pick->map[pixel];
    assert(id >= 0 && id < paths->components);
    if (pick->faces[id].visited)
        return -1;
    pick->faces[id].visited = 1;
    return contains(pick, id, at) ? id : -1;
}

/* Trial order at 00488460. Read the entire first column of the square and just
   the endpoints of subsequent columns. */
static int around(CqDrawing *d, CqPoint at, int radius)
{
    int x = (int)at.x;
    int y = (int)at.y;
    int top = y - radius;
    int bottom = y + radius;
    int left = x - radius;
    int right = x + radius;
    int w = d->width;
    int h = d->height;
    assert(x >= 0 && x < w && y >= 0 && y < h);
    assert(radius > 0 && radius < CQ_SIDE);
    if (left >= 0) {
        int start = top < 0 ? 0 : top;
        for (int j = start; j <= bottom && j < h; ++j) {
            int id = candidate(&d->paths, j * w + left, at);
            if (id >= 0)
                return id;
        }
    }
    if (top < 0 && bottom >= h)
        return -1;
    int start = left < 0 ? 0 : left + 1;
    for (int i = start; i <= right && i < w; ++i) {
        int id = top < 0 ? -1 : candidate(&d->paths, top * w + i, at);
        if (id < 0 && bottom < h)
            id = candidate(&d->paths, bottom * w + i, at);
        if (id >= 0)
            return id;
    }
    return -1;
}

int cq_priv_face_at(CqDrawing *d, CqPoint at)
{
    CqPaths *paths = &d->paths;
    CqPicking *pick = &paths->pick;
    if (!pick->faces ||
        !(at.x >= 0 && at.x < d->width && at.y >= 0 && at.y < d->height))
        return CQ_INVALID;
    if (paths->components == 1)
        return 0;
    int x = (int)at.x;
    int y = (int)at.y;
    int id = pick->map[y * d->width + x];
    assert(id >= 0 && id < paths->components);
    if (contains(pick, id, at))
        return id;
    for (int i = 0; i < paths->components; ++i)
        pick->faces[i].visited = 0;
    pick->faces[id].visited = 1;
    int dx = x > d->width - x ? x : d->width - x;
    int dy = y > d->height - y ? y : d->height - y;
    int limit = dx > dy ? dx : dy;
    assert(limit >= 1 && limit <= CQ_SIDE);
    for (int r = 1; r < limit; ++r) {
        int found = around(d, at, r);
        if (found >= 0)
            return found;
    }
    return CQ_GEOMETRY;
}

void cq_priv_face_hide(CqPaths *paths, int id, int hidden)
{
    assert(paths->pick.faces && id >= 0 && id < paths->components);
    assert(hidden == 0 || hidden == 1);
    CqPickFace *face = &paths->pick.faces[id];
    paths->pick.hidden += hidden - face->hidden;
    face->hidden = (unsigned char)hidden;
    assert(paths->pick.hidden >= 0 && paths->pick.hidden <= paths->components);
}

int cq_drawing_set_hidden(CqDrawing *drawing, double x, double y, int hidden,
                          unsigned flags)
{
    if (!drawing || flags || (hidden != 0 && hidden != 1))
        return CQ_INVALID;
    int id = cq_priv_face_at(drawing, (CqPoint){x, y});
    if (id < 0)
        return id;
    cq_priv_face_hide(&drawing->paths, id, hidden);
    return CQ_OK;
}

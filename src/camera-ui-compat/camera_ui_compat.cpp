/*
 * camera-ui-compat: camera-ui's GL viewfinder on a rotated window.
 *
 * camera-ui (Harmattan) assumes the N9's unrotated 854x480 scene:
 * - setupViewfinder adds the viewfinder as a top-level scene item at (0,0),
 *   sized to the physical window, outside libmeegotouch's rotated root;
 * - Renderer::paint resets the painter to a translation-only transform
 *   before drawing (bl QPainter::setWorldTransform at file offset 0x51e74).
 * On a portrait-native target with the window at 270 the video lands at the
 * physical top-left, unrotated. This preload sizes the item to the landscape
 * scene and draws it through the rotated root's transform.
 * CAMERA_UI_COMPAT_DEBUG=1 logs what it does.
 *
 * Build (Madde, Harmattan sysroot), preload into camera-ui only:
 *   arm-none-linux-gnueabi-g++ --sysroot=SYSROOT -I SYSROOT/usr/include/qt4{,/QtCore,/QtGui}
 *     -O2 -fPIC -shared -o libcamerauicompat.so camera_ui_compat.cpp -lQtGui -lQtCore -ldl
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <link.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <QGraphicsScene>
#include <QGraphicsView>
#include <QGraphicsWidget>
#include <QPainter>
#include <QTransform>

class QCamAbstractViewfinder;
class QCamDevice {
public:
    bool setViewfinder(QCamAbstractViewfinder *viewfinder);
};

static bool debug()
{
    static int d = -1;
    if (d < 0)
        d = getenv("CAMERA_UI_COMPAT_DEBUG") != NULL;
    return d;
}

/* Load address of the main executable (PIE). */
static int find_exe(struct dl_phdr_info *info, size_t, void *data)
{
    if (!info->dlpi_name || !info->dlpi_name[0]) {
        *(ElfW(Addr) *)data = info->dlpi_addr;
        return 1;
    }
    return 0;
}

static ElfW(Addr) exe_base()
{
    static ElfW(Addr) base = (ElfW(Addr))-1;
    if (base == (ElfW(Addr))-1) {
        base = 0;
        dl_iterate_phdr(find_exe, &base);
    }
    return base;
}

/* Return address of Renderer::paint's call that drops the rotation. */
static const ElfW(Addr) RESET_CALL_RET = 0x51e78;

/* libmeegotouch's root element and the viewfinder's landscape size. */
static QGraphicsItem *g_root;
static QSizeF g_land;
static QPainter *g_native;

/*
 * Renderer::paint replaces the painter transform with a plain translation.
 * Draw the viewfinder through the root element's rotation instead, turned a
 * further 180: the Titan's frames come out upside down against the UI.
 * The viewfinder stays a top-level item (z -1) so the UI is drawn over it.
 */
void QPainter::setWorldTransform(const QTransform &matrix, bool combine)
{
    typedef void (*fn)(QPainter *, const QTransform &, bool);
    static fn orig;
    if (!orig)
        orig = (fn)dlsym(RTLD_NEXT, "_ZN8QPainter17setWorldTransformERK10QTransformb");
    if (g_root && (ElfW(Addr))__builtin_return_address(0) == exe_base() + RESET_CALL_RET) {
        QTransform flip(-1, 0, 0, -1, g_land.width(), g_land.height());
        orig(this, flip * g_root->sceneTransform() * worldTransform(), false);
        /* RendererHW draws raw GL without this, leaving Qt's GL engine with
         * stale state that hides the UI drawn after it */
        beginNativePainting();
        g_native = this;
        return;
    }
    orig(this, matrix, combine);
}

/* Renderer::paint restores the painter right after drawing. */
void QPainter::restore()
{
    typedef void (*fn)(QPainter *);
    static fn orig;
    if (!orig)
        orig = (fn)dlsym(RTLD_NEXT, "_ZN8QPainter7restoreEv");
    if (g_native == this) {
        g_native = 0;
        endNativePainting();
    }
    orig(this);
}

/* libmeegotouch's root element: a plain top-level QGraphicsWidget holding the
 * scene windows. It is not rotated yet when the viewfinder is set up, so pick
 * it by structure (most children) and let the later rotation carry the video. */
static QGraphicsItem *rotated_root(QGraphicsScene *scene, QGraphicsItem *self)
{
    QGraphicsItem *best = 0;
    foreach (QGraphicsItem *it, scene->items()) {
        if (it == self || it->parentItem())
            continue;
        QGraphicsObject *obj = it->toGraphicsObject();
        const char *cls = obj ? obj->metaObject()->className() : "?";
        if (debug())
            fprintf(stderr, "camera-ui-compat: top-level %s children %d rot %g\n",
                    cls, it->childItems().size(), it->rotation());
        if (strcmp(cls, "QGraphicsWidget"))
            continue;
        if (!best || it->childItems().size() > best->childItems().size())
            best = it;
    }
    return best;
}

bool QCamDevice::setViewfinder(QCamAbstractViewfinder *viewfinder)
{
    typedef bool (*fn)(QCamDevice *, QCamAbstractViewfinder *);
    static fn orig;
    if (!orig)
        orig = (fn)dlsym(RTLD_NEXT, "_ZN10QCamDevice13setViewfinderEP22QCamAbstractViewfinder");

    /* GLViewFinder: QGraphicsWidget first, QCamAbstractViewfinder at +0x1c */
    QGraphicsWidget *w = viewfinder ?
        (QGraphicsWidget *)((char *)viewfinder - 0x1c) : 0;
    QGraphicsScene *scene = w ? w->scene() : 0;
    if (scene && !scene->views().isEmpty()) {
        QSize phys = scene->views().first()->size();
        QSizeF land(qMax(phys.width(), phys.height()), qMin(phys.width(), phys.height()));
        g_root = rotated_root(scene, w);
        g_land = land;
        w->setPos(0, 0);
        w->setMinimumSize(land);
        w->setMaximumSize(land);
        w->resize(land);
        if (debug())
            fprintf(stderr, "camera-ui-compat: viewfinder %gx%g under %s\n",
                    land.width(), land.height(), g_root ? "drawn through root" : "no root");
    }
    return orig(this, viewfinder);
}

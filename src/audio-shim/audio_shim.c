/*
 * audio-shim: the Harmattan audio policy interfaces that a stock PulseAudio
 * (UT host PA, or a Droidian-style PA with module-droid) does not provide.
 *
 *  - org.maemo.resource.manager on the system bus: libresource's ohm side.
 *    Grants every request, so apps waiting on a grant (volume keys, media
 *    players, camera) can proceed.
 *  - com.Nokia.MainVolume1 on PulseAudio's peer-to-peer D-Bus socket, which
 *    the N9's module-meego-mainvolume served. Backed by the module-stream-
 *    restore role entry (multimedia, or phone while the droid card is in a
 *    call profile), which is what Lomiri's volume keys change on UT.
 */
#include <errno.h>
#include <gio/gio.h>
#include <pulse/ext-stream-restore.h>
#include <pulse/glib-mainloop.h>
#include <pulse/pulseaudio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int verbose;
#define LOG(...) do { if (verbose) { fprintf(stderr, "audio-shim: " __VA_ARGS__); fputc('\n', stderr); } } while (0)
#define ERR(...) do { fprintf(stderr, "audio-shim: " __VA_ARGS__); fputc('\n', stderr); } while (0)

/* ---------------------------------------------------------------- resource */

/* libresource message types (res-msg.h); RESMSG_STATUS == RESMSG_MAX. */
enum { RM_REGISTER, RM_UNREGISTER, RM_UPDATE, RM_ACQUIRE, RM_RELEASE,
       RM_GRANT, RM_ADVICE, RM_AUDIO, RM_VIDEO, RM_STATUS };

#define RM_NAME   "org.maemo.resource.manager"
#define RM_PATH   "/org/maemo/resource/manager"
#define RC_IFACE  "org.maemo.resource.client"

typedef struct { char *peer; guint32 id, all; } rset_t;
static GHashTable *rsets; /* "peer/id" -> rset_t */
static GDBusConnection *sysbus;

static void rset_free(gpointer p) { rset_t *r = p; g_free(r->peer); g_free(r); }

static void rm_notify(const char *peer, guint32 id, int type, guint32 reqno, guint32 resrc)
{
    char path[64];
    snprintf(path, sizeof path, "/org/maemo/resource/client%u", id);
    GDBusMessage *m = g_dbus_message_new_method_call(peer, path, RC_IFACE,
                                                     type == RM_GRANT ? "grant" : "advice");
    g_dbus_message_set_body(m, g_variant_new("(iuuu)", type, id, reqno, resrc));
    g_dbus_message_set_flags(m, G_DBUS_MESSAGE_FLAGS_NO_REPLY_EXPECTED);
    g_dbus_connection_send_message(sysbus, m, G_DBUS_SEND_MESSAGE_FLAGS_NONE, NULL, NULL);
    g_object_unref(m);
}

static gboolean rm_handle(gpointer data)
{
    GDBusMessage *msg = data;
    GVariant *body = g_dbus_message_get_body(msg);
    const char *peer = g_dbus_message_get_sender(msg);
    const char *member = g_dbus_message_get_member(msg);
    gint32 type = -1;
    guint32 id = 0, reqno = 0;

    if (body && g_variant_is_of_type(body, G_VARIANT_TYPE_TUPLE) && g_variant_n_children(body) >= 3) {
        g_variant_get_child(body, 0, "i", &type);
        g_variant_get_child(body, 1, "u", &id);
        g_variant_get_child(body, 2, "u", &reqno);
    }
    LOG("resource %s from %s id=%u reqno=%u sig=%s", member, peer, id, reqno,
        body ? g_variant_get_type_string(body) : "()");

    char *key = g_strdup_printf("%s/%u", peer, id);
    rset_t *r = g_hash_table_lookup(rsets, key);
    switch (type) {
    case RM_REGISTER:
    case RM_UPDATE:
        if (!r) {
            r = g_new0(rset_t, 1);
            r->peer = g_strdup(peer);
            r->id = id;
            g_hash_table_insert(rsets, g_strdup(key), r);
        }
        /* rset.all; Harmattan 0.28 and later libresource differ only after it. */
        g_variant_get_child(body, 3, "u", &r->all);
        break;
    case RM_UNREGISTER:
        g_hash_table_remove(rsets, key);
        r = NULL;
        break;
    default:
        break;
    }

    if (!(g_dbus_message_get_flags(msg) & G_DBUS_MESSAGE_FLAGS_NO_REPLY_EXPECTED)) {
        GDBusMessage *rep = g_dbus_message_new_method_reply(msg);
        g_dbus_message_set_body(rep, g_variant_new("(iuuis)", RM_STATUS, id, reqno, 0, ""));
        g_dbus_connection_send_message(sysbus, rep, G_DBUS_SEND_MESSAGE_FLAGS_NONE, NULL, NULL);
        g_object_unref(rep);
    }

    /* Everything is always available and always granted. */
    if (r && type == RM_REGISTER)
        rm_notify(peer, id, RM_ADVICE, 0, r->all);
    else if (r && type == RM_ACQUIRE)
        rm_notify(peer, id, RM_GRANT, reqno, r->all);
    else if (r && type == RM_RELEASE)
        rm_notify(peer, id, RM_GRANT, reqno, 0);

    g_free(key);
    g_object_unref(msg);
    return G_SOURCE_REMOVE;
}

/* The method signatures differ between libresource versions, so take the
 * calls raw instead of registering an object with fixed introspection. */
static GDBusMessage *rm_filter(GDBusConnection *c, GDBusMessage *msg, gboolean incoming, gpointer u)
{
    (void)c; (void)u;
    if (incoming && g_dbus_message_get_message_type(msg) == G_DBUS_MESSAGE_TYPE_METHOD_CALL &&
        !g_strcmp0(g_dbus_message_get_path(msg), RM_PATH)) {
        g_idle_add(rm_handle, msg); /* filters run on GDBus' worker thread */
        return NULL;
    }
    return msg;
}

static void rm_peer_gone(GDBusConnection *c, const char *sender, const char *path, const char *iface,
                         const char *sig, GVariant *params, gpointer u)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)sig; (void)u;
    const char *name, *old, *new_;
    g_variant_get(params, "(&s&s&s)", &name, &old, &new_);
    if (name[0] != ':' || new_[0])
        return;
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init(&it, rsets);
    while (g_hash_table_iter_next(&it, &k, &v))
        if (!strcmp(((rset_t *)v)->peer, name))
            g_hash_table_iter_remove(&it);
}

static void rm_start(void)
{
    GError *e = NULL;
    sysbus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &e);
    if (!sysbus) {
        ERR("system bus: %s", e->message);
        g_clear_error(&e);
        return;
    }
    rsets = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, rset_free);
    g_dbus_connection_add_filter(sysbus, rm_filter, NULL, NULL);
    g_dbus_connection_signal_subscribe(sysbus, "org.freedesktop.DBus", "org.freedesktop.DBus",
                                       "NameOwnerChanged", "/org/freedesktop/DBus", NULL,
                                       G_DBUS_SIGNAL_FLAGS_NONE, rm_peer_gone, NULL, NULL);
    GVariant *r = g_dbus_connection_call_sync(sysbus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                              "org.freedesktop.DBus", "RequestName",
                                              g_variant_new("(su)", RM_NAME, 4 /* DO_NOT_QUEUE */),
                                              G_VARIANT_TYPE("(u)"), 0, -1, NULL, &e);
    guint32 ret = 0;
    if (r) {
        g_variant_get(r, "(u)", &ret);
        g_variant_unref(r);
    }
    if (ret != 1)
        ERR("cannot own %s: %s", RM_NAME, e ? e->message : "name taken");
    else
        LOG("owns %s", RM_NAME);
    g_clear_error(&e);
}

/* -------------------------------------------------------------- mainvolume */

#define MV_PATH  "/com/meego/mainvolume1"
#define MV_IFACE "com.Nokia.MainVolume1"

static const char mv_xml[] =
    "<node>"
    " <interface name='" MV_IFACE "'>"
    "  <property name='InterfaceRevision' type='u' access='read'/>"
    "  <property name='StepCount' type='u' access='read'/>"
    "  <property name='CurrentStep' type='u' access='readwrite'/>"
    "  <signal name='StepsUpdated'><arg type='u'/><arg type='u'/></signal>"
    " </interface>"
    "</node>";

static GDBusNodeInfo *mv_info;
static GList *mv_conns;
static guint32 mv_steps = 21; /* 0..20 */
static guint32 mv_step;

static pa_context *pa;
static pa_ext_stream_restore_info mv_entry; /* last read role entry */
static char *mv_role_name;                  /* its name, owned */
static int in_call;

static const char *mv_role(void)
{
    return in_call ? "sink-input-by-media-role:phone" : "sink-input-by-media-role:multimedia";
}

static void mv_emit(void)
{
    for (GList *l = mv_conns; l; l = l->next)
        g_dbus_connection_emit_signal(l->data, NULL, MV_PATH, MV_IFACE, "StepsUpdated",
                                      g_variant_new("(uu)", mv_steps, mv_step), NULL);
}

static guint32 vol_to_step(pa_volume_t v)
{
    if (v > PA_VOLUME_NORM)
        v = PA_VOLUME_NORM;
    return (guint32)(((guint64)v * (mv_steps - 1) + PA_VOLUME_NORM / 2) / PA_VOLUME_NORM);
}

static void sr_read_cb(pa_context *c, const pa_ext_stream_restore_info *i, int eol, void *u)
{
    (void)c; (void)u;
    if (eol || !i)
        return;
    if (g_str_has_prefix(i->name, "sink-input-by-media-role:"))
        LOG("  entry %s volume %u", i->name, pa_cvolume_avg(&i->volume));
    if (strcmp(i->name, mv_role()))
        return;
    g_free(mv_role_name);
    mv_role_name = g_strdup(i->name);
    mv_entry = *i;
    mv_entry.name = mv_role_name;
    mv_entry.device = NULL; /* keep routing to the host's policy */
    guint32 s = vol_to_step(pa_cvolume_avg(&i->volume));
    LOG("%s volume %u -> step %u", i->name, pa_cvolume_avg(&i->volume), s);
    if (s != mv_step) {
        mv_step = s;
        mv_emit();
    }
}

static void sr_refresh(void)
{
    if (pa && pa_context_get_state(pa) == PA_CONTEXT_READY) {
        pa_operation *o = pa_ext_stream_restore_read(pa, sr_read_cb, NULL);
        if (o)
            pa_operation_unref(o);
    }
}

static void sr_changed_cb(pa_context *c, void *u) { (void)c; (void)u; sr_refresh(); }

static void mv_set_step(guint32 s)
{
    if (s >= mv_steps)
        s = mv_steps - 1;
    /* mv_step follows when the entry is read back, which also signals it. */
    if (!mv_role_name || !pa || pa_context_get_state(pa) != PA_CONTEXT_READY) {
        ERR("no %s stream-restore entry yet, volume not set", mv_role());
        return;
    }
    pa_volume_t v = (pa_volume_t)(((guint64)s * PA_VOLUME_NORM) / (mv_steps - 1));
    pa_ext_stream_restore_info e = mv_entry;
    if (!e.volume.channels) {
        e.volume.channels = 1;
        pa_channel_map_init_mono(&e.channel_map);
    }
    pa_cvolume_set(&e.volume, e.volume.channels, v);
    LOG("set %s step %u -> volume %u", e.name, s, v);
    pa_operation *o = pa_ext_stream_restore_write(pa, PA_UPDATE_REPLACE, &e, 1, 1, NULL, NULL);
    if (o)
        pa_operation_unref(o);
}

/* Call mode follows the droid card's profile (voicecall/communication). */
static void card_cb(pa_context *c, const pa_card_info *i, int eol, void *u)
{
    (void)c; (void)u;
    if (eol || !i || !i->active_profile2)
        return;
    const char *p = i->active_profile2->name;
    int call = !strcmp(p, "voicecall") || !strcmp(p, "voicecall-record") || !strcmp(p, "communication");
    if (call != in_call) {
        in_call = call;
        g_clear_pointer(&mv_role_name, g_free); /* the other role's entry */
        LOG("card %s profile %s: %s mode", i->name, p, call ? "call" : "media");
        sr_refresh();
    }
}

static void pa_event_cb(pa_context *c, pa_subscription_event_type_t t, uint32_t idx, void *u)
{
    (void)idx; (void)u;
    if ((t & PA_SUBSCRIPTION_EVENT_FACILITY_MASK) == PA_SUBSCRIPTION_EVENT_CARD) {
        pa_operation *o = pa_context_get_card_info_list(c, card_cb, NULL);
        if (o)
            pa_operation_unref(o);
    }
}

static void pa_connect(void);

static gboolean pa_retry(gpointer u) { (void)u; pa_connect(); return G_SOURCE_REMOVE; }

static void pa_state_cb(pa_context *c, void *u)
{
    (void)u;
    pa_operation *o;
    switch (pa_context_get_state(c)) {
    case PA_CONTEXT_READY:
        LOG("connected to %s", pa_context_get_server(c));
        pa_ext_stream_restore_set_subscribe_cb(c, sr_changed_cb, NULL);
        if ((o = pa_ext_stream_restore_subscribe(c, 1, NULL, NULL)))
            pa_operation_unref(o);
        pa_context_set_subscribe_callback(c, pa_event_cb, NULL);
        if ((o = pa_context_subscribe(c, PA_SUBSCRIPTION_MASK_CARD, NULL, NULL)))
            pa_operation_unref(o);
        if ((o = pa_context_get_card_info_list(c, card_cb, NULL)))
            pa_operation_unref(o);
        sr_refresh();
        break;
    case PA_CONTEXT_FAILED:
    case PA_CONTEXT_TERMINATED:
        ERR("PulseAudio connection lost (%s), retrying", pa_strerror(pa_context_errno(c)));
        pa_context_unref(c);
        pa = NULL;
        g_timeout_add_seconds(2, pa_retry, NULL);
        break;
    default:
        break;
    }
}

static pa_glib_mainloop *pa_ml;

static void pa_connect(void)
{
    pa_proplist *pl = pa_proplist_new();
    pa_proplist_sets(pl, PA_PROP_APPLICATION_NAME, "meego-audio-shim");
    pa = pa_context_new_with_proplist(pa_glib_mainloop_get_api(pa_ml), NULL, pl);
    pa_proplist_free(pl);
    pa_context_set_state_callback(pa, pa_state_cb, NULL);
    if (pa_context_connect(pa, NULL, PA_CONTEXT_NOFAIL, NULL) < 0)
        ERR("pa_context_connect: %s", pa_strerror(pa_context_errno(pa)));
}

static GVariant *mv_get(GDBusConnection *c, const char *sender, const char *path, const char *iface,
                        const char *prop, GError **err, gpointer u)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)err; (void)u;
    if (!strcmp(prop, "InterfaceRevision"))
        return g_variant_new_uint32(1);
    if (!strcmp(prop, "StepCount"))
        return g_variant_new_uint32(mv_steps);
    return g_variant_new_uint32(mv_step);
}

static gboolean mv_set(GDBusConnection *c, const char *sender, const char *path, const char *iface,
                       const char *prop, GVariant *value, GError **err, gpointer u)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)u;
    if (strcmp(prop, "CurrentStep")) {
        g_set_error(err, G_DBUS_ERROR, G_DBUS_ERROR_PROPERTY_READ_ONLY, "read-only");
        return FALSE;
    }
    mv_set_step(g_variant_get_uint32(value));
    return TRUE;
}

static const GDBusInterfaceVTable mv_vtable = { NULL, mv_get, mv_set, { 0 } };

static void mv_closed(GDBusConnection *c, gboolean remote, GError *e, gpointer u)
{
    (void)remote; (void)e; (void)u;
    mv_conns = g_list_remove(mv_conns, c);
    g_object_unref(c);
}

/* Harmattan's volume extension sends Core1.ListenForSignal without an
 * interface field, which GDBus' object dispatch rejects; answer it here. Every
 * connection gets every signal anyway. */
static GDBusMessage *mv_filter(GDBusConnection *c, GDBusMessage *msg, gboolean incoming, gpointer u)
{
    (void)u;
    if (!incoming)
        return msg;
    LOG("mainvolume <- %s %s.%s %s", g_dbus_message_get_path(msg),
        g_dbus_message_get_interface(msg), g_dbus_message_get_member(msg),
        g_dbus_message_get_signature(msg));
    if (g_dbus_message_get_message_type(msg) == G_DBUS_MESSAGE_TYPE_METHOD_CALL &&
        !g_strcmp0(g_dbus_message_get_path(msg), "/org/pulseaudio/core1")) {
        if (!(g_dbus_message_get_flags(msg) & G_DBUS_MESSAGE_FLAGS_NO_REPLY_EXPECTED)) {
            GDBusMessage *rep = g_dbus_message_new_method_reply(msg);
            g_dbus_connection_send_message(c, rep, G_DBUS_SEND_MESSAGE_FLAGS_NONE, NULL, NULL);
            g_object_unref(rep);
        }
        g_object_unref(msg);
        return NULL;
    }
    return msg;
}

static gboolean mv_new_conn(GDBusServer *s, GDBusConnection *c, gpointer u)
{
    (void)s; (void)u;
    g_dbus_connection_add_filter(c, mv_filter, NULL, NULL);
    g_dbus_connection_register_object(c, MV_PATH, mv_info->interfaces[0], &mv_vtable, NULL, NULL, NULL);
    g_signal_connect(c, "closed", G_CALLBACK(mv_closed), NULL);
    mv_conns = g_list_prepend(mv_conns, g_object_ref(c));
    LOG("mainvolume client connected");
    return TRUE;
}

static void mv_start(const char *sock)
{
    GError *e = NULL;
    mv_info = g_dbus_node_info_new_for_xml(mv_xml, NULL);
    char *dir = g_path_get_dirname(sock);
    g_mkdir_with_parents(dir, 0755);
    g_free(dir);
    unlink(sock);
    char *addr = g_strdup_printf("unix:path=%s", sock);
    char *guid = g_dbus_generate_guid();
    GDBusServer *srv = g_dbus_server_new_sync(addr, G_DBUS_SERVER_FLAGS_NONE, guid, NULL, NULL, &e);
    if (!srv) {
        ERR("mainvolume server %s: %s", addr, e->message);
        g_clear_error(&e);
    } else {
        g_signal_connect(srv, "new-connection", G_CALLBACK(mv_new_conn), NULL);
        g_dbus_server_start(srv);
        LOG("mainvolume at %s", addr);
    }
    g_free(guid);
    g_free(addr);
}

int main(int argc, char **argv)
{
    const char *sock = "/run/pulse/dbus-socket";
    int opt;
    while ((opt = getopt(argc, argv, "vs:n:")) != -1) {
        switch (opt) {
        case 'v': verbose = 1; break;
        case 's': sock = optarg; break;
        case 'n': mv_steps = (guint32)atoi(optarg) + 1; break;
        default:
            fprintf(stderr, "usage: %s [-v] [-s dbus-socket] [-n max-step]\n", argv[0]);
            return 2;
        }
    }
    if (mv_steps < 2)
        mv_steps = 2;
    setvbuf(stderr, NULL, _IOLBF, 0);

    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    pa_ml = pa_glib_mainloop_new(NULL);
    rm_start();
    mv_start(sock);
    pa_connect();
    g_main_loop_run(loop);
    return 0;
}

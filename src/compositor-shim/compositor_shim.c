/*
 * compositor-shim: the org.nemomobile.compositor service that Sailfish mce
 * drives display power through. On Sailfish, lipstick implements it and
 * blanks the panel; MeeGo's mcompositor does not, and without it mce goes
 * straight to "logical off" and never powers the panel down or up.
 *
 * setUpdatesEnabled(b) runs the device hook with "on" or "off" and replies
 * once it has finished, which is when mce considers the panel switched.
 */
#include <gio/gio.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *hook = "/usr/libexec/meego-display-power";
static int verbose;

static const char introspection[] =
    "<node><interface name='org.nemomobile.compositor'>"
    "<method name='setUpdatesEnabled'><arg type='b' direction='in'/></method>"
    "<method name='privateGetSetupActions'><arg type='u' direction='out'/></method>"
    "<method name='privateTopmostWindowProcessId'><arg type='i' direction='out'/></method>"
    "<signal name='privateTopmostWindowProcessIdChanged'><arg type='i'/></signal>"
    "</interface></node>";

static void run_hook(gboolean on)
{
    char *argv[] = { (char *)hook, on ? "on" : "off", NULL };
    GError *e = NULL;
    int status = 0;
    if (!g_spawn_sync(NULL, argv, NULL, G_SPAWN_DEFAULT, NULL, NULL, NULL, NULL, &status, &e)) {
        fprintf(stderr, "compositor-shim: %s: %s\n", hook, e->message);
        g_clear_error(&e);
    } else if (!g_spawn_check_wait_status(status, &e)) {
        fprintf(stderr, "compositor-shim: %s %s: %s\n", hook, argv[1], e->message);
        g_clear_error(&e);
    }
}

static void on_call(GDBusConnection *c, const char *sender, const char *path,
                    const char *iface, const char *method, GVariant *params,
                    GDBusMethodInvocation *inv, gpointer data)
{
    (void)c; (void)path; (void)iface; (void)data;
    if (verbose)
        fprintf(stderr, "compositor-shim: %s from %s\n", method, sender);

    if (g_str_equal(method, "setUpdatesEnabled")) {
        gboolean on;
        g_variant_get(params, "(b)", &on);
        fprintf(stderr, "compositor-shim: updates %s\n", on ? "enabled" : "disabled");
        run_hook(on);
        g_dbus_method_invocation_return_value(inv, NULL);
    } else if (g_str_equal(method, "privateGetSetupActions")) {
        /* No hwcomposer start/stop for mce to do: Xorg owns the display. */
        g_dbus_method_invocation_return_value(inv, g_variant_new("(u)", 0));
    } else if (g_str_equal(method, "privateTopmostWindowProcessId")) {
        g_dbus_method_invocation_return_value(inv, g_variant_new("(i)", -1));
    }
}

static const GDBusInterfaceVTable vtable = { on_call, NULL, NULL, { 0 } };

static void on_bus(GDBusConnection *c, const char *name, gpointer data)
{
    (void)name; (void)data;
    GDBusNodeInfo *info = g_dbus_node_info_new_for_xml(introspection, NULL);
    g_dbus_connection_register_object(c, "/", info->interfaces[0], &vtable, NULL, NULL, NULL);
    g_dbus_node_info_unref(info);
}

static void on_name(GDBusConnection *c, const char *name, gpointer data)
{
    (void)c; (void)data;
    fprintf(stderr, "compositor-shim: owns %s\n", name);
}

static void on_lost(GDBusConnection *c, const char *name, gpointer data)
{
    (void)c; (void)data;
    fprintf(stderr, "compositor-shim: cannot own %s\n", name);
    exit(1);
}

int main(int argc, char **argv)
{
    int opt;
    while ((opt = getopt(argc, argv, "vH:")) != -1) {
        switch (opt) {
        case 'v': verbose = 1; break;
        case 'H': hook = optarg; break;
        default:
            fprintf(stderr, "usage: %s [-v] [-H hook]\n", argv[0]);
            return 2;
        }
    }
    setvbuf(stderr, NULL, _IOLBF, 0);
    g_bus_own_name(G_BUS_TYPE_SYSTEM, "org.nemomobile.compositor",
                   G_BUS_NAME_OWNER_FLAGS_NONE, on_bus, on_name, on_lost, NULL, NULL);
    g_main_loop_run(g_main_loop_new(NULL, FALSE));
    return 0;
}

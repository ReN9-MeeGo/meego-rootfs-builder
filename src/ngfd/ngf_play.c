/* ngf-play EVENT [SECONDS]: plays an ngfd event through the front name and
 * stays connected (ngfd stops a client's events when it disconnects). */
#include <dbus/dbus.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s EVENT [SECONDS]\n", argv[0]);
        return 2;
    }
    DBusError e;
    dbus_error_init(&e);
    DBusConnection *c = dbus_bus_get(DBUS_BUS_SYSTEM, &e);
    if (!c) {
        fprintf(stderr, "system bus: %s\n", e.message);
        return 1;
    }
    DBusMessage *m = dbus_message_new_method_call("com.nokia.NonGraphicFeedback1",
        "/com/nokia/NonGraphicFeedback1", "com.nokia.NonGraphicFeedback1", "Play");
    DBusMessageIter it, dict;
    dbus_message_iter_init_append(m, &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &argv[1]);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &dict);
    dbus_message_iter_close_container(&it, &dict);
    DBusMessage *r = dbus_connection_send_with_reply_and_block(c, m, 5000, &e);
    if (!r) {
        fprintf(stderr, "Play: %s\n", e.message);
        return 1;
    }
    dbus_uint32_t id = 0;
    dbus_message_get_args(r, NULL, DBUS_TYPE_UINT32, &id, DBUS_TYPE_INVALID);
    printf("event id %u\n", id);
    fflush(stdout);
    int secs = argc > 2 ? atoi(argv[2]) : 5;
    while (secs-- > 0) {
        dbus_connection_read_write_dispatch(c, 0);
        sleep(1);
    }
    return 0;
}

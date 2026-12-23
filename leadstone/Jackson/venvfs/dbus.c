#include "dombuild/services.h"
#ifdef DOMBUILD_HAVE_DBUS
#include <dbus/dbus.h>
int dbld_env_notify(const char *env) {
    DBusError error; dbus_error_init(&error);
    DBusConnection *bus = dbus_bus_get_private(DBUS_BUS_SESSION, &error);
    if (!bus) { dbus_error_free(&error); return -1; }
    DBusMessage *message = dbus_message_new_signal("/org/domweave/DOMBuild", "org.domweave.DOMBuild", "EnvironmentChanged");
    int rc = -1;
    if (message) {
        if (dbus_message_append_args(message, DBUS_TYPE_STRING, &env, DBUS_TYPE_INVALID) && dbus_connection_send(bus, message, NULL)) {
            dbus_connection_flush(bus); rc = 0;
        }
        dbus_message_unref(message);
    }
    dbus_connection_close(bus); dbus_connection_unref(bus); return rc;
}
#else
int dbld_env_notify(const char *env) { (void)env; return -1; }
#endif

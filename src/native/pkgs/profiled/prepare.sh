# dbus-gmain is a submodule.
git -C "$WORK/src/profiled" submodule -q update --init dbus-gmain
mkdir -p src/dbus-gmain
cp "$WORK"/src/profiled/dbus-gmain/*.[ch] src/dbus-gmain/

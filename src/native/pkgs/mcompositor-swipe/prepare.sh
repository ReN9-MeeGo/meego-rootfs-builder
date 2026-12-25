# The effects use two mcompositor headers that it does not install.
mc=${MCOMPOSITOR_SRC:-$HOME/MeeGo/meego-arm64/src/mcompositor}
mcrev=$(sed -n 's/^REV=//p' "$here/pkgs/mcompositor/source")
for f in mtexturepixmapitem.h mtexturepixmapitem_p.h; do git -C "$mc" show "$mcrev:src/$f" > "src/src/$f"; done
cp "$d/swipe.pro" src/

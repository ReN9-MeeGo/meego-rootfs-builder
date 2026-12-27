# The effects use two mcompositor headers that it does not install.
pkg_files mcompositor src/mtexturepixmapitem.h src/mtexturepixmapitem_p.h | tar x -C src
cp "$d/swipe.pro" src/

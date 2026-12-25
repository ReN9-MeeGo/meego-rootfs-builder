# moc or mmoc.pl per header, mgen for styles and models, as in nokia-home/compile-inner.sh.
CXX = aarch64-linux-gnu-g++
I = /usr/include
DEFS = -D_REENTRANT -DQT_SHARED -DQT_NO_DEBUG -DQT_DBUS_LIB -DQT_SQL_LIB -DQT_XML_LIB -DQT_OPENGL_LIB \
       -DQT_GUI_LIB -DQT_NETWORK_LIB -DQT_CORE_LIB
# The real thumbnailer.h must win over include/compat's guess.
INCS = -Isrc -Iinclude -I$I/thumbnailer -Iinclude/compat -I$I/meegotouchhome -I$I/meegotouch -I$I/qt4 \
       $(foreach m,QtCore QtGui QtDBus QtSql QtXml QtSvg QtOpenGL QtNetwork,-I$I/qt4/$m) \
       $(foreach m,contextsubscriber contentaction qmsystem2 maemo-meegotouch-interfaces notificationsystem \
         duicontrolpanel dbus-1.0,-I$I/$m) -I/usr/lib/aarch64-linux-gnu/dbus-1.0/include
LIBS = $(shell sed '/libstdc++/,$$d;s/^lib\(.*\)\.so.*/-l\1/' tools/needed.txt | grep -v rt) -lmeegotouchviews -lX11
CFLAGS = -std=gnu++98 -O2 -g -fPIC -w $(DEFS) '-DM_APPLICATION_NAME="meegotouchhome"' $(INCS)

HDRS = $(notdir $(shell grep -lE 'Q_OBJECT|M_STYLE\b|M_MODEL\b|M_STYLE_INTERNAL|M_MODEL_INTERNAL' src/*.h))

meegotouchhome: gen/done
	$(MAKE) -f debian/build.mk link

gen/done:
	mkdir -p gen o
	set -e; cd src; for h in $(HDRS); do b=$${h%.h}; \
	  case $$b in *style|*model) M=mmoc.pl;; *) M=moc;; esac; \
	  $$M $(DEFS) $$h -o ../gen/moc_$$b.cpp; \
	  case $$b in *style) mgen --style $$h ../gen/;; *model) mgen --model $$h ../gen/;; esac; \
	done
	touch $@

link: $(patsubst src/%.cpp,o/%.o,$(wildcard src/*.cpp)) $(patsubst gen/%.cpp,o/%.o,$(wildcard gen/*.cpp))
	$(CXX) $(LDFLAGS) -o meegotouchhome $^ -Wl,--no-as-needed $(LIBS)

o/%.o: src/%.cpp
	$(CXX) $(CFLAGS) -c -o $@ $<
o/%.o: gen/%.cpp
	$(CXX) $(CFLAGS) -c -o $@ $<

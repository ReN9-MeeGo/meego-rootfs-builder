# One open settings page for arm64: make -f debian/open.mk T=TARGET
# The unit lists are those of the matching build, in units/TARGET.mk.
A      := aarch64-linux-gnu
CXX    := $(A)-g++
I      := /usr/include
Q      := $(I)/qt4
CLOSED ?= $(I)/meego-closed
INCS    =
include units/$(T).mk
include debian/libs.mk
B      := out/$(T)
DEFS   := -D_REENTRANT -DQT_NO_DEBUG -DQT_SHARED -DQT_PLUGIN -DNON_MATCHING $(foreach m,$(QTMODS),-DQT_$(shell echo $(m) | tr a-z A-Z)_LIB) $(DEFS_$(T))
INC     = $(SRCDIRS:%=-I$(CURDIR)/$(ROOT_$(T))%) -I$(CURDIR)/$(B)/gen $(INCS_$(T)) -I$(Q) \
          $(foreach m,QtCore QtGui QtDBus QtNetwork QtSystemInfo QtMobility quillimagefilter,-I$(Q)/$(m)) \
          $(foreach m,duicontrolpanel meegotouch mlocale qmsystem2 thumbnailer contentaction QtSparql resource/qt4 profiled meegoimframework gconf/2 dbus-1.0 glib-2.0 gstreamer-1.0,-I$(I)/$(m)) \
          -I/usr/lib/$(A)/dbus-1.0/include -I/usr/lib/$(A)/glib-2.0/include -I$(CLOSED)
CFLAGS := -std=gnu++98 -O2 -g -fPIC -w -fno-strict-aliasing $(VIS_$(T)) $(DEFS)
vpath %.cpp $(SRCDIRS:%=$(ROOT_$(T))%)
vpath %.h $(SRCDIRS:%=$(ROOT_$(T))%)
OBJS   := $(UNITS:%=$(B)/%.o) $(EXTRA_$(T):%=$(B)/%.o)
STYLEH := $(STYLES:%=$(B)/gen/gen_%data.h)

$(B)/$(NAME): $(OBJS)
	$(CXX) $(LDFLAGS) -shared -Wl,--as-needed -Wl,-z,defs -o $@ $(OBJS) $(LIBS_$(T)) -lduicontrolpanel -lmeegotouchcore -lQtDBus -lQtGui -lQtCore
$(B)/moc_%.o: $(B)/gen/moc_%.cpp
	$(CXX) $(CFLAGS) $(INC) -c -o $@ $<
$(B)/gen_%.o: $(B)/gen/gen_%.cpp
	$(CXX) $(CFLAGS) $(INC) -c -o $@ $<
$(B)/%.o: %.cpp $(STYLEH)
	@mkdir -p $(B)
	$(CXX) $(CFLAGS) $(INC) -c -o $@ $<
$(B)/gen/moc_%.cpp: %.h
	@mkdir -p $(B)/gen
	cd $(dir $<) && $(if $(filter %style,$*),mmoc.pl,moc) $(DEFS) $(INC) $(notdir $<) -o $(CURDIR)/$@
$(B)/gen/gen_%data.cpp $(B)/gen/gen_%data.h: %.h
	@mkdir -p $(B)/gen
	cd $(dir $<) && mgen --style $(notdir $<) $(CURDIR)/$(B)/gen/
.SECONDARY:

# One target of settings-applets-match for arm64: make -C TARGET -f ../debian/arm64.mk
# Units, moc and mgen inputs come from the same lists as in target.mk.
include config.mk
include ../debian/libs.mk

COMMA  := ,
A      := aarch64-linux-gnu
CXX     = $(CCACHE) $(A)-g++
I      := /usr/include
Q      := $(I)/qt4
CLOSED ?= $(I)/meego-closed
CONNDUI_SDK := $(if $(SDKHDRS),$(CLOSED)/conndui)
# libmeegotouch is the PR1.3 version here, so our copies of its headers must not win.
OLDHDR := MCalendar MPannableWidget mcalendar.h mpannablewidget.h MSheet msheet.h
DIRS   := src $(if $(filter $(OLDHDR),$(notdir $(wildcard include/*))),,include) $(SHARED)
DEFS   := -D_REENTRANT -DQT_NO_DEBUG -DQT_SHARED -DQT_GUI_LIB -DQT_CORE_LIB -DNON_MATCHING $(XDEFS)
MYINC   = $(filter -I$(CURDIR)/../%,$(XINC))
INCS    = $(DIRS:%=-I$(CURDIR)/%) -I$(CURDIR)/out/gen $(MYINC) \
          -I$(Q) $(foreach m,QtCore QtGui QtDBus QtXml QtNetwork QtDeclarative QtSql QtSystemInfo QtMobility QtContacts QtVersit,-I$(Q)/$(m)) \
          $(foreach m,duicontrolpanel meegotouch mlocale qmsystem2 thumbnailer contentaction contextprovider connsettings telepathy-qt4 aegis dbus-1.0 glib-2.0,-I$(I)/$(m)) \
          -I/usr/lib/$(A)/dbus-1.0/include -I/usr/lib/$(A)/glib-2.0/include \
          $(foreach m,. cellular-qt conndui connsettings devicelock,-I$(CLOSED)/$(m))
CFLAGS := -std=gnu++98 -O2 -g -fPIC -w -fno-strict-aliasing $(filter -fno-exceptions -fvisibility%,$(XFLAGS)) $(DEFS)

UNITS  := $(shell python3 ../tools/unitlist.py)
find1   = $(firstword $(wildcard $(foreach d,$(DIRS) $(CONNDUI_SDK),$(d)/$(1))))
base    = $(basename $(notdir $(1)))
SRCS   := $(foreach u,$(filter-out moc_% gen_%,$(UNITS)) $(EXTRA),$(call find1,$(u).cpp))
MOCH   := $(foreach u,$(patsubst moc_%,%,$(filter moc_%,$(UNITS))),$(call find1,$(u).h))
GENH   := $(foreach u,$(patsubst gen_%data,%,$(filter gen_%,$(UNITS))),$(call find1,$(u).h))
OBJS   := $(foreach s,$(SRCS),out/$(call base,$(s)).o) $(foreach h,$(MOCH),out/gen/moc_$(call base,$(h)).o) \
          $(foreach h,$(GENH),out/gen/gen_$(call base,$(h))data.o)

out/$(LIB): $(OBJS)
	$(CXX) $(LINKFLAGS) -shared $(if $(SONAME),-Wl$(COMMA)-soname$(COMMA)$(SONAME)) -Wl,--as-needed -Wl,-z,defs -o $@ $(OBJS) $(LIBS)
	$(if $(SONAME),ln -sf $(LIB) out/$(SONAME) && ln -sf $(LIB) out/$(firstword $(subst .so, ,$(LIB))).so)

define SRC_RULE
out/$(call base,$(1)).o: $(1) $(if $(shell grep -l '^.include "$(call base,$(1)).moc"' $(1)),out/gen/$(call base,$(1)).moc)
	@mkdir -p out
	$$(CXX) $$(CFLAGS) $$(INCS) -c -o $$@ $(1)
endef
$(foreach s,$(SRCS),$(eval $(call SRC_RULE,$(s))))

define MOC_RULE
out/gen/moc_$(call base,$(1)).cpp: $(1)
	@mkdir -p out/gen
	cd $(dir $(1)) && $(if $(filter %style %model,$(call base,$(1))),mmoc.pl,moc) $$(DEFS) $$(INCS) $(notdir $(1)) -o $$(CURDIR)/$$@
endef
$(foreach h,$(MOCH),$(eval $(call MOC_RULE,$(h))))

define GEN_RULE
out/gen/gen_$(call base,$(1))data.cpp: $(1)
	@mkdir -p out/gen
	cd $(dir $(1)) && mgen $(if $(filter %style,$(call base,$(1))),--style,--model) $(notdir $(1)) $$(CURDIR)/out/gen/
endef
$(foreach h,$(GENH),$(eval $(call GEN_RULE,$(h))))

out/gen/%.moc: src/%.cpp
	@mkdir -p out/gen
	moc $(DEFS) $(INCS) $< -o $@
out/gen/%.o: out/gen/%.cpp
	$(CXX) $(CFLAGS) $(INCS) -c -o $@ $<

objs: $(OBJS)
.PHONY: objs
.SECONDARY:

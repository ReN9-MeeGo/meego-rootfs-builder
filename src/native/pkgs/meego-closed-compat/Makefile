# Cross build of all libraries: make && make install DESTDIR=...
A      := aarch64-linux-gnu
CXX    := $(A)-g++
CC     := $(A)-gcc
MOC    := /usr/lib/$(A)/qt4/bin/moc
LIBDIR := /usr/lib/$(A)
Q      := /usr/include/qt4
H      := include/meego-closed
INCS   := -I. $(foreach d,. cellular-qt devicelock,-I$(H)/$(d)) -I$(Q) \
          $(foreach m,QtCore QtGui QtDBus QtMobility QtContacts,-I$(Q)/$(m)) -I/usr/include/meegotouch
FLAGS  := -O2 -g -fPIC -Wall
QTDEFS := -DQT_SHARED -DQT_NO_DEBUG -DQT_CORE_LIB -DQT_GUI_LIB -D_REENTRANT -Wno-template-id-cdtor -Wno-deprecated-declarations
QT     := -lQtDBus -lQtCore
M      := -lmeegotouchcore -lQtGui -lQtCore

# soname, units (moc_X is the moc output of a header), libraries
SONAMES := libcellular-qt.so.1 libSimlockQt.so.0 libdevicelock.so.0 libtuiclient.so.0 libmngfclient.so.0 libndefhelper.so.1 \
           libcontactswidgets.so.0 libcontentmanager.so.0 libphoneactivation.so.0 libsysinfo.so.0 libcreds.so.2 \
           libaegis_certman.so.0 libaegis_crypto.so.1
U_libcellular-qt.so.1     := cellular calltimers networkcell networkregistration radioaccess sim supplementaryservices systemcontrol \
                             moc_calltimers moc_networkcell moc_networkregistration moc_radioaccess moc_sim \
                             moc_supplementaryservices moc_systemcontrol
U_libSimlockQt.so.0       := simlockqt moc_simlock
U_libdevicelock.so.0      := devicelockif moc_devicelockif moc_devicelock
U_libtuiclient.so.0       := tuiclient moc_client moc_transfer
U_libmngfclient.so.0      := mngfclient moc_mngfclient
U_libndefhelper.so.1      := ndefhelper
U_libcontactswidgets.so.0 := contactswidgets contactdetailselector
U_libcontentmanager.so.0  := contentmanager moc_ContentItemsSheet
U_libphoneactivation.so.0 := phoneactivation
U_libsysinfo.so.0         := sysinfo
U_libcreds.so.2           := creds
U_libaegis_certman.so.0   := aegis_certman
U_libaegis_crypto.so.1    := aegis_crypto
L_libcontactswidgets.so.0 := -lQtContacts $(M)
L_libcontentmanager.so.0  := $(M)

vpath %.h $(H) $(H)/cellular-qt/CellularQt $(H)/devicelock $(H)/TransferUI

all: $(SONAMES)

.SECONDEXPANSION:
$(SONAMES): $$(addsuffix .o,$$(U_$$@))
	$(CXX) $(LDFLAGS) -shared -Wl,-soname,$@ -Wl,--as-needed -Wl,-z,defs -o $@ $^ $(or $(L_$@),$(QT))
	ln -sf $@ $(firstword $(subst .so.,.so ,$@))

%.o: %.cpp
	@! grep -q '^.include "$*.moc"' $< || $(MOC) $< -o $*.moc
	$(CXX) $(CPPFLAGS) -std=gnu++98 $(FLAGS) $(QTDEFS) $(INCS) -c -o $@ $<
%.o: %.c
	$(CC) $(CPPFLAGS) $(FLAGS) -c -o $@ $<
moc_%.cpp: %.h
	$(MOC) -DQT_CORE_LIB $< -o $@

install:
	mkdir -p $(DESTDIR)$(LIBDIR) $(DESTDIR)/usr/include
	cp -d $(SONAMES) $(sort $(foreach s,$(SONAMES),$(firstword $(subst .so.,.so ,$(s))))) $(DESTDIR)$(LIBDIR)/
	cp -r $(H) $(DESTDIR)/usr/include/

.PHONY: all install

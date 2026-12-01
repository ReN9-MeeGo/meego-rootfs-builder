# droidmedia-host runs on the UT host (arm64); libdroidmedia-remote.so goes into the MeeGo
# container (armhf). Override the compilers for your toolchains.
HOST_CC      ?= aarch64-linux-gnu-gcc
CONTAINER_CC ?= arm-linux-gnueabihf-gcc
CFLAGS       ?= -O2 -Wall -Wno-unused-parameter
CPPFLAGS     += -Idroidmedia

all: droidmedia-host libdroidmedia-remote.so

droidmedia-host: host.c protocol.h droidmedia/hybris.c
	$(HOST_CC) -std=gnu99 $(CPPFLAGS) $(CFLAGS) -o $@ host.c droidmedia/hybris.c -ldl -lpthread

libdroidmedia-remote.so: client.c protocol.h
	$(CONTAINER_CC) -std=gnu99 $(CPPFLAGS) $(CFLAGS) -fPIC -shared -fvisibility=hidden \
	  -Wl,-soname,libdroidmedia-remote.so -o $@ client.c -lpthread

clean:
	rm -f droidmedia-host libdroidmedia-remote.so

.PHONY: all clean

# Wi-Fi connection type, a plugin of libconinetdui. Written after Nokia's closed
# libwlaniaptype.so (conn-dui-settings-wlan 0.119.1), same behaviour but not byte-matching.
LIB := libwlaniaptype.so
XFLAGS := -fno-exceptions
XINC = -I$(CURDIR)/../conwlandui/src -I$(CURDIR)/../coninetdui/src -I$(CURDIR)/../conndui/src

# Bluemote BLE: app + BLE HID daemon (BTstack 1.8.3), Theos, iOS 6.1 SDK, armv7 (iPhone 4s)
export ARCHS = armv7
export TARGET = iphone:clang:6.1:6.0
GO_EASY_ON_ME = 1
VARIANT ?= ble
export THEOS_LAYOUT_DIR_NAME = layout-$(VARIANT)

include $(THEOS)/makefiles/common.mk

APPLICATION_NAME = Bluemote
Bluemote_FILES = main.m AppDelegate.m MainViewController.m SettingsViewController.m PairViewController.m StatusTitleView.m TrackpadView.m KeyboardView.m MediaView.m UIHelpers.m bluemote_core.c
Bluemote_FRAMEWORKS = UIKit Foundation CoreGraphics CoreFoundation QuartzCore AudioToolbox
Bluemote_CFLAGS = -std=gnu99 -Wno-error
ifeq ($(VARIANT),classic)
Bluemote_CFLAGS += -DBM_CLASSIC
endif

# runs as root under launchd and owns the Bluetooth chip
TOOL_NAME = BluemoteDaemon
BLE = $(CURDIR)/ble
ifeq ($(VARIANT),classic)
BluemoteDaemon_FILES = classic/daemon.c ble/port/hci_transport_h4_iphone.c ble/port/btstack_control_iphone.m ble/SpringBoardAccess/SpringBoardAccess.c ble/bt/ad_parser.c ble/bt/btstack_hid_parser.c ble/bt/btstack_linked_list.c ble/bt/btstack_memory.c ble/bt/btstack_memory_pool.c ble/bt/btstack_ring_buffer.c ble/bt/btstack_run_loop.c ble/bt/btstack_run_loop_posix.c ble/bt/btstack_tlv.c ble/bt/btstack_tlv_posix.c ble/bt/btstack_util.c ble/bt/hci.c ble/bt/hci_cmd.c ble/bt/hci_dump.c ble/bt/hci_dump_posix_stdout.c ble/bt/hci_event.c ble/bt/hci_event_builder.c ble/bt/l2cap.c ble/bt/l2cap_signaling.c classic/bt/classic/btstack_link_key_db_tlv.c classic/bt/classic/hid_device.c classic/bt/classic/sdp_server.c classic/bt/classic/sdp_util.c
BluemoteDaemon_CFLAGS = -std=gnu99 -iquote $(CURDIR)/classic -iquote $(CURDIR)/classic/bt -I$(CURDIR)/classic/bt -iquote $(BLE)/bt -iquote $(BLE)/port -I$(BLE)/bt -Wno-deprecated-declarations -Wno-error
else
BluemoteDaemon_FILES = ble/daemon.c ble/port/hci_transport_h4_iphone.c ble/port/btstack_control_iphone.m ble/SpringBoardAccess/SpringBoardAccess.c \
	ble/bt/ad_parser.c \
	ble/bt/ble/att_db.c \
	ble/bt/ble/att_dispatch.c \
	ble/bt/ble/att_server.c \
	ble/bt/ble/gatt-service/battery_service_server.c \
	ble/bt/ble/gatt-service/device_information_service_server.c \
	ble/bt/ble/gatt-service/hids_device.c \
	ble/bt/ble/le_device_db_tlv.c \
	ble/bt/ble/sm.c \
	ble/bt/btstack_crypto.c \
	ble/bt/btstack_hid_parser.c \
	ble/bt/btstack_linked_list.c \
	ble/bt/btstack_memory.c \
	ble/bt/btstack_memory_pool.c \
	ble/bt/btstack_ring_buffer.c \
	ble/bt/btstack_run_loop.c \
	ble/bt/btstack_run_loop_posix.c \
	ble/bt/btstack_tlv.c \
	ble/bt/btstack_tlv_posix.c \
	ble/bt/btstack_util.c \
	ble/bt/hci.c \
	ble/bt/hci_cmd.c \
	ble/bt/hci_dump.c \
	ble/bt/hci_dump_posix_stdout.c \
	ble/bt/hci_event.c \
	ble/bt/hci_event_builder.c \
	ble/bt/l2cap.c \
	ble/bt/l2cap_signaling.c \

BluemoteDaemon_CFLAGS = -std=gnu99 -iquote $(BLE) -iquote $(BLE)/bt -iquote $(BLE)/port -I$(BLE)/bt -Wno-deprecated-declarations -Wno-error
endif
BluemoteDaemon_FRAMEWORKS = Foundation CoreFoundation
BluemoteDaemon_PRIVATE_FRAMEWORKS = IOKit

# same API as a dylib, for python/bluemote.py
LIBRARY_NAME = libbluemote
libbluemote_FILES = bluemote_core.c
libbluemote_CFLAGS = -std=gnu99 -Wno-error
libbluemote_INSTALL_PATH = /usr/lib

include $(THEOS_MAKE_PATH)/application.mk
include $(THEOS_MAKE_PATH)/tool.mk
include $(THEOS_MAKE_PATH)/library.mk

internal-stage::
	$(ECHO_NOTHING)chmod 0755 $(THEOS_STAGING_DIR)/DEBIAN/postinst $(THEOS_STAGING_DIR)/DEBIAN/prerm 2>/dev/null || true$(ECHO_END)

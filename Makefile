ifndef PS5_PAYLOAD_SDK
$(error Set PS5_PAYLOAD_SDK to your installed ps5-payload-sdk directory)
endif
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

CFLAGS := -O2 -Wall -Wextra -Werror
UPDATER_DEPS ?= $(CURDIR)/.updater-deps
CFLAGS += -I$(UPDATER_DEPS)/include
LDLIBS := -lSceFsInternalForVsh -lSceNotification -lSceSystemService -lSceIpmi -lSceAppInstUtil -lpthread $(UPDATER_DEPS)/lib/libcurl.a $(UPDATER_DEPS)/lib/libmbedtls.a $(UPDATER_DEPS)/lib/libmbedx509.a $(UPDATER_DEPS)/lib/libmbedcrypto.a

all: ps5saveplus.elf

ps5saveplus.elf: main.c launcher_installer.c launcher/param.json notification_icon.h usb_storage.h usb_io.h ps5_at.h usb_migrate.h legacy_import.h updater.h pldmgr_update.h pldmgr_json.h update_format.h updater_ca.pem $(UPDATER_DEPS)/.ready backup.conf backup_progress.h title_activity.h change_index.h dashboard.h dashboard_browser.h dashboard_editor.h ps5save_i18n.h dashboard/index.html VERSION
	$(CC) $(CFLAGS) main.c $(LDLIBS) -o $@

$(UPDATER_DEPS)/.ready: tools/build-updater-deps.sh
	PS5_PAYLOAD_SDK="$(PS5_PAYLOAD_SDK)" sh tools/build-updater-deps.sh "$(UPDATER_DEPS)"

CA_BUNDLE ?= /etc/ssl/certs/ca-certificates.crt
updater_ca.pem:
	cp "$(CA_BUNDLE)" $@

.PHONY: all clean test
test:
	sh tests/run-host-tests.sh

clean:
	rm -f ps5saveplus.elf

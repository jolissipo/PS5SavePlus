<img src="notification.png" width="128" height="128" alt="PS5Save+ icon" />

# PS5Save+

**Automatic save backups for jailbroken PS5 consoles — with a dashboard to keep everything under control.**

PS5Save+ is a fork of [PS5Save](https://github.com/heni0xyz/PS5Save), incorporating the latest [upstream v4 release](https://github.com/heni0xyz/PS5Save/releases/tag/v4), including the fix for unnecessary full backups after cold boot and Rest Mode. It retains automatic incremental backups, daily snapshots and game-aware protection, and adds a local web dashboard, multi-USB management and built-in payload updates.

## Features

- **A web dashboard.** See backup status, free space and backup frequency from the PS5 or any browser on your local network. Browse current backups and daily snapshots independently. Recent activity shows five meaningful events by default (expand to 25); repeated problems are grouped and no-change checks are omitted. Use **View logs / Close logs** for troubleshooting.
- **Less intrusive notifications.** Meaningful progress, completion and error alerts, with console-language support and options to reduce interruptions during games.
- **Multi-USB management.** Remember the selected backup installation by its persistent identity, not its mount path. Follow USB renumbering automatically, including after a reboot, and pause backups if the selected drive is absent. Select another drive in Settings to transfer a complete backup; transfers are verified byte-for-byte and interrupted transfers can reuse verified files.
- **Settings without editing files.** Change backup options in the dashboard after entering a pairing code shown on the console. Each browser has its own temporary editing session.
- **Rest-mode recovery.** The dashboard and backup service recover after the console wakes, provided the payload process remains active. Automatic idle standby is inhibited during file copies; explicit rest commands remain possible.
- **Payload updates.** Check automatically at startup or manually in the dashboard. Installation requires approval unless you explicitly enable automatic installation at startup. PS5 firmware is never updated.
- **One payload, one shortcut.** The ELF runs the backup service and dashboard and installs a PS5 home-screen shortcut if needed.

Backups cover decrypted PS4/PS5 saves, original encrypted save files, trophies and optional emulator folders. Saves belonging to active games are deferred until they can be copied safely.

## Get started

Connect a writable **exFAT USB drive** with enough space for your backups.

### Install with Payload Manager (recommended for managed updates)

Add **PS5Save+ Repository** to [Payload Manager](https://github.com/itsPLK/ps5-payload-manager) (v0.6.5 or later):

```text
https://github.com/jolissipo/PS5SavePlus/releases/latest/download/ps5saveplus.json
```

Install PS5Save+ from this catalog and enable autoload if desired. Launch the installed payload. Keep only one PS5Save+ installation active.

### Install manually

Download the ELF from [Releases](https://github.com/jolissipo/PS5SavePlus/releases/latest) and load it with a compatible PS5 payload loader. Configure autoload separately if desired.

### Open the dashboard

Open the **PS5Save+** shortcut on the console, or visit `http://<PS5-IP>:8755/` from a browser on your local network. To change options, select **Settings → Unlock settings** and enter the six-digit pairing code shown on the console.

Backups start automatically, then run at the configured interval (30 seconds by default). Settings are temporarily disabled during backup operations and USB transfers. The dashboard remains available.

## Preferences

**Pause automatic backups** is intended for save restoration, manual maintenance and troubleshooting. A backup already in progress finishes safely. The pause persists across console restarts; turn the option off to resume. Backups are enabled by default.

## PS5Save+ updates

The payload checks for new versions at startup. Click the refresh icon beside the version to check manually. Choose **Update now** to install an available version, or ignore the offer.

**Settings → PS5Save+ updates → Automatically install payload updates** is **off by default**. When enabled, fresh newer releases detected at startup can be installed automatically. Manual checks and cached offline offers always require explicit approval. This setting never updates PS5 system software.

Both update methods use the public `ps5saveplus.json` catalog, which includes the release version, ELF byte count, SHA-256 and logo. The local updater verifies HTTPS, SHA-256, ELF format and embedded release identity. Installation waits until backup work is idle.

- **Catalog installation:** the Dashboard uses the documented Payload Manager API to update the existing slot and launch the approved version. The autoload slot is preserved. If the manager API is unavailable for a recognized managed installation, standalone fallback is refused. API v1 cannot pin the requested version; the dashboard verifies the returned version before launching.
- **Standalone installation:** confirmed updates are cached under `/user/data/ps5saveplus/updates/`. A beta bootstrap starts the confirmed local version before initializing services, including offline. A compatible local loader on TCP port 9021 is required. Failed handoffs retain or recover the known-good version. Keep a working ELF for manual recovery.

Network failures do not proactively stop backups. Update checks and downloads do not require a mounted USB. Both preferences are stored internally and require the pairing code to change.

### Migrating a pre-public alpha installation

The first public beta uses a new catalog URL. In Payload Manager, disable autoload for the old PS5Save+ slot, uninstall only that payload, remove its old catalog source, then add the new URL above and install/enable the beta. For manual autoload, replace the old bootstrap ELF with the beta once.

Do not delete USB backup data or internal PS5Save+ settings. The old alpha updater and catalog URL are retired. A new catalog URL creates a new slot. Previous update settings do not grant consent for automatic installation.

## Your backups and settings

On a fresh installation, PS5Save+ offers to import the detected upstream backups in the Dashboard. Unlock Settings and choose **Import backups** or **Start fresh**. PS5Save+ can copy the original PS5Save USB layout (`backup/`, `backup_daily/`, `backup.conf`, and an optional `backup.conf.bak`) into `ps5save-plus/`. It verifies the staged copy before publishing it and leaves the original files unchanged. Additional USB space is required. Existing PS5Save+ installations are never automatically merged with upstream data.

Backup data, configuration and history are stored on the selected USB drive:

```text
/mnt/usbN/ps5save-plus/
├── backup.conf             # Configuration
├── backup/                 # Current backups
├── backup_daily/           # Daily snapshots
├── events.log              # Diagnostics
└── history.tsv             # Backup history
```

### Default configuration

PS5Save+ creates `backup.conf` automatically on the selected USB drive if it does not already exist. Common options can be changed through **Settings** in the dashboard, without editing the file directly.

<details>
<summary>Preview the default backup.conf</summary>

```ini
# Destination and backup frequency
backup_usb_device=auto
backup_debug_logs=false
backup_interval_seconds=30

# Console notifications
backup_notifications=all
backup_notifications_in_game=false

# Saved data
backup_ps4_saves=true
backup_ps5_saves=true
backup_encrypted_saves=true
backup_ps4_trophies=true
backup_ps5_trophies=true

# Size limit and daily snapshots
max_title_size_mb=4096
daily_snapshots_to_keep=3

# Optional emulator paths (remove # to enable)
#/data/PCSX2/Mcd001.ps2
#/data/PCSX2/Mcd002.ps2
```

</details>

The complete file, including examples for other emulators, is available in [`backup.conf`](backup.conf). The key settings are:

- **USB drive:** `auto` keeps the remembered backup installation even when the console renumbers its mount point. Use Settings to select a currently listed destination and request a verified transfer. A saved legacy `/mnt/usbN` value is not a migration command. If the selected USB is absent, backups pause until it returns, including after a reboot.
- **Diagnostic logs:** `backup_debug_logs=true` enables detailed metadata, progress and recopy diagnostics; default `false` keeps the event log concise.
- **Check interval:** `backup_interval_seconds` accepts **30–3600 seconds**. The first check runs when the payload starts.
- **Notifications:** choose `all`, `errors` or `off`. Set `backup_notifications_in_game=true` to allow routine notifications during gameplay.
- **What to back up:** each PS4/PS5 saves, encrypted saves and trophies option accepts `true` or `false`.
- **Snapshots and file size:** `daily_snapshots_to_keep` accepts **0–10** (0 disables snapshots). `max_title_size_mb` is the per-title save-image limit in decimal MB.
- **Custom emulator files:** add one absolute path per line, without a setting name. Lines beginning with `#` are ignored; remove it to enable a listed path.

### Advanced editing

**Settings → Advanced settings · Edit backup.conf** opens the complete configuration file. This is intended mainly for custom emulator paths or settings not exposed in the standard controls.

**Be careful:** **Save entire configuration** saves the whole edited file, not just one option. Preserve the existing settings and custom paths, use the correct `key=value` format for named options, and check paths before saving. Invalid settings or paths are rejected; after a successful save, the previous configuration is kept as `backup.conf.bak`. For ordinary changes, use the standard dashboard controls instead.

A transfer to another USB drive preserves the original data until the destination has been verified and its new identity recorded. USB file operations are bound to opened mount directories; a topology change interrupts the operation rather than following the reassigned mount path. If the transfer stops, the next attempt checks the temporary files before reusing or replacing them. An existing backup installation on the destination is never overwritten.

## Important notes

- **Compatibility:** previous versions tested on PS5 firmware **11.60**, including recovery after rest mode. v0.2b still requires physical-console validation of managed and standalone update, import, pause/resume and loader handoff paths. Other firmware versions have not been verified here.
- **Internal state:** PS5Save+ keeps its settings, USB selection, notification icon and verified updates under `/user/data/ps5saveplus/`. The prior validated `active-usb` selection is copied from the old directory if needed. Old files are not removed. Temporary save images use `/data/ps5saveplus-tmp`. The shared instance lock and mount point remain intentionally compatible with upstream to prevent concurrent save mounting.
- **USB identity:** `.ps5save-active` contains a randomly generated installation ID; `/user/data/ps5saveplus/active-usb` remembers the selected ID. No backup data is stored internally. If duplicate IDs or ambiguous legacy installations are found, disconnect the other drives and retry. A queued transfer is not replayed after reboot.
- **Power:** HDMI-CEC or a manual command can still put the console into rest mode. After a full reboot, the ELF must be launched again unless your loader handles autoload.
- **Access:** the dashboard uses HTTP on port **8755**. Keep it on a trusted local network; do not expose it to the internet.
- **Incremental checks:** device ID changes after reboot or USB remount do not by themselves force a new backup. Ordinary files with ambiguous metadata changes are checked byte-for-byte before reuse. Decrypted saves use the upstream v4 image-stamp policy (size, mtime and inode); this is not a full integrity scan. Existing indexes and snapshots remain compatible.
- **Restore:** the dashboard lets you browse backups but does not restore saves. File verification during USB transfer compares the two copies; it does not prove that an original save is valid.

## Build

Requires the [PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk) v0.50, clang/lld, make, curl, a trusted CA bundle, pkg-config, tar, xz and bzip2. The first build fetches pinned Mbed TLS and curl sources, verifies their SHA-256 hashes, builds static updater dependencies and embeds the local CA bundle (override with `CA_BUNDLE`).

```sh
make PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk
sh tests/run-host-tests.sh
```

GitHub Actions runs the host tests, compiles the PS5 ELF and publishes validated releases.

## Credits and licence

Based on **[PS5Save by heni0xyz](https://github.com/heni0xyz/PS5Save)** and its upstream contributors, including @widuruwana's [v4 incremental backup correction](https://github.com/heni0xyz/PS5Save/pull/10). Rest-mode HTTP recovery follows techniques used by [PLDMGR](https://github.com/itsPLK/ps5-payload-manager) and [PKG Manager](https://github.com/itsPLK/ps5-pkg-manager); idle-timer maintenance follows the approach in [KeepAwake](https://github.com/mortyzip/KeepAwake).

Licensed under [GPL-3.0](LICENSE).

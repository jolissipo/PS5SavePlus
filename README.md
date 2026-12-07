<img src="notification.png" width="128" height="128" alt="PS5Save+ icon" />

# PS5Save+

**Automatic save backups for jailbroken PS5 consoles — with a dashboard to keep everything under control.**

PS5Save+ builds on [PS5Save](https://github.com/heni0xyz/PS5Save). It retains the original project's automatic incremental backups, daily snapshots and game-aware protection, and adds easier management, smarter notifications and support for multiple USB drives.

## What it adds

- **A web dashboard.** See backup status, free space and backup frequency from the PS5 or any browser on your local network. Browse current backups and daily snapshots independently. Recent activity shows five meaningful events by default (expand to 25); repeated problems are grouped and no-change checks are omitted. Use **View logs / Close logs** for troubleshooting.
- **Less intrusive notifications.** Meaningful progress, completion and error alerts, with console-language support and options to reduce interruptions during games.
- **Multi-USB management.** Remember the selected backup installation by its persistent identity, not its mount path. Follow USB renumbering automatically, including after a reboot, and pause backups if the selected drive is absent. Select another drive in Settings to transfer a complete backup; transfers are verified byte-for-byte and interrupted transfers can reuse verified files.
- **Settings without editing files.** Change backup options in the dashboard after entering a pairing code shown on the console. Each browser has its own temporary editing session.
- **Rest-mode recovery.** The dashboard and backup service recover after the console wakes, provided the payload process remains active. Automatic idle standby is inhibited during file copies; explicit rest commands remain possible.
- **Built-in update checks.** Automatically check GitHub when the payload starts, or use the refresh icon next to the running version. If a newer release is available, choose **Update now** to download and install it, or explicitly opt into automatic installation at startup in Settings.
- **One payload, one shortcut.** The ELF runs the backup service and dashboard and installs a PS5 home-screen shortcut if needed.

Backups cover decrypted PS4/PS5 saves, original encrypted save files, trophies and optional emulator folders. Saves belonging to active games are deferred until they can be copied safely.

## Get started

1. Connect a writable **exFAT USB drive** with enough space for your saves.
2. Download **[PS5Save+ latest release](https://github.com/jolissipo/PS5SavePlus/releases/latest)** and load the ELF with a compatible PS5 payload loader.
3. Open the **PS5Save+** shortcut on the console, or visit `http://<PS5-IP>:8755/` from your local network.
4. To change options, select **Settings → Unlock settings** and enter the six-digit code shown on the console.

Backups start automatically when the payload launches, then run at the configured interval (30 seconds by default). The dashboard stays available during backups and USB transfers, while **Settings is temporarily disabled** until the operation finishes.

## PS5Save+ updates

**Settings → PS5Save+ updates** controls optional automatic installation of newer payload releases at startup. Checks at startup and manual checks remain available regardless of this setting. Manual checks always require explicit approval; cached offline offers also require approval. Automatic installation defaults to off, including on migration from alpha versions. This never updates PS5 system software. Under **Preferences**, **Pause automatic backups** is intended for save restoration, manual backup maintenance and troubleshooting. Any current backup finishes safely. Backups remain paused across PS5 restarts until the option is turned off; the Dashboard stays available. Both preferences are stored internally and require the existing pairing code to change.

From v0.1.7-alpha, the built-in updater checks this repository's latest published release automatically at startup. Click the refresh icon immediately beside the version to check again.

- If you already have the latest version, a brief inline message confirms it.
- If a new version is available, its version number and **Update now** appear beside the icon. You can ignore the offer and continue using your current version.
- Selecting **Update now** downloads and installs the offered version; automatic startup installation requires the separate opt-in. HTTPS, SHA-256, ELF format and embedded release identity are verified before the local loader receives it. Installation waits until backup work is idle.

Checks and update downloads do not need a mounted USB. Network or download failures do not proactively stop the backup service. Verified standalone updates are cached as versioned ELF files at `/user/data/ps5saveplus/updates/`. Candidate, confirmed installation, previous installation and handoff metadata are kept separately; a compatible running local ELF loader on TCP port 9021 is required to launch them.

**Payload Manager (0.6.5 or newer):** add the custom repository URL `https://github.com/jolissipo/PS5SavePlus/releases/latest/download/ps5saveplus-catalog.json`, install PS5Save+ from that catalog, and select it for autoload. Remove the old local copy from autoload. For a uniquely identified catalog installation, the Dashboard uses the documented API to update the stored slot and launch the approved version; it never edits Payload Manager directories. Rechecks guard against changed offers, but API v1 cannot pin a version in the update request. If the catalog changes during the request, an unexpected installed version is reported rather than deliberately launched. Manual imports can use standalone updates if no managed installation has been recorded. Once a managed installation is detected, a missing, disabled or ambiguous Payload Manager API blocks updates rather than silently switching modes. Keep the same catalog URL and update the existing slot; if the API is disabled, enable it in Payload Manager or update from its own interface.

**Transition to v0.1.9-alpha:** if installed from the Payload Manager catalog, update once from Payload Manager itself, then launch the new ELF (or reboot with its existing autoload entry). The v0.1.8 Dashboard cannot parse the new short catalog label `v0.1.9a`. From v0.1.9, the API adapter normalizes compact alpha labels to canonical release tags before checking or launching updates. The ELF, manifest and GitHub release retain the full tag. Independent installations continue to use the canonical manifest. The same catalog now supplies the original PS5Save+ logo.

**Transition to the first public beta (v0.2b):** alpha builds recognize only alpha and older stable tags. Update the existing catalog slot in Payload Manager once, or replace the manual bootstrap ELF with the beta once. Do not expect alpha Dashboard updates or alpha offline bootstraps to recognize beta tags. The beta uses the same compact release tag for GitHub, the ELF, the Dashboard, the update manifest and the catalog. Historic alpha tags remain recognized for comparison and migration. The legacy update setting is not consent for automatic installation; backup pause preferences are retained.

**Existing manual autoload setups:** replace the original ELF with v0.1.8-alpha once. From that version, the bootstrap checks the confirmed local installation before starting the Dashboard or backups; this works offline and regardless of the automatic installation setting. A failed transfer leaves the bootstrap running. If a handed-off process never confirms startup, the next boot avoids that version and can use a previous confirmed local release. The original autoload file remains untouched. Keep a known-good ELF for manual recovery. Older bootstrap ELFs cannot be corrected retroactively.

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

Based on **[PS5Save by heni0xyz](https://github.com/heni0xyz/PS5Save)** and its upstream contributors, including the [v4 incremental backup correction](https://github.com/heni0xyz/PS5Save/pull/10). Rest-mode HTTP recovery follows techniques used by [PLDMGR](https://github.com/itsPLK/ps5-payload-manager) and [PKG Manager](https://github.com/itsPLK/ps5-pkg-manager); idle-timer maintenance follows the approach in [KeepAwake](https://github.com/mortyzip/KeepAwake).

Licensed under [GPL-3.0](LICENSE).

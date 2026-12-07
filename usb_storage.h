/* PS5Save+ USB selection. Only mounted /mnt/usb0..7 are eligible.
 * Never use internal PS5 storage as the destination for backup data. */
#ifndef PS5SAVE_USB_STORAGE_H
#define PS5SAVE_USB_STORAGE_H
#include "ps5_at.h"
#define STORAGE_USB_SLOTS 8
#ifndef STORAGE_USB_PREFIX
#define STORAGE_USB_PREFIX "/mnt/usb"
#endif
#define STORAGE_ACTIVE_MARKER ".ps5save-active"

static atomic_int storage_migrating;
static atomic_uint storage_migration_percent;
static pthread_mutex_t storage_change_lock = PTHREAD_MUTEX_INITIALIZER;
static char storage_move_error[256] = "";
/* Bitset of USB slots containing an existing backup installation at startup. */
static unsigned storage_existing_usb_mask;
/* The launcher now uses the same events.log as the backup engine. */

static int storage_usb_number(const char *path) {
  size_t prefix = strlen(STORAGE_USB_PREFIX);
  if(!path || strncmp(path, STORAGE_USB_PREFIX, prefix) ||
     path[prefix] < '0' || path[prefix] > '7' ||
     path[prefix + 1] != '\0') return -1;
  return path[prefix] - '0';
}

static void storage_set_paths(const char *root) {
  snprintf(storage_usb_path, sizeof storage_usb_path, "%s", root);
  snprintf(storage_root_path, sizeof storage_root_path, "%s/ps5save-plus", root);
  snprintf(storage_conf_path, sizeof storage_conf_path, "%s/backup.conf", STORAGE_ROOT);
  snprintf(storage_backup_path, sizeof storage_backup_path, "%s/backup", STORAGE_ROOT);
  snprintf(storage_daily_path, sizeof storage_daily_path, "%s/backup_daily", STORAGE_ROOT);
  snprintf(storage_legacy_conf, sizeof storage_legacy_conf, "%s/backup.conf", root);
  snprintf(storage_legacy_bak, sizeof storage_legacy_bak, "%s/backup.conf.bak", root);
  snprintf(storage_legacy_backup, sizeof storage_legacy_backup, "%s/backup", root);
  snprintf(storage_legacy_daily, sizeof storage_legacy_daily, "%s/backup_daily", root);
  snprintf(storage_conf_bak, sizeof storage_conf_bak, "%s/backup.conf.bak", STORAGE_ROOT);
  snprintf(storage_conf_part, sizeof storage_conf_part, "%s/backup.conf.part", STORAGE_ROOT);
  snprintf(storage_log_path, sizeof storage_log_path, "%s/events.log", STORAGE_ROOT);
  snprintf(storage_log_rotated, sizeof storage_log_rotated, "%s/events.log.1", STORAGE_ROOT);
  snprintf(storage_history_path, sizeof storage_history_path, "%s/history.tsv", STORAGE_ROOT);
  snprintf(storage_history_rotated, sizeof storage_history_rotated, "%s/history.tsv.1", STORAGE_ROOT);
  snprintf(storage_index_path, sizeof storage_index_path, "%s/.ps5save-index", BACKUP_ROOT);
  snprintf(storage_index_part, sizeof storage_index_part, "%s/.ps5save-index.part", BACKUP_ROOT);
  snprintf(storage_installer_log, sizeof storage_installer_log, "%s/launcher-installer.log", STORAGE_ROOT);
}

static int storage_usb_online(const char *root, uint64_t *free_bytes,
                              uint64_t *total_bytes) {
  if(storage_usb_number(root) < 0) return 0;
  struct stat st;
  struct statfs fs;
  if(lstat(root, &st) || !S_ISDIR(st.st_mode) ||
     statfs(root, &fs)) return 0;
#ifndef PS5SAVE_USB_TEST
  /* /mnt/usbN without a mounted drive can be an internal placeholder. */
  if(strcmp(fs.f_mntonname, root) || (fs.f_flags & MNT_RDONLY)) return 0;
#endif
  if(free_bytes) *free_bytes = (uint64_t)fs.f_bavail * (uint64_t)fs.f_bsize;
  if(total_bytes) *total_bytes = (uint64_t)fs.f_blocks * (uint64_t)fs.f_bsize;
  return 1;
}


/* The marker is a random installation ID, not a mount name. The console
 * remembers the active ID even if its volume is absent at the next boot. */
#ifndef STORAGE_STATE_DIR
#define STORAGE_STATE_DIR PS5SAVEPLUS_DATA_DIR
#define STORAGE_LEGACY_STATE_DIR PS5SAVEPLUS_LEGACY_DATA_DIR
#endif
#define STORAGE_STATE_FILE "active-usb"
#define STORAGE_ID_LEN 32

typedef struct {
  int fd;
  char path[PATH_MAX];
  dev_t dev;
  ino_t ino;
} storage_pin_t;

static storage_pin_t storage_active_pin = {.fd = -1};
static storage_pin_t storage_target_pin = {.fd = -1};
static storage_pin_t storage_pending_pin = {.fd = -1};
static storage_pin_t storage_offers[STORAGE_USB_SLOTS] = {
  {.fd=-1},{.fd=-1},{.fd=-1},{.fd=-1},
  {.fd=-1},{.fd=-1},{.fd=-1},{.fd=-1}
};
static char storage_offer_ids[STORAGE_USB_SLOTS][STORAGE_ID_LEN+1];
static time_t storage_offer_expiry[STORAGE_USB_SLOTS];
static pthread_mutex_t storage_pin_lock = PTHREAD_MUTEX_INITIALIZER;
/* Serialize path changes with dashboard GETs and persistent log writes.
 * A pinned mount descriptor is also required for every USB file operation. */
static pthread_mutex_t storage_view_lock = PTHREAD_MUTEX_INITIALIZER;
static char storage_active_id[STORAGE_ID_LEN+1];
static int storage_selection_loaded;
static int storage_selection_invalid;
/* Status is also visible without a writable USB. */
static atomic_int storage_status_reason;
static atomic_int storage_status_errno;
enum { STORAGE_OK, STORAGE_NO_MOUNT, STORAGE_PIN_FAILED, STORAGE_ID_MISSING,
       STORAGE_AMBIGUOUS, STORAGE_STATE_INVALID, STORAGE_MARKER_INVALID,
       STORAGE_PREPARE_FAILED, STORAGE_ID_WRITE_FAILED };
static inline void storage_diagnostic(int why,int error) {
  atomic_store(&storage_status_errno,error);atomic_store(&storage_status_reason,why);
}
static inline const char *storage_diagnostic_text(void) {
  switch(atomic_load(&storage_status_reason)) {
    case STORAGE_NO_MOUNT: return "No writable mounted USB detected";
    case STORAGE_PIN_FAILED: return "USB detected but its directory could not be opened safely";
    case STORAGE_ID_MISSING: return "Remembered backup USB not found";
    case STORAGE_AMBIGUOUS: return "Multiple matching backup USBs; selection is ambiguous";
    case STORAGE_STATE_INVALID: return "Internal USB identity file is invalid or unreadable";
    case STORAGE_MARKER_INVALID: return "USB identity marker is invalid or unreadable";
    case STORAGE_PREPARE_FAILED: return "Could not prepare the backup directory or configuration";
    case STORAGE_ID_WRITE_FAILED: return "Could not persist the USB identity";
    default: return "USB ready";
  }
}

static void storage_pin_close(storage_pin_t *p) {
  if(p->fd >= 0) close(p->fd);
  p->fd = -1;
}

static int storage_pin_matches(const storage_pin_t *p) {
  struct stat st, held;
  if(p->fd < 0 || !storage_usb_online(p->path, NULL, NULL) ||
     stat(p->path, &st) || fstat(p->fd, &held)) return 0;
  return S_ISDIR(held.st_mode) && st.st_dev == p->dev &&
         st.st_ino == p->ino && held.st_dev == p->dev &&
         held.st_ino == p->ino;
}

static int storage_pin_open(const char *path, storage_pin_t *p) {
  struct stat st;
  memset(p, 0, sizeof *p);
  p->fd = -1;
  if(!storage_usb_online(path, NULL, NULL)) return -1;
  p->fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
  if(p->fd < 0) return -1;
  /* statfs(path) was already checked by storage_usb_online. Confirm the
   * opened root using stat/fstat identity; do not require a second mount-name
   * query through a directory fd on Sony exFAT. */
  if(fstat(p->fd, &st) || !S_ISDIR(st.st_mode)) {
    int saved=errno;storage_pin_close(p);errno=saved?saved:ENOTDIR;return -1;
  }
  snprintf(p->path, sizeof p->path, "%s", path);
  p->dev = st.st_dev; p->ino = st.st_ino;
  if(!storage_pin_matches(p)) { storage_pin_close(p); return -1; }
  return 0;
}

static int storage_random_id(char out[STORAGE_ID_LEN+1]) {
  unsigned char bytes[16];
  int fd = open("/dev/urandom", O_RDONLY);
  if(fd < 0) return -1;
  size_t used = 0;
  while(used < sizeof bytes) {
    ssize_t n = read(fd, bytes + used, sizeof bytes - used);
    if(n < 0 && errno == EINTR) continue;
    if(n <= 0) {close(fd); return -1;}
    used += (size_t)n;
  }
  close(fd);
  static const char hex[] = "0123456789abcdef";
  for(size_t i=0;i<sizeof bytes;i++) {
    out[2*i] = hex[bytes[i] >> 4]; out[2*i+1] = hex[bytes[i] & 15];
  }
  out[STORAGE_ID_LEN] = 0;
  return 0;
}

static int storage_valid_id(const char *s) {
  return strlen(s) == STORAGE_ID_LEN &&
         strspn(s, "0123456789abcdef") == STORAGE_ID_LEN;
}

/* Return 1 for a valid ID, 0 for missing/legacy marker, -1 for invalid
 * or unreadable data. A corrupt console selection never triggers fallback. */
static int storage_read_id(int dir, const char *name, char *out, int legacy) {
  char data[PATH_MAX+2];
  int fd = ps5_at_open(dir, name,O_RDONLY | O_NOFOLLOW,0);
  if(fd < 0) return errno == ENOENT ? 0 : -1;
  struct stat st;
  if(fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size < 1 ||
     st.st_size >= (off_t)sizeof data) {close(fd);return -1;}
  size_t used = 0;
  while(used < (size_t)st.st_size) {
    ssize_t n = read(fd, data+used, (size_t)st.st_size-used);
    if(n < 0 && errno == EINTR) continue;
    if(n <= 0) {close(fd);return -1;}
    used += (size_t)n;
  }
  close(fd);
  if(data[used-1] != '\n' || memchr(data,0,used)) return -1;
  data[used-1] = 0;
  if(storage_valid_id(data)) {memcpy(out,data,STORAGE_ID_LEN+1);return 1;}
  if(legacy && storage_usb_number(data) >= 0) return 0;
  return -1;
}

static int storage_read_marker(const storage_pin_t *p, char *id) {
  int dir = ps5_at_open(p->fd,"ps5save-plus",O_RDONLY | O_DIRECTORY | O_NOFOLLOW,0);
  if(dir < 0) return errno == ENOENT ? 0 : -1;
  int rc = storage_read_id(dir,STORAGE_ACTIVE_MARKER,id,1);
  close(dir); return rc;
}

static int storage_write_id(int dir, const char *name, const char *id) {
  char tmp[80], data[STORAGE_ID_LEN+2];
  if(snprintf(tmp,sizeof tmp,"%s.part",name) >= (int)sizeof tmp) return -1;
  int n = snprintf(data,sizeof data,"%s\n",id);
  if(n != STORAGE_ID_LEN+1) return -1;
  if(ps5_at_unlink(dir,tmp,0) && errno != ENOENT) return -1;
  int fd = ps5_at_open(dir,tmp,O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW,0600);
  if(fd < 0) return -1;
  int ok = write(fd,data,(size_t)n) == n && !fsync(fd);
  if(close(fd)) ok=0;
  if(ok && !ps5_at_rename(dir,tmp,dir,name)) return 0;
  ps5_at_unlink(dir,tmp,0); return -1;
}

static int storage_save_selection(const char *id);

static int storage_load_selection(void) {
  if(storage_selection_loaded && !storage_selection_invalid) return 0;
  int dir = open(STORAGE_STATE_DIR,O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
  int rc = dir < 0 ? (errno == ENOENT ? 0 : -1) :
             storage_read_id(dir,STORAGE_STATE_FILE,storage_active_id,0);
  if(dir >= 0) close(dir);
#ifdef STORAGE_LEGACY_STATE_DIR
  /* Copy only our fork's validated selection. The original project's directory
   * is not ours to rename or delete. A new selection always takes precedence. */
  if(rc == 0) {
    int legacy = open(STORAGE_LEGACY_STATE_DIR,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
    if(legacy >= 0) {
      rc = storage_read_id(legacy,STORAGE_STATE_FILE,storage_active_id,0);
      close(legacy);
      if(rc == 1) {
        int saved = storage_save_selection(storage_active_id);
        if(saved == -1) rc = -1;
      }
    } else if(errno != ENOENT) rc = -1;
  }
#endif
  storage_selection_loaded = 1;
  storage_selection_invalid = rc < 0;
  return rc < 0 ? -1 : 0;
}

static int storage_save_selection(const char *id) {
  if(mkdir(STORAGE_STATE_DIR,0700) && errno != EEXIST) return -1;
  int dir = open(STORAGE_STATE_DIR,O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
  if(dir < 0) return -1;
  int rc = storage_write_id(dir,STORAGE_STATE_FILE,id);
  if(!rc && fsync(dir)) rc = -2; /* renamed, durability uncertain */
  close(dir);
  return rc;
}

/* No path is changed during a backup. Old descriptors are released at
 * the handover, after all dashboard readers of the old path have left. */
static void storage_bind(storage_pin_t *next) {
  pthread_mutex_lock(&storage_view_lock);
  pthread_mutex_lock(&storage_pin_lock);
  storage_pin_close(&storage_active_pin);
  if(next && next->fd >= 0) {
    storage_active_pin = *next;
    next->fd = -1;
    storage_set_paths(storage_active_pin.path);
  }
  pthread_mutex_unlock(&storage_pin_lock);
  pthread_mutex_unlock(&storage_view_lock);
}

static inline int storage_active_online(void) {
  pthread_mutex_lock(&storage_pin_lock);
  int ok = storage_pin_matches(&storage_active_pin);
  pthread_mutex_unlock(&storage_pin_lock);
  return ok;
}

static inline int storage_operation_online(void) {
  pthread_mutex_lock(&storage_pin_lock);
  int ok=storage_pin_matches(&storage_active_pin) &&
      (storage_target_pin.fd<0 || storage_pin_matches(&storage_target_pin));
  pthread_mutex_unlock(&storage_pin_lock);
  return ok;
}

/* Commit a verified target without dropping the source descriptor until
 * cleanup completes. All subsequent USB I/O remains descriptor-relative. */
static inline void storage_adopt_target(const char *id) {
  pthread_mutex_lock(&storage_view_lock);
  pthread_mutex_lock(&storage_pin_lock);
  storage_pin_t old=storage_active_pin;
  storage_active_pin=storage_target_pin;
  storage_target_pin=old;
  storage_set_paths(storage_active_pin.path);
  memcpy(storage_active_id,id,sizeof storage_active_id);
  pthread_mutex_unlock(&storage_pin_lock);
  pthread_mutex_unlock(&storage_view_lock);
}

static inline void storage_expire_offers(void) {
  pthread_mutex_lock(&storage_pin_lock);
  time_t now=time(NULL);
  for(int i=0;i<STORAGE_USB_SLOTS;i++) {
    if(storage_offers[i].fd>=0 &&
       (now>=storage_offer_expiry[i] || !storage_pin_matches(&storage_offers[i]))) {
      storage_pin_close(&storage_offers[i]);storage_offer_ids[i][0]=0;
    }
  }
  pthread_mutex_unlock(&storage_pin_lock);
}

/* Legacy path preferences are no longer authoritative after a reboot.
 * Prefer an existing active marker, then an existing installation. */
static int storage_priority(const storage_pin_t *p) {
  struct stat st;
  char id[STORAGE_ID_LEN+1];
  int marker = storage_read_marker(p,id);
  if(marker < 0) return -1;
  if(marker == 1) return 5;
  if(!ps5_at_stat(p->fd,"ps5save-plus/" STORAGE_ACTIVE_MARKER,&st,AT_SYMLINK_NOFOLLOW)
     && S_ISREG(st.st_mode)) return 4;
  if(!ps5_at_stat(p->fd,"ps5save-plus/backup.conf",&st,AT_SYMLINK_NOFOLLOW)
     && S_ISREG(st.st_mode)) return 3;
  if(!ps5_at_stat(p->fd,"ps5save-plus/backup",&st,AT_SYMLINK_NOFOLLOW)
     && S_ISDIR(st.st_mode)) return 3;
  if(!ps5_at_stat(p->fd,"backup.conf",&st,AT_SYMLINK_NOFOLLOW)
     && S_ISREG(st.st_mode)) return 2;
  if((!ps5_at_stat(p->fd,"backup",&st,AT_SYMLINK_NOFOLLOW) && S_ISDIR(st.st_mode)) ||
     (!ps5_at_stat(p->fd,"backup_daily",&st,AT_SYMLINK_NOFOLLOW) && S_ISDIR(st.st_mode))) return 2;
  return 0;
}

/* Scan all mount points. Once selected, only the matching installation
 * is eligible. Duplicate IDs or ambiguous legacy installations fail closed.
 * Return 1 on a new binding, 0 if unchanged, -1 while unavailable. */
static int storage_refresh_binding(void) {
  storage_expire_offers();
  if(storage_load_selection()) {storage_diagnostic(STORAGE_STATE_INVALID,errno);storage_bind(NULL);return -1;}
  storage_pin_t best = {.fd=-1};
  int highest=-1, ambiguous=0, invalid=0, mounted=0, pin_error=0, marker_error=0;
  uint64_t best_free=0;
  storage_existing_usb_mask=0;
  for(int i=0;i<STORAGE_USB_SLOTS;i++) {
    char path[PATH_MAX], id[STORAGE_ID_LEN+1];
    storage_pin_t p;
    snprintf(path,sizeof path,"%s%d",STORAGE_USB_PREFIX,i);
    if(!storage_usb_online(path,NULL,NULL)) continue;
    mounted++;
    if(storage_pin_open(path,&p)) {pin_error=errno?errno:EIO;continue;}
    int rank=storage_priority(&p);
    if(rank<0) marker_error=errno?errno:EINVAL;
    if(rank > 0) storage_existing_usb_mask |= 1u << i;
    if(storage_active_id[0]) {
      if(storage_read_marker(&p,id) != 1 || strcmp(id,storage_active_id)) {
        storage_pin_close(&p);continue;
      }
      rank=6;
    }
    if(rank < 0) {invalid=1;storage_pin_close(&p);continue;}
    uint64_t available=0;
    (void)storage_usb_online(path,&available,NULL);
    if(best.fd < 0 || rank > highest ||
       (rank == 0 && highest == 0 && available > best_free)) {
      storage_pin_close(&best);best=p;highest=rank;best_free=available;
      ambiguous=0;
    } else {
      if(rank == highest && rank > 0) ambiguous=1;
      storage_pin_close(&p);
    }
  }
  if(best.fd < 0 || ambiguous || (!storage_active_id[0] && invalid && highest<4) ||
     !storage_pin_matches(&best)) {
    int reason=ambiguous?STORAGE_AMBIGUOUS:(!mounted?STORAGE_NO_MOUNT:
      (pin_error?STORAGE_PIN_FAILED:(marker_error?STORAGE_MARKER_INVALID:
      (storage_active_id[0]?STORAGE_ID_MISSING:STORAGE_MARKER_INVALID))));
    storage_diagnostic(reason,pin_error?pin_error:marker_error);
    storage_pin_close(&best);storage_bind(NULL);return -1;
  }
  storage_diagnostic(STORAGE_OK,0);
  pthread_mutex_lock(&storage_pin_lock);
  int unchanged = storage_active_pin.fd >= 0 &&
      !strcmp(best.path,storage_active_pin.path) &&
      best.dev == storage_active_pin.dev && best.ino == storage_active_pin.ino &&
      storage_pin_matches(&storage_active_pin);
  pthread_mutex_unlock(&storage_pin_lock);
  /* Refresh the held descriptor even if the slot and stat identity match:
   * after a detach/reinsert, the OS can reuse device and inode numbers. */
  storage_bind(&best);
  return unchanged ? 0 : 1;
}

static inline int storage_choose_initial_usb(void) {
  return storage_refresh_binding() < 0 ? -1 : 0;
}

/* A one-shot startup diagnostic, separate from the native backup toasts.
 * Report ALL detected existing locations and the selected one. The caller
 * writes this text to events.log and sends it as a cumulative Debug popup.
 * This does not treat two backup folders as identical or remove either. */
static int storage_startup_conflict_message(char *message, size_t cap) {
  unsigned count = 0;
  for(unsigned i = 0; i < STORAGE_USB_SLOTS; ++i)
    if(storage_existing_usb_mask & (1u << i)) count++;
  if(count < 2 || !cap) return 0;

  int n = snprintf(message, cap, "PS5Save+: backups found on multiple USB drives: ");
  if(n < 0 || (size_t)n >= cap) return 0;
  size_t used = (size_t)n;
  for(unsigned i = 0; i < STORAGE_USB_SLOTS; ++i) {
    if(!(storage_existing_usb_mask & (1u << i))) continue;
    n = snprintf(message + used, cap - used, "%s%s%u",
                 used == (size_t)strlen("PS5Save+: backups found on multiple USB drives: ") ? "" : ", ",
                 STORAGE_USB_PREFIX, i);
    if(n < 0 || (size_t)n >= cap - used) return 0;
    used += (size_t)n;
  }
  n = snprintf(message + used, cap - used,
               ". Selected %s. Other backups left unchanged.", USB_ROOT);
  return n > 0 && (size_t)n < cap - used;
}


static int storage_mark_active(void) {
  if(!storage_active_online()) return -1;
  char id[STORAGE_ID_LEN+1];
  int dir=ps5_at_open(storage_active_pin.fd,"ps5save-plus",O_RDONLY | O_DIRECTORY | O_NOFOLLOW,0);
  if(dir < 0) return -1;
  int rc=storage_read_id(dir,STORAGE_ACTIVE_MARKER,id,1);
  if(rc < 0 || (storage_active_id[0] &&
     (rc != 1 || strcmp(storage_active_id,id)))) {close(dir);return -1;}
  if(rc == 0 && (storage_random_id(id) ||
      storage_write_id(dir,STORAGE_ACTIVE_MARKER,id))) {close(dir);return -1;}
  close(dir);
  if(!storage_active_id[0]) {
    /* Flush the marker before publishing its identity internally. Some
     * filesystems reject directory fsync; sync is a best-effort fallback.
     * Cross-volume moves still retain the source on uncertain durability. */
    sync();
    int saved=storage_save_selection(id);
    if(saved==-1) return -1;
    if(saved==-2) {
      sync();
      int state=open(STORAGE_STATE_DIR,O_RDONLY|O_DIRECTORY|O_NOFOLLOW);
      char check[STORAGE_ID_LEN+1];
      int valid=state>=0 && storage_read_id(state,STORAGE_STATE_FILE,check,0)==1 &&
                !strcmp(check,id);
      if(state>=0)close(state);
      if(!valid)return -1;
    }
    memcpy(storage_active_id,id,sizeof storage_active_id);
  }
  return 0;
}

/* The device-list response contains a short-lived capability for the exact
 * mounted directory the browser saw. Never interpret a stale path as a
 * migration request after a reboot or after the USB numbering changes. */
static inline int storage_offer_device(const char *path, char *id,
                                       uint64_t *free_bytes, uint64_t *total_bytes) {
  int slot=storage_usb_number(path);
  storage_pin_t p;
  if(slot < 0 || storage_pin_open(path,&p)) return -1;
  if(!storage_usb_online(path,free_bytes,total_bytes) || storage_random_id(id)) {
    storage_pin_close(&p);return -1;
  }
  pthread_mutex_lock(&storage_pin_lock);
  storage_pin_close(&storage_offers[slot]);
  storage_offers[slot]=p;
  memcpy(storage_offer_ids[slot],id,STORAGE_ID_LEN+1);
  storage_offer_expiry[slot]=time(NULL)+120;
  pthread_mutex_unlock(&storage_pin_lock);
  return 0;
}

static inline int storage_capture_offer(const char *path, const char *id,
                                       storage_pin_t *out) {
  int slot=storage_usb_number(path);
  out->fd=-1;
  if(slot < 0 || !storage_valid_id(id)) return -1;
  pthread_mutex_lock(&storage_pin_lock);
  storage_pin_t *p=&storage_offers[slot];
  if(time(NULL)<storage_offer_expiry[slot] && !strcmp(id,storage_offer_ids[slot]) &&
     storage_pin_matches(p)) {
    *out=*p;out->fd=ps5_at_dup(p->fd);
  }
  pthread_mutex_unlock(&storage_pin_lock);
  return out->fd < 0 ? -1 : 0;
}

#endif

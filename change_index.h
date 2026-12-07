/* Persistent metadata cache. Stable signatures avoid content reads; ambiguous
 * ordinary-file metadata drift is verified byte-for-byte before reuse.
 * A missing/invalid cache causes a safe recopy. */
#ifndef CHANGE_INDEX_H
#define CHANGE_INDEX_H
#ifdef PS5SAVE_DYNAMIC_STORAGE
#define INDEX_PATH storage_index_path
#else
#define INDEX_PATH BACKUP_ROOT "/.ps5save-index"
#endif
#define INDEX_LIMIT 100000
#define INDEX_BUCKETS 4096

typedef struct file_signature {
  int64_t size, mtime, mtime_ns, ctime, ctime_ns;
  uint64_t inode, device;
} file_signature_t;

typedef struct change_record {
  struct change_record *next;
  char *path;
  file_signature_t source, target;
} change_record_t;
static change_record_t *change_index[INDEX_BUCKETS];
static unsigned index_count;
static int index_dirty;

static file_signature_t
file_signature(const struct stat *st) {
  file_signature_t sig;
  memset(&sig, 0, sizeof sig);
  sig.size = st->st_size;
  sig.mtime = st->st_mtimespec.tv_sec;
  sig.mtime_ns = st->st_mtimespec.tv_nsec;
  sig.ctime = st->st_ctimespec.tv_sec;
  sig.ctime_ns = st->st_ctimespec.tv_nsec;
  sig.inode = st->st_ino;
  sig.device = st->st_dev;
  return sig;
}

/* Adapted from PS5Save v4 (upstream commit e34446f): device identifiers
 * can change on remount and ctime can change without a content write.
 * Preserve the on-disk signature format and the exact in-pass check. */
static int
sig_same_content(const file_signature_t *a, const file_signature_t *b) {
  return a->size == b->size && a->mtime == b->mtime &&
         a->mtime_ns == b->mtime_ns && a->inode == b->inode;
}

static int
sig_ctime_changed(const file_signature_t *a, const file_signature_t *b) {
  return a->ctime != b->ctime || a->ctime_ns != b->ctime_ns;
}

static struct {
  unsigned src_dev, src_ctime, dst_dev, dst_ino, dst_mtime, dst_ctime;
  unsigned verified, verification_failed, no_record, src_content;
  unsigned src_ino, dst_missing, dst_size;
} drift;

static int
drift_note(const file_signature_t *old_src, const file_signature_t *src,
           const file_signature_t *old_dst, const file_signature_t *dst) {
  int any = 0;
  if(old_src->device != src->device) {drift.src_dev++; any = 1;}
  if(sig_ctime_changed(old_src, src)) {drift.src_ctime++; any = 1;}
  if(!old_dst || !dst) return any;
  if(old_dst->device != dst->device) {drift.dst_dev++; any = 1;}
  if(old_dst->inode != dst->inode) {drift.dst_ino++; any = 1;}
  if(old_dst->mtime != dst->mtime || old_dst->mtime_ns != dst->mtime_ns) {
    drift.dst_mtime++; any = 1;
  }
  if(sig_ctime_changed(old_dst, dst)) {drift.dst_ctime++; any = 1;}
  return any;
}

static void
recopy_reason(const file_signature_t *old_src, const file_signature_t *src) {
  if(old_src->size != src->size || old_src->mtime != src->mtime ||
     old_src->mtime_ns != src->mtime_ns) drift.src_content++;
  else drift.src_ino++;
}

static void
drift_report(void) {
  if(drift.src_dev || drift.src_ctime || drift.dst_dev || drift.dst_ino ||
     drift.dst_mtime || drift.dst_ctime || drift.verified)
    debug_logq("Metadata drift accepted: src dev %u, src ctime %u, usb dev %u, "
         "usb ino %u, usb mtime %u, usb ctime %u; byte-verified %u",
         drift.src_dev, drift.src_ctime, drift.dst_dev, drift.dst_ino,
         drift.dst_mtime, drift.dst_ctime, drift.verified);
  if(drift.no_record || drift.src_content || drift.src_ino ||
     drift.dst_missing || drift.dst_size || drift.verification_failed)
    debug_logq("Recopy reasons: new %u, src size/mtime %u, src inode %u, "
         "usb missing %u, usb size %u, verification failed %u",
         drift.no_record, drift.src_content, drift.src_ino,
         drift.dst_missing, drift.dst_size, drift.verification_failed);
  memset(&drift, 0, sizeof drift);
}

/* Exact comparison within an operation, including changes during copying. */
static int
source_same(const struct stat *a, const struct stat *b) {
  file_signature_t sa = file_signature(a), sb = file_signature(b);
  return !memcmp(&sa, &sb, sizeof sa);
}

static unsigned
index_bucket(const char *path) {
  uint64_t h = 14695981039346656037ULL;
  for(const unsigned char *p = (const unsigned char *)path; *p; p++)
    h = (h ^ *p) * 1099511628211ULL;
  return h % INDEX_BUCKETS;
}

static change_record_t *
index_record(const char *path, int create) {
  unsigned bucket = index_bucket(path);
  for(change_record_t *r = change_index[bucket]; r; r = r->next)
    if(!strcmp(r->path, path)) return r;
  if(!create || index_count == INDEX_LIMIT) return NULL;
  change_record_t *r = calloc(1, sizeof *r);
  if(!r) return NULL;
  r->path = strdup(path);
  if(!r->path) {free(r); return NULL;}
  r->next = change_index[bucket]; change_index[bucket] = r; index_count++;
  return r;
}

static void
index_clear(void) {
  for(unsigned i = 0; i < INDEX_BUCKETS; i++) {
    while(change_index[i]) {
      change_record_t *r = change_index[i];
      change_index[i] = r->next; free(r->path); free(r);
    }
  }
  index_count = 0; index_dirty = 0;
}

/* After a verified cross-USB copy, rebase cached destination paths and
 * refresh target filesystem signatures. Original source signatures are
 * retained so unchanged saves do not need to be copied again. */
#ifdef PS5SAVE_DYNAMIC_STORAGE
static void index_rebase_usb(const char *from, const char *to) {
  change_record_t *items = NULL;
  for(unsigned bucket = 0; bucket < INDEX_BUCKETS; bucket++) {
    change_record_t *r = change_index[bucket];
    change_index[bucket] = NULL;
    while(r) {
      change_record_t *next = r->next;
      r->next = items;
      items = r;
      r = next;
    }
  }
  size_t prefix = strlen(from);
  index_count = 0;
  for(change_record_t *r = items; r;) {
    change_record_t *next = r->next;
    char newpath[PATH_MAX];
    struct stat st;
    if(strncmp(r->path, from, prefix) || r->path[prefix] != '/' ||
       snprintf(newpath, sizeof newpath, "%s%s", to, r->path + prefix) >= (int)sizeof newpath ||
       lstat(newpath, &st) || !S_ISREG(st.st_mode)) {
      free(r->path);
      free(r);
    } else {
      char *updated = strdup(newpath);
      if(!updated) {free(r->path); free(r);}
      else {
        free(r->path);
        r->path = updated;
        r->target = file_signature(&st);
        unsigned bucket = index_bucket(r->path);
        r->next = change_index[bucket];
        change_index[bucket] = r;
        index_count++;
      }
    }
    r = next;
  }
  index_dirty = 1;
}
#endif

/* A device-ID-only change is harmless. For other ambiguous metadata
 * changes, compare ordinary file copies byte-for-byte before accepting them.
 * Read errors, short reads and concurrent changes are never a cache hit. */
static int
index_read_exact(int fd, unsigned char *buf, size_t count) {
  while(count) {
    ssize_t n = read(fd, buf, count);
    if(n < 0 && errno == EINTR) continue;
    if(n <= 0) return 0;
    buf += n; count -= (size_t)n;
  }
  return 1;
}

static int
index_verify_file(const char *src_path, const char *dst,
                  const struct stat *src, const struct stat *target) {
  int in = -1, out = -1, ok = 0;
  struct stat a, b;
  unsigned char left[8192], right[8192];
  if((in = open(src_path, O_RDONLY | O_NONBLOCK)) < 0 ||
     (out = open(dst, O_RDONLY | O_NONBLOCK)) < 0 ||
     fstat(in, &a) || fstat(out, &b) ||
     !S_ISREG(a.st_mode) || !S_ISREG(b.st_mode) ||
     !source_same(src, &a) || !source_same(target, &b)) goto done;
  uint64_t remaining = (uint64_t)src->st_size;
  while(remaining) {
    size_t count = remaining > sizeof left ? sizeof left : (size_t)remaining;
    if(!index_read_exact(in, left, count) ||
       !index_read_exact(out, right, count) || memcmp(left, right, count)) goto done;
    remaining -= count;
    if(!g_progress_planning) {
      game_watch();
      if(g_watch_game && g_game_abort) goto done;
    }
  }
  /* Recheck both the open files and their paths: replacement by rename must
   * not validate an obsolete open descriptor. */
  ok = !fstat(in, &a) && !fstat(out, &b) &&
       source_same(src, &a) && source_same(target, &b) &&
       !stat(src_path, &a) && !stat(dst, &b) &&
       source_same(src, &a) && source_same(target, &b);
done:
  if(in >= 0) close(in);
  if(out >= 0) close(out);
  return ok;
}

static int
file_current(const char *src_path, const char *dst, const struct stat *src) {
  change_record_t *r = index_record(dst, 0);
  struct stat target;
  int counting = !g_progress_planning;
  if(!r) {if(counting) drift.no_record++; return 0;}
  if(stat(dst, &target) || !S_ISREG(target.st_mode)) {
    if(counting) drift.dst_missing++;
    return 0;
  }
  file_signature_t s = file_signature(src), t = file_signature(&target);
  if(!sig_same_content(&s, &r->source)) {
    if(counting) recopy_reason(&r->source, &s);
    return 0;
  }
  if(target.st_size != src->st_size) {
    if(counting) drift.dst_size++;
    return 0;
  }
  int verify = sig_ctime_changed(&s, &r->source) ||
      t.inode != r->target.inode ||
      t.mtime != r->target.mtime || t.mtime_ns != r->target.mtime_ns ||
      sig_ctime_changed(&t, &r->target) || t.size != r->target.size;
  if(verify) {
    if(!index_verify_file(src_path, dst, src, &target)) {
      if(counting) drift.verification_failed++;
      return 0;
    }
    if(counting) drift.verified++;
  }
  /* The planning scan may read to resolve ambiguous metadata, but never
   * changes diagnostics, the persistent index or the backup files. */
  if(counting && (drift_note(&r->source, &s, &r->target, &t) ||
                  t.size != r->target.size)) {
    r->source = s; r->target = t; index_dirty = 1;
  }
  return 1;
}

static void
index_update(const char *dst, const struct stat *src) {
  struct stat target;
  if(stat(dst, &target)) return;
  change_record_t *r = index_record(dst, 1);
  if(!r) {logq("Change cache full/unavailable; file will be checked again: %s", dst); return;}
  r->source = file_signature(src); r->target = file_signature(&target);
  index_dirty = 1;
}

static void
index_load(void) {
  index_clear();
  FILE *f = fopen(INDEX_PATH, "rb");
  if(!f) return;
  char magic[8];
  int valid = fread(magic, 1, 8, f) == 8 && !memcmp(magic, "PS5IDX2\n", 8);
  while(valid) {
    uint32_t len;
    size_t n = fread(&len, 1, sizeof len, f);
    if(!n && !ferror(f)) break;
    if(n != sizeof len || !len || len >= PATH_MAX || index_count == INDEX_LIMIT) {valid = 0; break;}
    char path[PATH_MAX];
    file_signature_t source, target;
    if(fread(path, 1, len, f) != len ||
       fread(&source, 1, sizeof source, f) != sizeof source ||
       fread(&target, 1, sizeof target, f) != sizeof target) {valid = 0; break;}
    path[len] = 0;
    if(strlen(path) != len) {valid = 0; break;}
    /* Old USB backups were moved by rename(), so their contents and source
     * signatures are still valid. Upgrade only the path prefix inside the
     * persistent cache to avoid re-copying gigabytes of unchanged saves. */
#ifdef PS5SAVE_DYNAMIC_STORAGE
    /* The cache belongs to the pinned installation, not its mount slot.
     * Preserve original source AND target signatures on a remap; they
     * will be checked by the existing v4 incremental verification policy. */
    size_t mount_prefix=strlen(STORAGE_USB_PREFIX);
    if(!strncmp(path,STORAGE_USB_PREFIX,mount_prefix) &&
       path[mount_prefix]>='0' && path[mount_prefix]<='7') {
      const char *suffix=path+mount_prefix+1;
      const char *rest=NULL;
      const char modern[]="/ps5save-plus/backup/";
      const char legacy[]="/backup/";
      if(!strncmp(suffix,modern,sizeof modern-1)) rest=suffix+sizeof modern-1;
      else if(!strncmp(suffix,legacy,sizeof legacy-1)) rest=suffix+sizeof legacy-1;
      if(rest) {
        char migrated[PATH_MAX];
        int length=snprintf(migrated,sizeof migrated,"%s/%s",BACKUP_ROOT,rest);
        if(length<0 || (size_t)length>=sizeof migrated) {valid=0;break;}
        if(strcmp(path,migrated)) {strcpy(path,migrated);index_dirty=1;}
      }
    }
#endif
    const size_t old_prefix = strlen(LEGACY_BACKUP_ROOT);
    if(!strncmp(path, LEGACY_BACKUP_ROOT, old_prefix) && path[old_prefix] == '/') {
      char migrated[PATH_MAX];
      int length = snprintf(migrated, sizeof migrated, "%s%s",
                            BACKUP_ROOT, path + old_prefix);
      if(length < 0 || (size_t)length >= sizeof migrated) {valid = 0; break;}
      strcpy(path, migrated);
      index_dirty = 1;  /* Rewrite as the new layout on the next pass. */
    }
    size_t new_prefix = strlen(BACKUP_ROOT);
    if(strncmp(path, BACKUP_ROOT, new_prefix) || path[new_prefix] != '/') {valid = 0; break;}
    change_record_t *r = index_record(path, 1);
    if(!r) {valid = 0; break;}
    r->source = source; r->target = target;
  }
  fclose(f);
  if(!valid) {index_clear(); logq("Change cache invalid; using safe recopy");}
}

static void
index_save(void) {
  drift_report();
  if(!index_dirty) return;
#ifdef PS5SAVE_DYNAMIC_STORAGE
  const char *partial = storage_index_part;
#else
  const char *partial = INDEX_PATH ".part";
#endif
  FILE *f = fopen(partial, "wb");
  if(!f) {
    notify_problem(NOTICE_WARNING, "index-save", NULL, "Could not save the backup index. Files may be copied again.");
    return;
  }
  int ok = fwrite("PS5IDX2\n", 1, 8, f) == 8;
  for(unsigned i = 0; i < INDEX_BUCKETS && ok; i++) {
    for(change_record_t *r = change_index[i]; r && ok; r = r->next) {
      uint32_t len = (uint32_t)strlen(r->path);
      ok = fwrite(&len, 1, sizeof len, f) == sizeof len &&
           fwrite(r->path, 1, len, f) == len &&
           fwrite(&r->source, 1, sizeof r->source, f) == sizeof r->source &&
           fwrite(&r->target, 1, sizeof r->target, f) == sizeof r->target;
    }
  }
  if(fflush(f) || fsync(fileno(f))) ok = 0;
  if(fclose(f)) ok = 0;
  if(!ok || rename(partial, INDEX_PATH)) {
    unlink(partial);
    notify_problem(NOTICE_WARNING, "index-save", NULL, "Could not save the backup index. Files may be copied again.");
  } else index_dirty = 0;
}
#endif

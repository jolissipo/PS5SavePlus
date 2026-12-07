/* Resolve USB paths relative to a pinned mount directory. A path check
 * alone is insufficient: the console can reassign a slot between check
 * and syscall. Directory-relative I/O cannot follow the replacement mount.
 * Raw mount discovery and marker I/O live in usb_storage.h, above these
 * wrappers. Other (non-USB) paths keep their original libc semantics. */
#ifndef PS5SAVE_USB_IO_H
#define PS5SAVE_USB_IO_H

typedef struct {int fd; const char *relative;} storage_io_ref_t;

static inline int storage_io_ref(const char *path, storage_io_ref_t *r) {
  r->fd=AT_FDCWD;r->relative=path;
  const size_t n=strlen(STORAGE_USB_PREFIX);
  if(strncmp(path,STORAGE_USB_PREFIX,n) || path[n]<'0' || path[n]>'7' ||
     (path[n+1] && path[n+1]!='/')) return 0;
  /* Disallow parent traversal relative to a held volume. */
  const char *relative=path[n+1] ? path+n+2 : ".";
  if(!*relative) relative=".";
  for(const char *s=relative;*s;) {
    const char *end=strchr(s,'/');
    size_t len=end ? (size_t)(end-s) : strlen(s);
    if((len==2 && !memcmp(s,"..",2)) || !len) {errno=EINVAL;return -1;}
    if(!end) break;
    s=end+1;
  }
  pthread_mutex_lock(&storage_pin_lock);
  storage_pin_t *p=NULL;
  if(storage_active_pin.fd>=0 && storage_active_pin.path[n]==path[n])
    p=&storage_active_pin;
  else if(storage_target_pin.fd>=0 && storage_target_pin.path[n]==path[n])
    p=&storage_target_pin;
  if(p && storage_pin_matches(p)) r->fd=ps5_at_dup(p->fd);
  else {r->fd=-1;errno=ENODEV;}
  pthread_mutex_unlock(&storage_pin_lock);
  if(r->fd<0) return -1;
  r->relative=relative;
  return 0;
}

static inline void storage_io_done(storage_io_ref_t *r) {
  int saved=errno;
  if(r->fd!=AT_FDCWD) close(r->fd);
  errno=saved;
}

static inline int storage_io_open(const char *path,int flags,...) {
  mode_t mode=0;
  if(flags&O_CREAT) {
    va_list ap;va_start(ap,flags);mode=(mode_t)va_arg(ap,int);va_end(ap);
  }
  storage_io_ref_t r;
  if(storage_io_ref(path,&r)) return -1;
  int rc=r.fd==AT_FDCWD ? open(path,flags,mode) : ps5_at_open(r.fd,r.relative,flags,mode);
  storage_io_done(&r);return rc;
}

static inline FILE *storage_io_fopen(const char *path,const char *mode) {
  int flags;
  if(mode[0]=='r') flags=strchr(mode,'+') ? O_RDWR : O_RDONLY;
  else if(mode[0]=='w') flags=O_CREAT|O_TRUNC|(strchr(mode,'+')?O_RDWR:O_WRONLY);
  else if(mode[0]=='a') flags=O_CREAT|O_APPEND|(strchr(mode,'+')?O_RDWR:O_WRONLY);
  else {errno=EINVAL;return NULL;}
  storage_io_ref_t r;
  if(storage_io_ref(path,&r)) return NULL;
  if(r.fd==AT_FDCWD) return fopen(path,mode);
  int fd=ps5_at_open(r.fd,r.relative,flags,0666);
  storage_io_done(&r);
  if(fd<0) return NULL;
  FILE *f=fdopen(fd,mode);
  if(!f) {int saved=errno;close(fd);errno=saved;}
  return f;
}

static inline int storage_io_stat_impl(const char *path,struct stat *st,int flags) {
  storage_io_ref_t r;
  if(storage_io_ref(path,&r)) return -1;
  int rc=r.fd==AT_FDCWD ? (flags ? lstat(path,st) : stat(path,st)) :
                            ps5_at_stat(r.fd,r.relative,st,flags);
  storage_io_done(&r);return rc;
}
static inline int storage_io_stat(const char *path,struct stat *st) {
  return storage_io_stat_impl(path,st,0);
}
static inline int storage_io_lstat(const char *path,struct stat *st) {
  return storage_io_stat_impl(path,st,AT_SYMLINK_NOFOLLOW);
}
static inline int storage_io_access(const char *path,int mode) {
  storage_io_ref_t r;
  if(storage_io_ref(path,&r)) return -1;
  if(r.fd==AT_FDCWD) return access(path,mode);
  /* PS5 kernel does not implement faccessat. All USB callers ask for R_OK
   * on backup.conf; opening the file relative to the pinned mount is both
   * the real operation we need and a faithful readability check. */
  int rc=-1;
  if(mode==F_OK) {
    struct stat st;rc=ps5_at_stat(r.fd,r.relative,&st,0);
  } else if(mode==R_OK) {
    int fd=ps5_at_open(r.fd,r.relative,O_RDONLY|O_NONBLOCK,0);
    if(fd>=0) {close(fd);rc=0;}
  } else errno=ENOTSUP;
  storage_io_done(&r);return rc;
}
static inline int storage_io_mkdir(const char *path,mode_t mode) {
  storage_io_ref_t r;
  if(storage_io_ref(path,&r)) return -1;
  int rc;
  if(r.fd==AT_FDCWD) rc=mkdir(path,mode);
  else if(!strcmp(r.relative,".")) {errno=EEXIST;rc=-1;}
  else rc=ps5_at_mkdir(r.fd,r.relative,mode);
  storage_io_done(&r);return rc;
}
static inline int storage_io_unlink_impl(const char *path,int flags) {
  storage_io_ref_t r;
  if(storage_io_ref(path,&r)) return -1;
  int rc=r.fd==AT_FDCWD ? (flags ? rmdir(path) : unlink(path)) :
                            ps5_at_unlink(r.fd,r.relative,flags);
  storage_io_done(&r);return rc;
}
static inline int storage_io_unlink(const char *path) {
  return storage_io_unlink_impl(path,0);
}
static inline int storage_io_rmdir(const char *path) {
  return storage_io_unlink_impl(path,AT_REMOVEDIR);
}
static inline int storage_io_rename(const char *from,const char *to) {
  storage_io_ref_t a,b;
  if(storage_io_ref(from,&a)) return -1;
  if(storage_io_ref(to,&b)) {storage_io_done(&a);return -1;}
  int rc=a.fd==AT_FDCWD && b.fd==AT_FDCWD ? rename(from,to) :
         ps5_at_rename(a.fd,a.relative,b.fd,b.relative);
  storage_io_done(&b);storage_io_done(&a);return rc;
}
static inline DIR *storage_io_opendir(const char *path) {
  storage_io_ref_t r;
  if(storage_io_ref(path,&r)) return NULL;
  if(r.fd==AT_FDCWD) return opendir(path);
  int fd=ps5_at_open(r.fd,r.relative,O_RDONLY|O_DIRECTORY,0);
  storage_io_done(&r);
  if(fd<0) return NULL;
  DIR *d=fdopendir(fd);
  if(!d) {int saved=errno;close(fd);errno=saved;}
  return d;
}
static inline int storage_io_statfs(const char *path,struct statfs *st) {
  storage_io_ref_t r;
  if(storage_io_ref(path,&r)) return -1;
  int rc;
  if(r.fd==AT_FDCWD) rc=statfs(path,st);
  else {
    /* statfs is a read-only query. Use the same path-based query verified
     * on PS5 before v0.1.3, and discard results if the mount identity
     * no longer matches the held root. Writes remain fd-relative. */
    rc=statfs(path,st);
    if(!rc) {
      char root[sizeof STORAGE_USB_PREFIX+1];
      size_t len=strlen(STORAGE_USB_PREFIX)+1;
      memcpy(root,path,len);root[len]=0;
      struct stat held,current;
      if(fstat(r.fd,&held)||stat(root,&current)||
         held.st_dev!=current.st_dev||held.st_ino!=current.st_ino||
         !storage_usb_online(root,NULL,NULL)) {errno=ENODEV;rc=-1;}
    }
  }
  storage_io_done(&r);return rc;
}
static inline int storage_io_utimes(const char *path,const struct timeval tv[2]) {
  storage_io_ref_t r;
  if(storage_io_ref(path,&r)) return -1;
  if(r.fd==AT_FDCWD) return utimes(path,tv);
  struct timespec ts[2];
  if(tv) for(int i=0;i<2;i++) {
    ts[i].tv_sec=tv[i].tv_sec;ts[i].tv_nsec=tv[i].tv_usec*1000;
  }
  int rc=ps5_at_times(r.fd,r.relative,tv?ts:NULL,0);
  storage_io_done(&r);return rc;
}

#define open(...) storage_io_open(__VA_ARGS__)
#define fopen(...) storage_io_fopen(__VA_ARGS__)
#define stat(...) storage_io_stat(__VA_ARGS__)
#define lstat(...) storage_io_lstat(__VA_ARGS__)
#define access(...) storage_io_access(__VA_ARGS__)
#define mkdir(...) storage_io_mkdir(__VA_ARGS__)
#define unlink(...) storage_io_unlink(__VA_ARGS__)
#define rmdir(...) storage_io_rmdir(__VA_ARGS__)
#define rename(...) storage_io_rename(__VA_ARGS__)
#define opendir(...) storage_io_opendir(__VA_ARGS__)
#define statfs(...) storage_io_statfs(__VA_ARGS__)
#define utimes(...) storage_io_utimes(__VA_ARGS__)
#endif

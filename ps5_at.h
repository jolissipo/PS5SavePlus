/* FreeBSD 11/PS5 syscall ABI. The SDK v0.50 libc/syscalls.c wrappers
 * issue syscall;ret without checking carry. On failure a positive errno
 * can be mistaken for an fd (including a live unrelated descriptor).
 * Normalize the error at the syscall boundary. Host tests use POSIX libc.
 * Reference: ps5-payload-dev/sdk v0.50 libc/syscalls.c, syscall numbers.
 */
#ifndef PS5SAVE_AT_H
#define PS5SAVE_AT_H
#ifdef PS5SAVE_USB_TEST
#define ps5_at_open openat
#define ps5_at_stat fstatat
#define ps5_at_mkdir mkdirat
#define ps5_at_unlink unlinkat
#define ps5_at_rename renameat
#define ps5_at_dup dup
#define ps5_at_fstatfs fstatfs
#define ps5_at_times utimensat
#else
static inline long ps5_at_call(long number,long a,long b,long c,long d) {
  unsigned char failed;
  register long arg4 __asm__("r10")=d;
  __asm__ volatile("syscall\n\tsetc %1"
      : "+a"(number),"=q"(failed)
      : "D"(a),"S"(b),"d"(c),"r"(arg4)
      : "rcx","r11","cc","memory");
  if(failed) {errno=(int)number;return -1;}
  return number;
}
static inline int ps5_at_open(int fd,const char *path,int flags,mode_t mode) {
  return (int)ps5_at_call(499,fd,(long)path,flags,mode);
}
static inline int ps5_at_stat(int fd,const char *path,struct stat *st,int flags) {
  return (int)ps5_at_call(493,fd,(long)path,(long)st,flags);
}
static inline int ps5_at_mkdir(int fd,const char *path,mode_t mode) {
  return (int)ps5_at_call(496,fd,(long)path,mode,0);
}
static inline int ps5_at_unlink(int fd,const char *path,int flags) {
  return (int)ps5_at_call(503,fd,(long)path,flags,0);
}
static inline int ps5_at_rename(int a,const char *from,int b,const char *to) {
  return (int)ps5_at_call(501,a,(long)from,b,(long)to);
}
static inline int ps5_at_dup(int fd) {
  return (int)ps5_at_call(41,fd,0,0,0);
}
static inline int ps5_at_fstatfs(int fd,struct statfs *st) {
  return (int)ps5_at_call(397,fd,(long)st,0,0);
}
static inline int ps5_at_times(int fd,const char *path,const struct timespec ts[2],int flags) {
  int rc=(int)ps5_at_call(547,fd,(long)path,(long)ts,flags);
  if(rc && errno==ENOSYS && !flags) {
    struct timeval tv[2];
    if(ts)for(int i=0;i<2;i++){tv[i].tv_sec=ts[i].tv_sec;tv[i].tv_usec=ts[i].tv_nsec/1000;}
    rc=(int)ps5_at_call(494,fd,(long)path,(long)(ts?tv:NULL),0);
  }
  return rc;
}
#endif
#endif

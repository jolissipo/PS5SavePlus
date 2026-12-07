/* Non-destructive import of the upstream USB layout. Stage the complete copy
 * on the selected volume, verify byte-for-byte, then publish by rename.
 * Only our staging directory may be reused. Never rename/delete upstream data. */
#ifndef PS5SAVEPLUS_LEGACY_IMPORT_H
#define PS5SAVEPLUS_LEGACY_IMPORT_H
#define LEGACY_IMPORT_STAGE ".ps5saveplus-import.part"
#define LEGACY_IMPORT_MARK ".ps5saveplus-imported"
#define LEGACY_IMPORT_MAGIC "PS5SavePlus upstream import v1\n"

static int legacy_online(void) {
#ifndef BACKUP_HOST_TEST
  return storage_operation_online();
#else
  return 1;
#endif
}

static ssize_t legacy_read(int fd, void *buf, size_t cap) {
  ssize_t n;
  do n=read(fd,buf,cap); while(n<0 && errno==EINTR);
  return n;
}

static int legacy_equal_file(const char *source,const char *target,
                             const struct stat *before) {
  int a=open(source,O_RDONLY|O_NOFOLLOW), b=-1, ok=0;
  if(a<0)return -1;
  struct stat sa,sb;
  b=open(target,O_RDONLY|O_NOFOLLOW);
  if(b<0||fstat(a,&sa)||fstat(b,&sb)||!S_ISREG(sa.st_mode)||!S_ISREG(sb.st_mode)||
     sa.st_ino!=before->st_ino||sa.st_size!=before->st_size||
     sa.st_mtime!=before->st_mtime||sa.st_size!=sb.st_size)goto done;
  unsigned char x[16384],y[16384];
  for(;;) {
    if(!legacy_online())goto done;
    ssize_t n=legacy_read(a,x,sizeof x);
    if(n<0)goto done;
    if(!n) {
      ok=legacy_read(b,y,1)==0;
      break;
    }
    size_t off=0;
    while(off<(size_t)n) {
      ssize_t m=legacy_read(b,y+off,(size_t)n-off);
      if(m<=0)goto done;
      off+=(size_t)m;
    }
    if(memcmp(x,y,(size_t)n))goto done;
  }
  if(fstat(a,&sa)||sa.st_size!=before->st_size||sa.st_mtime!=before->st_mtime)ok=0;
done:
  if(b>=0&&close(b))ok=0;
  if(close(a))ok=0;
  return ok?0:-1;
}

static int legacy_copy_file(const char *source,const char *target,
                            const struct stat *st) {
  struct stat dst,check;
  if(!lstat(target,&dst)) {
    if(!S_ISREG(dst.st_mode)||dst.st_nlink!=1)return -1;
    if(!legacy_equal_file(source,target,st))return 0;
  } else if(errno!=ENOENT)return -1;
  int in=open(source,O_RDONLY|O_NOFOLLOW);
  if(in<0)return -1;
  if(fstat(in,&check)||!S_ISREG(check.st_mode)||check.st_ino!=st->st_ino||
     check.st_size!=st->st_size||check.st_mtime!=st->st_mtime) {
    close(in);return -1;
  }
  int out=open(target,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW,0600);
  if(out<0){close(in);return -1;}
  unsigned char buf[32768];
  int ok=0;
  for(;;) {
    if(!legacy_online())break;
    ssize_t n=legacy_read(in,buf,sizeof buf);
    if(n<0)break;
    if(!n){ok=!fsync(out);break;}
    if(storage_write_exact(out,buf,(size_t)n))break;
  }
  if(fstat(in,&check)||check.st_size!=st->st_size||check.st_mtime!=st->st_mtime)ok=0;
  if(close(in))ok=0;
  if(close(out))ok=0;
  struct timeval tv[2]={{.tv_sec=st->st_mtime},{.tv_sec=st->st_mtime}};
  if(!ok||utimes(target,tv))return -1;
  return legacy_equal_file(source,target,st);
}

/* measure=0 (copy), 1 (verify), 2 (measure only).
 * Never follow symlinks or accept special nodes. In verify mode also
 * reject stale extra entries in a resumed stage. */
static int legacy_walk(const char *source,const char *target,int mode,
                       unsigned depth,uint64_t *bytes) {
  if(depth>=32||!legacy_online())return -1;
  struct stat st,ds;
  if(lstat(source,&st))return -1;
  if(S_ISREG(st.st_mode)) {
    if(mode==2) {
      if(st.st_size<0||*bytes>UINT64_MAX-(uint64_t)st.st_size)return -1;
      *bytes+=(uint64_t)st.st_size;return 0;
    }
    return mode==1?legacy_equal_file(source,target,&st):
                   legacy_copy_file(source,target,&st);
  }
  if(!S_ISDIR(st.st_mode))return -1;
  if(mode!=2) {
    if(mode==0&&mkdir(target,0700)&&errno!=EEXIST)return -1;
    if(lstat(target,&ds)||!S_ISDIR(ds.st_mode))return -1;
  }
  DIR *d=opendir(source);
  if(!d)return -1;
  int rc=0;
  while(!rc) {
    errno=0;
    struct dirent *e=readdir(d);
    if(!e){if(errno)rc=-1;break;}
    if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;
    char from[PATH_MAX],to[PATH_MAX];
    if(snprintf(from,sizeof from,"%s/%s",source,e->d_name)>=(int)sizeof from||
       (mode!=2&&snprintf(to,sizeof to,"%s/%s",target,e->d_name)>=(int)sizeof to)) {
      rc=-1;break;
    }
    rc=legacy_walk(from,mode==2?NULL:to,mode,depth+1,bytes);
  }
  if(closedir(d))rc=-1;
  if(rc||mode!=1)return rc;
  d=opendir(target);
  if(!d)return -1;
  while(!rc) {
    errno=0;
    struct dirent *e=readdir(d);
    if(!e){if(errno)rc=-1;break;}
    if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;
    char from[PATH_MAX];
    if(snprintf(from,sizeof from,"%s/%s",source,e->d_name)>=(int)sizeof from||
       lstat(from,&st))rc=-1;
  }
  if(closedir(d))rc=-1;
  return rc;
}

/* Return 1 when upstream data exists, 0 if absent, -1 if unsafe/unreadable.
 * The upstream uses these names at USB root. A pre-existing Plus installation
 * is never merged with them implicitly. */
static int legacy_import_sources(const char *stage,int mode,uint64_t *bytes) {
  const char *from[]={LEGACY_BACKUP_ROOT,LEGACY_DAILY_ROOT,LEGACY_CONF_PATH,LEGACY_CONF_BAK};
  const char *names[]={"backup","backup_daily","backup.conf","backup.conf.bak"};
  int found=0;
  for(unsigned i=0;i<4;i++) {
    struct stat st;
    char to[PATH_MAX];
    if(stage&&snprintf(to,sizeof to,"%s/%s",stage,names[i])>=(int)sizeof to)return -1;
    if(lstat(from[i],&st)) {
      if(errno!=ENOENT)return -1;
      if(mode==1&&(!lstat(to,&st)||errno!=ENOENT))return -1;
      continue;
    }
    if(i<2?!S_ISDIR(st.st_mode):!S_ISREG(st.st_mode))return -1;
    found=1;
    if(legacy_walk(from[i],stage?to:NULL,mode,0,bytes))return -1;
  }
  return found;
}

static int legacy_marker_valid(const char *marker) {
  char data[sizeof LEGACY_IMPORT_MAGIC];
  int fd=open(marker,O_RDONLY|O_NOFOLLOW);
  if(fd<0)return 0;
  struct stat st;
  ssize_t n=legacy_read(fd,data,sizeof data);
  int ok=!fstat(fd,&st)&&S_ISREG(st.st_mode)&&
    n==(ssize_t)(sizeof LEGACY_IMPORT_MAGIC-1)&&
    !memcmp(data,LEGACY_IMPORT_MAGIC,sizeof LEGACY_IMPORT_MAGIC-1);
  close(fd);return ok;
}

static int legacy_stage_contents_valid(const char *stage) {
  DIR *d=opendir(stage);
  if(!d)return 0;
  int ok=1;
  for(;;) {
    errno=0;
    struct dirent *e=readdir(d);
    if(!e){if(errno)ok=0;break;}
    if(strcmp(e->d_name,".")&&strcmp(e->d_name,"..")&&
       strcmp(e->d_name,LEGACY_IMPORT_MARK)&&strcmp(e->d_name,"backup")&&
       strcmp(e->d_name,"backup_daily")&&strcmp(e->d_name,"backup.conf")&&
       strcmp(e->d_name,"backup.conf.bak")){ok=0;break;}
  }
  if(closedir(d))ok=0;
  return ok;
}

#ifndef BACKUP_HOST_TEST
/* Offer and decision are tied to the exact held USB mount and a fresh token.
 * The main loop owns execution; the HTTP thread only submits the choice. */
static pthread_mutex_t legacy_offer_mutex=PTHREAD_MUTEX_INITIALIZER;
static atomic_int legacy_import_state;
static storage_pin_t legacy_offer_pin={.fd=-1};
static char legacy_offer_token[STORAGE_ID_LEN+1];
static int legacy_choice;

static void legacy_clear_offer(void) {
  pthread_mutex_lock(&legacy_offer_mutex);
  storage_pin_close(&legacy_offer_pin);
  legacy_offer_token[0]=0;
  legacy_choice=0;
  atomic_store(&legacy_import_state,0);
  pthread_mutex_unlock(&legacy_offer_mutex);
}

static int legacy_probe(void) {
  const char *from[]={LEGACY_BACKUP_ROOT,LEGACY_DAILY_ROOT,LEGACY_CONF_PATH,LEGACY_CONF_BAK};
  int found=0;
  for(unsigned i=0;i<4;i++) {
    struct stat st;
    if(lstat(from[i],&st)) {
      if(errno!=ENOENT)return -1;
      continue;
    }
    if(i<2?!S_ISDIR(st.st_mode):!S_ISREG(st.st_mode))return -1;
    found=1;
  }
  return found;
}

static int legacy_offer_matches(void) {
  return legacy_offer_pin.fd>=0&&storage_active_pin.fd>=0&&
         !strcmp(legacy_offer_pin.path,USB_ROOT)&&
         legacy_offer_pin.dev==storage_active_pin.dev&&
         legacy_offer_pin.ino==storage_active_pin.ino&&storage_pin_matches(&legacy_offer_pin);
}

static int legacy_get_choice(void) {
  pthread_mutex_lock(&legacy_offer_mutex);
  if(!legacy_offer_matches()) {
    storage_pin_close(&legacy_offer_pin);legacy_choice=0;
    legacy_offer_token[0]=0;
    if(storage_pin_open(USB_ROOT,&legacy_offer_pin)||storage_random_id(legacy_offer_token)) {
      storage_pin_close(&legacy_offer_pin);
      pthread_mutex_unlock(&legacy_offer_mutex);return -1;
    }
    atomic_store(&legacy_import_state,1);
  }
  int choice=legacy_choice;
  legacy_choice=0;
  if(choice==1)atomic_store(&legacy_import_state,3);
  pthread_mutex_unlock(&legacy_offer_mutex);
  return choice;
}

static int legacy_request(const char *body,size_t n) {
  /* "I" / "S" followed by the offer token. No path supplied by browser. */
  if(n!=STORAGE_ID_LEN+1||(body[0]!='I'&&body[0]!='S'))return -1;
  if(pthread_mutex_trylock(&storage_change_lock))return -2;
  pthread_mutex_lock(&legacy_offer_mutex);
  int state=atomic_load(&legacy_import_state);
  int ok=(state==1||state==4)&&legacy_offer_matches()&&
         !memcmp(body+1,legacy_offer_token,STORAGE_ID_LEN);
  if(ok) {
    legacy_choice=body[0]=='I'?1:2;
    atomic_store(&legacy_import_state,2);
  }
  pthread_mutex_unlock(&legacy_offer_mutex);
  pthread_mutex_unlock(&storage_change_lock);
  return ok?0:-1;
}

static void legacy_status(int *state,char token[STORAGE_ID_LEN+1]) {
  pthread_mutex_lock(&legacy_offer_mutex);
  *state=atomic_load(&legacy_import_state);
  memcpy(token,legacy_offer_token,STORAGE_ID_LEN+1);
  pthread_mutex_unlock(&legacy_offer_mutex);
}
#endif

static int legacy_import(void) {
  struct stat st;
  char stage[PATH_MAX],marker[PATH_MAX];
  if(snprintf(stage,sizeof stage,"%s/%s",USB_ROOT,LEGACY_IMPORT_STAGE)>=(int)sizeof stage||
     snprintf(marker,sizeof marker,"%s/%s",stage,LEGACY_IMPORT_MARK)>=(int)sizeof marker)return -1;
  uint64_t bytes=0,staged=0;
  int found=legacy_import_sources(NULL,2,&bytes);
  if(found<=0)return found;
  int resume=0;
  if(!lstat(stage,&st)) {
    if(!S_ISDIR(st.st_mode)||!legacy_marker_valid(marker)||
       !legacy_stage_contents_valid(stage)||legacy_walk(stage,NULL,2,0,&staged))return -1;
    resume=1;
  } else if(errno!=ENOENT)return -1;
  struct statfs fs;
  if(statfs(USB_ROOT,&fs)||(int64_t)fs.f_bavail<0)return -1;
  uint64_t free_bytes=(uint64_t)fs.f_bavail*(uint64_t)fs.f_bsize;
#ifdef BACKUP_HOST_TEST
  const char *limit=getenv("TEST_USB_FREE");
  if(limit)free_bytes=strtoull(limit,NULL,10);
#endif
  if(staged>bytes)staged=bytes;
  if(bytes-staged>free_bytes||free_bytes-(bytes-staged)<SPACE_MARGIN) {
    errno=ENOSPC;return -1;
  }
  if(!resume) {
    if(mkdir(stage,0700))return -1;
    int fd=open(marker,O_CREAT|O_EXCL|O_WRONLY|O_NOFOLLOW,0600);
    if(fd<0)return -1;
    int ok=!storage_write_exact(fd,(const unsigned char *)LEGACY_IMPORT_MAGIC,
                               sizeof LEGACY_IMPORT_MAGIC-1)&&!fsync(fd);
    if(close(fd))ok=0;
    if(!ok)return -1;
  }
  if(legacy_import_sources(stage,0,&bytes)!=1||
     legacy_import_sources(stage,1,&bytes)!=1||!legacy_stage_contents_valid(stage)||
     !legacy_online())return -1;
  /* Never publish over another existing Plus installation. */
  if(!lstat(STORAGE_ROOT,&st)||errno!=ENOENT)return -1;
  sync();
  if(!legacy_online()||rename(stage,STORAGE_ROOT))return -1;
  sync();
  return 1;
}
#endif

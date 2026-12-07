/* Independent release updater. Network I/O runs on a worker; only the
 * backup main loop can hand a verified ELF to the local PS5 ELF loader.
 * Nothing writes to backup USBs, or to an unknown autoloader path. */
#ifndef PS5SAVE_UPDATER_H
#define PS5SAVE_UPDATER_H
#include <curl/curl.h>
#include <mbedtls/sha256.h>
#include "update_format.h"

#define UPDATE_REPO "https://github.com/jolissipo/PS5SavePlus/releases"
#define UPDATE_LATEST UPDATE_REPO "/latest/download/ps5saveplus-update.txt"
#define UPDATE_DIR PS5SAVEPLUS_DATA_DIR "/updates"
#define UPDATE_META UPDATE_DIR "/candidate.txt"
#define UPDATE_INSTALLED UPDATE_DIR "/installed.txt"
#define UPDATE_PREVIOUS UPDATE_DIR "/previous.txt"
#define UPDATE_FAILED UPDATE_DIR "/failed.txt"
#define UPDATE_ATTEMPT UPDATE_DIR "/attempt.txt"
#define UPDATE_MANAGED_MODE UPDATE_DIR "/managed-mode"
#define UPDATE_ID_PREFIX "PS5SAVEPLUS_RELEASE="
static const char update_identity[] __attribute__((used)) = UPDATE_ID_PREFIX PS5SAVE_RELEASE;

__asm__(".section .rodata\n"
        ".balign 8\n"
        ".global updater_ca_start\n"
        "updater_ca_start:\n"
        ".incbin \"updater_ca.pem\"\n"
        ".global updater_ca_end\n"
        "updater_ca_end:\n"
        ".previous\n");
extern const unsigned char updater_ca_start[],updater_ca_end[];

static pthread_mutex_t update_mutex=PTHREAD_MUTEX_INITIALIZER;
static int update_state=UPDATE_IDLE;
static const char *update_message="Waiting for startup check.";
static update_manifest_t update_pending;
static time_t update_last_check;
static int update_curl_ready;
static int update_managed;
static char update_slot[128];
static char update_installed_tag[UPDATE_TAG_CAP];
#define CONTROL_FILE PS5SAVEPLUS_DATA_DIR "/settings.conf"
static atomic_int updates_enabled=1;
static atomic_int backups_paused=0;

static void update_report(int state,const char *message) {
  pthread_mutex_lock(&update_mutex);
  update_state=state;update_message=message;
  pthread_mutex_unlock(&update_mutex);
}
static void update_status(int *state,const char **message,char tag[UPDATE_TAG_CAP],
                          int *managed,char installed[UPDATE_TAG_CAP]) {
  pthread_mutex_lock(&update_mutex);
  *state=update_state;*message=update_message;
  memcpy(tag,update_pending.tag,UPDATE_TAG_CAP);
  *managed=update_managed;
  memcpy(installed,update_installed_tag,UPDATE_TAG_CAP);
  pthread_mutex_unlock(&update_mutex);
}
static int update_directory(void) {
  if(mkdir(PS5SAVEPLUS_DATA_DIR,0700)&&errno!=EEXIST)return -1;
  struct stat st;
  if(lstat(PS5SAVEPLUS_DATA_DIR,&st)||!S_ISDIR(st.st_mode))return -1;
  if(mkdir(UPDATE_DIR,0700)&&errno!=EEXIST)return -1;
  return lstat(UPDATE_DIR,&st)||!S_ISDIR(st.st_mode)?-1:0;
}
static int update_write_atomic(const char *path,const unsigned char *data,size_t size) {
  char part[PATH_MAX];
  int n=snprintf(part,sizeof part,"%s.part",path);
  if(n<0||(size_t)n>=sizeof part)return -1;
  if(unlink(part)&&errno!=ENOENT)return -1;
  int fd=open(part,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW,0600);
  if(fd<0)return -1;
  size_t off=0;
  while(off<size) {
    ssize_t w=write(fd,data+off,size-off);
    if(w<0&&errno==EINTR)continue;
    if(w<=0)break;
    off+=(size_t)w;
  }
  int ok=off==size&&!fsync(fd);
  if(close(fd))ok=0;
  if(ok&&!rename(part,path)){sync();return 0;}
  unlink(part);return -1;
}
static unsigned char *update_read(const char *path,size_t cap,size_t *size) {
  *size=0;
  int fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK);
  if(fd<0)return NULL;
  struct stat st;
  if(fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<=0||(uint64_t)st.st_size>cap) {
    close(fd);return NULL;
  }
  size_t len=(size_t)st.st_size;
  unsigned char *buf=malloc(len);
  if(!buf){close(fd);return NULL;}
  size_t off=0;
  while(off<len) {
    ssize_t r=read(fd,buf+off,len-off);
    if(r<0&&errno==EINTR)continue;
    if(r<=0)break;
    off+=(size_t)r;
  }
  unsigned char extra;
  ssize_t more=read(fd,&extra,1);
  close(fd);
  if(off!=len||more!=0){free(buf);return NULL;}
  *size=len;return buf;
}
/* Independent of the selected USB; writes serialized with update state. */
static void update_load_controls(void) {
  struct stat st;
  if(lstat(CONTROL_FILE,&st)&&errno==ENOENT)return;
  size_t n;
  unsigned char *data=update_read(CONTROL_FILE,128,&n);
  const char fmt[]="software_updates=0\nbackups_paused=0\n";
  size_t a=strlen("software_updates="),b=strlen("software_updates=0\nbackups_paused=");
  if(data&&n==sizeof fmt-1&&(data[a]=='0'||data[a]=='1')&&(data[b]=='0'||data[b]=='1')) {
    int u=data[a]=='1',p=data[b]=='1';
    data[a]=data[b]='0';
    if(!memcmp(data,fmt,n)) {
      atomic_store(&updates_enabled,u);atomic_store(&backups_paused,p);
      free(data);return;
    }
  }
  free(data);
  atomic_store(&updates_enabled,0);
  logq("WARNING: Invalid service settings; software updates disabled.");
}

static int update_begin(int manual);
static int update_set_control(int software,int enabled) {
  pthread_mutex_lock(&update_mutex);
  if(software&&update_busy(update_state)) {
    pthread_mutex_unlock(&update_mutex);return -2;
  }
  int u=software?enabled:atomic_load(&updates_enabled);
  int p=software?atomic_load(&backups_paused):!enabled;
  char data[80];
  int n=snprintf(data,sizeof data,"software_updates=%d\nbackups_paused=%d\n",u,p);
  if(n<=0||(size_t)n>=sizeof data||update_directory()||
     update_write_atomic(CONTROL_FILE,(const unsigned char *)data,(size_t)n)) {
    pthread_mutex_unlock(&update_mutex);return -1;
  }
  atomic_store(&updates_enabled,u);atomic_store(&backups_paused,p);
  if(software) {
    memset(&update_pending,0,sizeof update_pending);
    update_state=u?UPDATE_IDLE:UPDATE_DISABLED;
    update_message=u?"Waiting for update check.":"Software updates disabled.";
    update_last_check=0;
  }
  pthread_mutex_unlock(&update_mutex);
  if(software&&u)(void)update_begin(0);
  return 0;
}

static int update_same(const update_manifest_t *a,const update_manifest_t *b) {
  return a->size==b->size&&!strcmp(a->tag,b->tag)&&!strcmp(a->sha256,b->sha256);
}
static int update_read_meta(const char *path,update_manifest_t *m) {
  size_t n;unsigned char *b=update_read(path,UPDATE_MANIFEST_CAP-1,&n);
  if(!b)return -1;
  int rc=update_manifest_parse(b,n,m);free(b);return rc;
}
static int update_payload_valid(const update_manifest_t *m,const unsigned char *data,size_t n) {
  if(n!=m->size||!update_elf_valid(data,n))return 0;
  unsigned char hash[32];
  if(mbedtls_sha256(data,n,hash,0))return 0;
  char hex[65];
  static const char digits[]="0123456789abcdef";
  for(unsigned i=0;i<32;i++){hex[i*2]=digits[hash[i]>>4];hex[i*2+1]=digits[hash[i]&15];}
  hex[64]=0;
  if(strcmp(hex,m->sha256))return 0;
  /* An asset accidentally built from a different VERSION must not launch. */
  char identity[sizeof UPDATE_ID_PREFIX+UPDATE_TAG_CAP];
  int len=snprintf(identity,sizeof identity,"%s%s",UPDATE_ID_PREFIX,m->tag);
  if(len<0||(size_t)len>=sizeof identity||(size_t)len>=n)return 0;
  for(size_t i=0;i+(size_t)len<n;i++)
    if(data[i]=='P'&&!memcmp(data+i,identity,(size_t)len+1))return 1;
  return 0;
}
static int update_payload_path(const update_manifest_t *m,char path[PATH_MAX]) {
  update_version_t v;
  if(update_version(m->tag,&v))return -1;
  int n=snprintf(path,PATH_MAX,UPDATE_DIR "/ps5saveplus_%s.elf",m->tag);
  return n<0||n>=PATH_MAX?-1:0;
}
static int update_write_manifest(const char *path,const update_manifest_t *m) {
  char data[UPDATE_MANIFEST_CAP];
  int n=snprintf(data,sizeof data,UPDATE_MAGIC "%s\n%zu\n%s\n",m->tag,m->size,m->sha256);
  if(n<=0||(size_t)n>=sizeof data)return -1;
  return update_write_atomic(path,(const unsigned char *)data,(size_t)n);
}
static unsigned char *update_read_payload(const update_manifest_t *m) {
  char path[PATH_MAX];
  if(update_payload_path(m,path))return NULL;
  size_t n;unsigned char *b=update_read(path,m->size,&n);
  if(b&&!update_payload_valid(m,b,n)){free(b);b=NULL;}
  return b;
}
static int update_cached(update_manifest_t *m) {
  if(update_read_meta(UPDATE_META,m)||!update_newer(m->tag,PS5SAVE_RELEASE))return 0;
  unsigned char *b=update_read_payload(m);
  if(!b)return 0;
  free(b);return 1;
}
typedef struct {unsigned char *data;size_t used,cap;} update_buffer_t;
static size_t update_receive(char *ptr,size_t size,size_t count,void *arg) {
  update_buffer_t *b=arg;
  if(size&&count>SIZE_MAX/size)return 0;
  size_t n=size*count;
  if(n>b->cap-b->used)return 0;
  memcpy(b->data+b->used,ptr,n);b->used+=n;return n;
}
static int update_https(const char *url,unsigned char *data,size_t cap,size_t *size) {
  *size=0;
  if(!update_curl_ready)return -1;
  CURL *c=curl_easy_init();
  if(!c)return -1;
  update_buffer_t b={data,0,cap};
  struct curl_blob ca={(void *)updater_ca_start,
                       (size_t)(updater_ca_end-updater_ca_start),CURL_BLOB_NOCOPY};
  CURLcode code=CURLE_OK;
#define UPDATE_OPT(option,value) do {if(code==CURLE_OK)code=curl_easy_setopt(c,option,value);}while(0)
  UPDATE_OPT(CURLOPT_URL,url);
  UPDATE_OPT(CURLOPT_USERAGENT,"PS5SavePlus/" PS5SAVE_RELEASE);
  UPDATE_OPT(CURLOPT_PROTOCOLS_STR,"https");
  UPDATE_OPT(CURLOPT_REDIR_PROTOCOLS_STR,"https");
  UPDATE_OPT(CURLOPT_FOLLOWLOCATION,1L);
  UPDATE_OPT(CURLOPT_MAXREDIRS,5L);
  UPDATE_OPT(CURLOPT_CAINFO_BLOB,&ca);
  UPDATE_OPT(CURLOPT_SSL_VERIFYPEER,1L);
  UPDATE_OPT(CURLOPT_SSL_VERIFYHOST,2L);
  UPDATE_OPT(CURLOPT_FAILONERROR,1L);
  UPDATE_OPT(CURLOPT_CONNECTTIMEOUT,8L);
  UPDATE_OPT(CURLOPT_TIMEOUT,60L);
  UPDATE_OPT(CURLOPT_NOSIGNAL,1L);
  UPDATE_OPT(CURLOPT_WRITEFUNCTION,update_receive);
  UPDATE_OPT(CURLOPT_WRITEDATA,&b);
#undef UPDATE_OPT
  if(code==CURLE_OK)code=curl_easy_perform(c);
  long status=0;
  if(code==CURLE_OK)curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status);
  curl_easy_cleanup(c);
  if(code!=CURLE_OK||status!=200||!b.used)return -1;
  *size=b.used;return 0;
}
#include "pldmgr_update.h"

/* Checking is deliberately metadata-only. Even a verified cached update
 * is just an offer until the user approves that exact version. */
static void update_offer(const update_manifest_t *m,const char *message) {
  pthread_mutex_lock(&update_mutex);
  update_pending=*m;update_state=UPDATE_AVAILABLE;update_message=message;
  pthread_mutex_unlock(&update_mutex);
}
/* The marker records observed managed installation, not merely an update
 * successfully applied through the API. Never silently fall back for it. */
static int update_managed_known(void) {
  struct stat st;
  return !lstat(UPDATE_MANAGED_MODE,&st)||errno!=ENOENT;
}
static int update_remember_managed(void) {
  return update_directory()||update_write_atomic(UPDATE_MANAGED_MODE,(const unsigned char *)"1\n",2);
}
static int update_standalone_allowed(int manager) {
  return pm_standalone_allowed(manager,update_managed_known());
}
static void *update_check_worker(void *arg) {
  int manual=(int)(intptr_t)arg;
  update_manifest_t remote;
  unsigned char manifest[UPDATE_MANIFEST_CAP];size_t n=0;
  pm_copy_t managed;
  int manager=pm_status(manual,&managed);
  if(manager!=1&&!update_standalone_allowed(manager)) {
    update_report(UPDATE_ERROR,manager==-3?"Payload Manager API disabled. Enable it in Payload Manager settings.":
      "Cannot confirm the managed installation. Check Payload Manager and its catalog; standalone fallback refused.");
    return NULL;
  }
  if(manager==1) {
    if(update_remember_managed()) {
      update_report(UPDATE_ERROR,"Could not persist managed installation mode. No update was attempted.");
      return NULL;
    }
    pthread_mutex_lock(&update_mutex);
    update_managed=1;strcpy(update_slot,managed.slot);
    strcpy(update_installed_tag,managed.installed);
    pthread_mutex_unlock(&update_mutex);
    const char *tag=NULL;
    if(managed.available&&strcmp(managed.installed,managed.latest)&&
       !update_newer(PS5SAVE_RELEASE,managed.latest)&&
       !update_newer(managed.installed,managed.latest))tag=managed.latest;
    else if(update_newer(managed.installed,PS5SAVE_RELEASE))tag=managed.installed;
    if(!tag) {
      update_report(!strcmp(managed.installed,PS5SAVE_RELEASE)?UPDATE_CURRENT:UPDATE_ERROR,
                    !strcmp(managed.installed,PS5SAVE_RELEASE)?"Installed and running versions match.":"Payload Manager's installed version differs. Check its catalog.");
      return NULL;
    }
    char url[256];
    int len=snprintf(url,sizeof url,UPDATE_REPO "/download/%s/ps5saveplus-update.txt",tag);
    if(len<=0||(size_t)len>=sizeof url||
       update_https(url,manifest,sizeof manifest-1,&n)||
       update_manifest_parse(manifest,n,&remote)||strcmp(remote.tag,tag)) {
      update_report(UPDATE_ERROR,"Could not verify the Payload Manager release against GitHub.");return NULL;
    }
    update_offer(&remote,!strcmp(tag,PS5SAVE_RELEASE)?
      "Synchronize the installed autoload version through Payload Manager.":
      "Update available through Payload Manager.");
    return NULL;
  }
  if(update_https(UPDATE_LATEST,manifest,sizeof manifest-1,&n)||
     update_manifest_parse(manifest,n,&remote)) {
    update_manifest_t cached;
    if(update_cached(&cached))
      update_offer(&cached,"A verified cached update is available. GitHub could not be reached.");
    else update_report(UPDATE_ERROR,"Could not check GitHub. Check the network and console date.");
    return NULL;
  }
  if(!update_newer(remote.tag,PS5SAVE_RELEASE)) {
    update_report(UPDATE_CURRENT,"No newer release available.");return NULL;
  }
  update_offer(&remote,"Standalone update available. This does not replace a Payload Manager autoload file.");
  return NULL;
}
/* Only update_approve starts this worker. It downloads the exact manifest
 * selected by the user, never a new version discovered mid-download. */
static void *update_download_worker(void *arg) {
  (void)arg;
  pthread_mutex_lock(&update_mutex);
  update_manifest_t approved=update_pending;
  int managed=update_managed;char slot[PM_SLOT_CAP];strcpy(slot,update_slot);
  pthread_mutex_unlock(&update_mutex);
  if(managed) {
    pm_copy_t copy;
    if(pm_status(0,&copy)!=1||strcmp(copy.slot,slot)) {
      update_report(UPDATE_ERROR,"Payload Manager installation changed. Check again.");return NULL;
    }
    char installed[UPDATE_TAG_CAP],result_slot[PM_SLOT_CAP];
    strcpy(installed,copy.installed);strcpy(result_slot,copy.slot);
    if(strcmp(copy.installed,approved.tag)) {
      if(!copy.available||strcmp(copy.latest,approved.tag)||update_newer(copy.installed,approved.tag)) {
        update_report(UPDATE_ERROR,"Payload Manager offer changed. Check again before installing.");return NULL;
      }
      if(pm_action("update",slot,result_slot,installed)) {
        if(pm_status(0,&copy)!=1||strcmp(copy.installed,approved.tag)) {
          update_report(UPDATE_ERROR,"Payload Manager did not confirm the stored update. Check its status before restarting.");return NULL;
        }
        strcpy(result_slot,copy.slot);strcpy(installed,copy.installed);
      }
      if(strcmp(installed,approved.tag)) {
        update_report(UPDATE_ERROR,"Payload Manager stored a different version; it was not launched. Check its autoload before restarting.");return NULL;
      }
    }
    if(update_directory()||update_write_atomic(UPDATE_MANAGED_MODE,(const unsigned char *)"1\n",2)) {
      update_report(UPDATE_ERROR,"Payload Manager stored the update, but local update mode could not be saved.");return NULL;
    }
    pthread_mutex_lock(&update_mutex);
    strcpy(update_slot,result_slot);strcpy(update_installed_tag,installed);
    update_state=UPDATE_READY;update_message="Stored by Payload Manager. Waiting for the backup service to be idle.";
    pthread_mutex_unlock(&update_mutex);
    return NULL;
  }
  /* An installation may have become managed since the user saw the offer. */
  pm_copy_t current;
  if(!update_standalone_allowed(pm_status(0,&current))) {
    update_report(UPDATE_ERROR,"Installation mode changed or cannot be verified. Check for updates again.");
    return NULL;
  }
  if(update_directory()) {update_report(UPDATE_ERROR,"Update storage is unavailable.");return NULL;}
  update_manifest_t cached;
  if(update_cached(&cached)&&update_same(&cached,&approved)) {
    update_report(UPDATE_READY,"Verified update ready. Waiting for the backup service to be idle.");
    return NULL;
  }
  char url[256],manifest[UPDATE_MANIFEST_CAP];
  int len=snprintf(url,sizeof url,UPDATE_REPO "/download/%s/ps5saveplus_%s.elf",
                   approved.tag,approved.tag);
  int n=snprintf(manifest,sizeof manifest,UPDATE_MAGIC "%s\n%zu\n%s\n",
                 approved.tag,approved.size,approved.sha256);
  if(len<0||(size_t)len>=sizeof url||n<=0||(size_t)n>=sizeof manifest) {
    update_report(UPDATE_ERROR,"Invalid release metadata.");return NULL;
  }
  unsigned char *data=malloc(approved.size);
  if(!data) {update_report(UPDATE_ERROR,"Not enough memory to verify the update.");return NULL;}
  size_t got=0;
  int ok=!update_https(url,data,approved.size,&got)&&update_payload_valid(&approved,data,got);
  if(!ok) {
    free(data);
    update_report(UPDATE_ERROR,"Update download or SHA-256/ELF verification failed.");
    return NULL;
  }
  char path[PATH_MAX];
  ok=!update_payload_path(&approved,path)&&!update_write_atomic(path,data,got)&&
     !update_write_atomic(UPDATE_META,(const unsigned char *)manifest,(size_t)n);
  free(data);
  if(!ok) {update_report(UPDATE_ERROR,"Could not save verified update.");return NULL;}
  update_report(UPDATE_READY,"Verified update ready. Waiting for the backup service to be idle.");
  return NULL;
}
static int update_begin(int manual) {
  pthread_mutex_lock(&update_mutex);
  if(!atomic_load(&updates_enabled)) {
    pthread_mutex_unlock(&update_mutex);return -2;
  }
  if(update_busy(update_state)) {
    pthread_mutex_unlock(&update_mutex);return 0;
  }
  time_t now=time(NULL);
  if(manual&&update_last_check&&now>=update_last_check&&now-update_last_check<10) {
    pthread_mutex_unlock(&update_mutex);return -1;
  }
  update_last_check=now;update_state=UPDATE_CHECKING;
  update_message="Checking GitHub releases.";
  memset(&update_pending,0,sizeof update_pending);
  update_managed=0;update_slot[0]=0;update_installed_tag[0]=0;
  pthread_t t;
  if(pthread_create(&t,NULL,update_check_worker,(void *)(intptr_t)manual)) {
    update_state=UPDATE_ERROR;update_message="Could not start update check.";
    pthread_mutex_unlock(&update_mutex);return -1;
  }
  pthread_detach(t);pthread_mutex_unlock(&update_mutex);return 0;
}
/* The version in the POST body binds consent to the displayed offer.
 * Reject outdated offers, duplicate approvals and requests during checks. */
static int update_approve(const char *tag,size_t len) {
  pthread_mutex_lock(&update_mutex);
  if(!atomic_load(&updates_enabled)||!update_can_approve(update_state,&update_pending,tag,len)||
     (!update_newer(update_pending.tag,PS5SAVE_RELEASE)&&
      !(update_managed&&!strcmp(update_pending.tag,PS5SAVE_RELEASE)))) {
    pthread_mutex_unlock(&update_mutex);return -1;
  }
  update_state=UPDATE_DOWNLOADING;update_message="Downloading verified release.";
  pthread_t t;
  if(pthread_create(&t,NULL,update_download_worker,NULL)) {
    update_state=UPDATE_ERROR;update_message="Could not start update download.";
    pthread_mutex_unlock(&update_mutex);return -2;
  }
  pthread_detach(t);pthread_mutex_unlock(&update_mutex);return 0;
}
static void update_start(void) {
  update_curl_ready=curl_global_init(CURL_GLOBAL_DEFAULT)==CURLE_OK;
  if(atomic_load(&updates_enabled))(void)update_begin(0);
  else update_report(UPDATE_DISABLED,"Software updates disabled.");
}
/* Installation is confirmed by the new process after acquiring the
 * exclusive lock and opening its dashboard. No USB or successful backup is
 * required. Candidate files are never a boot authorization by themselves. */
static void update_confirm_running(void) {
  update_manifest_t attempted,installed,failed;
  if(update_read_meta(UPDATE_ATTEMPT,&attempted)||strcmp(attempted.tag,PS5SAVE_RELEASE))return;
  unsigned char *payload=update_read_payload(&attempted);
  if(!payload)return;
  free(payload);
  if(!update_read_meta(UPDATE_INSTALLED,&installed)&&
     !update_same(&installed,&attempted)&&update_newer(attempted.tag,installed.tag)) {
    if(update_write_manifest(UPDATE_PREVIOUS,&installed))return;
  }
  if(update_write_manifest(UPDATE_INSTALLED,&attempted))return;
  if(!update_read_meta(UPDATE_FAILED,&failed)&&update_same(&failed,&attempted))
    (void)unlink(UPDATE_FAILED);
  (void)unlink(UPDATE_ATTEMPT);
  (void)unlink(UPDATE_MANAGED_MODE);
  sync();
}
static double update_clock(void) {
  struct timespec ts;if(clock_gettime(CLOCK_MONOTONIC,&ts))return 0;
  return ts.tv_sec+ts.tv_nsec/1000000000.0;
}
static int update_send(const unsigned char *data,size_t size) {
  int fd=socket(AF_INET,SOCK_STREAM,0);
  if(fd<0)return -1;
  int flags=fcntl(fd,F_GETFL,0);
  if(flags<0||fcntl(fd,F_SETFL,flags|O_NONBLOCK)<0){close(fd);return -1;}
  struct sockaddr_in addr={0};
  addr.sin_family=AF_INET;addr.sin_port=htons(9021);
  addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
  int rc=connect(fd,(struct sockaddr *)&addr,sizeof addr);
  if(rc&&errno!=EINPROGRESS){close(fd);return -1;}
  double deadline=update_clock()+12.0;
  size_t sent=0;
  while(sent<size) {
    double left=deadline-update_clock();
    if(left<=0)break;
    struct pollfd p={.fd=fd,.events=POLLOUT};
    int ready=poll(&p,1,(int)(left*1000)+1);
    if(ready<0&&errno==EINTR)continue;
    if(ready<=0||!(p.revents&POLLOUT)||(p.revents&(POLLERR|POLLHUP|POLLNVAL)))break;
    int err=0;socklen_t elen=sizeof err;
    if(getsockopt(fd,SOL_SOCKET,SO_ERROR,&err,&elen)||err)break;
    size_t chunk=size-sent;if(chunk>65536)chunk=65536;
    ssize_t w=send(fd,data+sent,chunk,0);
    if(w<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;
    if(w<=0)break;
    sent+=(size_t)w;
  }
  rc=sent==size?shutdown(fd,SHUT_WR):-1;
  close(fd);return rc;
}
/* Called before services start or between backup passes. The old process
 * remains active if the local loader cannot transfer the new ELF. */
static int update_handoff(int lock,const update_manifest_t *m) {
  unsigned char *data=update_read_payload(m);
  if(!data) {update_report(UPDATE_ERROR,"Cached update no longer passes verification.");return 0;}
  if(update_write_manifest(UPDATE_ATTEMPT,m)) {
    free(data);update_report(UPDATE_ERROR,"Could not record safe update handoff.");return 0;
  }
  int sent=update_send(data,m->size);free(data);
  if(sent) {
    (void)unlink(UPDATE_ATTEMPT);
    update_report(UPDATE_ERROR,"Local ELF loader (TCP 9021) unavailable or transfer failed. Current payload kept running.");
    return 0;
  }
  double deadline=update_clock()+15.0;
  while(update_clock()<deadline) {
    struct pollfd p={.fd=lock,.events=POLLIN};
    int ready=poll(&p,1,250);
    if(ready<0&&errno==EINTR)continue;
    if(ready<0||(p.revents&(POLLERR|POLLHUP|POLLNVAL)))break;
    if(ready>0&&(p.revents&POLLIN)) {
      int fd=accept(lock,NULL,NULL);if(fd>=0)close(fd);
      return 1;
    }
  }
  update_report(UPDATE_ERROR,"ELF sent but new instance not confirmed. Current payload kept running.");
  return 0;
}

/* On boot, consider only a previously confirmed installation. A persisted
 * unconfirmed handoff quarantines the failing version; try the previous
 * confirmed version if it is newer than this bootstrap, otherwise start
 * this bootstrap. This does not fetch or approve new releases. */
static int update_bootstrap(int lock) {
  struct stat mode;
  if(!lstat(UPDATE_MANAGED_MODE,&mode))return 0;
  update_manifest_t installed,attempt,failed;
  if(update_read_meta(UPDATE_INSTALLED,&installed)||
     !update_newer(installed.tag,PS5SAVE_RELEASE))return 0;
  if(!update_read_meta(UPDATE_ATTEMPT,&attempt)&&update_same(&attempt,&installed)) {
    if(update_write_manifest(UPDATE_FAILED,&installed))return 0;
    (void)unlink(UPDATE_ATTEMPT);
  }
  if(!update_read_meta(UPDATE_FAILED,&failed)&&update_same(&failed,&installed)) {
    if(update_read_meta(UPDATE_PREVIOUS,&installed)||
       !update_newer(installed.tag,PS5SAVE_RELEASE)||
       update_same(&installed,&failed))return 0;
    if(!update_read_meta(UPDATE_ATTEMPT,&attempt)&&update_same(&attempt,&installed))
      return 0; /* both confirmed releases failed to start */
  }
  if(update_handoff(lock,&installed))return 1;
  logq("WARNING: Confirmed local PS5SavePlus version could not start; using bootstrap.");
  return 0;
}

static int update_apply_if_ready(int lock) {
  pthread_mutex_lock(&update_mutex);
  if(!atomic_load(&updates_enabled)||!update_can_apply(update_state)) {
    pthread_mutex_unlock(&update_mutex);return 0;
  }
  update_manifest_t m=update_pending;
  int managed=update_managed;char slot[PM_SLOT_CAP];strcpy(slot,update_slot);
  update_state=UPDATE_APPLYING;update_message=managed?"Launching the stored Payload Manager update.":"Handing verified ELF to local loader.";
  pthread_mutex_unlock(&update_mutex);
  if(managed) {
    pm_copy_t copy;
    if(pm_status(0,&copy)!=1||strcmp(copy.slot,slot)||strcmp(copy.installed,m.tag)) {
      update_report(UPDATE_ERROR,"Payload Manager's stored version changed. Check again.");return 0;
    }
    if(!strcmp(m.tag,PS5SAVE_RELEASE)) {
      update_report(UPDATE_CURRENT,"Installed and running versions match.");return 0;
    }
    char launched_slot[PM_SLOT_CAP],launched[UPDATE_TAG_CAP];
    if(pm_action("launch",slot,launched_slot,launched)||strcmp(launched,m.tag)) {
      update_report(UPDATE_ERROR,"Payload Manager did not confirm launching the approved version.");return 0;
    }
    double deadline=update_clock()+15.0;
    while(update_clock()<deadline) {
      struct pollfd p={.fd=lock,.events=POLLIN};
      int ready=poll(&p,1,250);
      if(ready<0&&errno==EINTR)continue;
      if(ready<0||(p.revents&(POLLERR|POLLHUP|POLLNVAL)))break;
      if(ready>0&&(p.revents&POLLIN)) {
        int fd=accept(lock,NULL,NULL);if(fd>=0)close(fd);
        return 1;
      }
    }
    update_report(UPDATE_ERROR,"Update stored but replacement process did not connect. Current payload kept running.");
    return 0;
  }
  return update_handoff(lock,&m);
}
#endif

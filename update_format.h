/* Strict update metadata and ELF checks, shared by PS5 and host tests. */
#ifndef PS5SAVE_UPDATE_FORMAT_H
#define PS5SAVE_UPDATE_FORMAT_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define UPDATE_TAG_CAP 48
#define UPDATE_MANIFEST_CAP 256
#define UPDATE_MAX_ELF (16u*1024u*1024u)
#define UPDATE_MAGIC "PS5SAVEPLUS-UPDATE-1\n"
typedef struct { uint32_t major,minor,patch,alpha; int stable,beta; } update_version_t;
typedef struct { char tag[UPDATE_TAG_CAP]; size_t size; char sha256[65]; } update_manifest_t;
/* Stable status values shared with the dashboard. Checking never enters
 * READY: an explicit approval must precede downloading and applying. */
enum { UPDATE_IDLE, UPDATE_CHECKING, UPDATE_READY, UPDATE_APPLYING,
       UPDATE_CURRENT, UPDATE_ERROR, UPDATE_AVAILABLE, UPDATE_DOWNLOADING, UPDATE_DISABLED };
static inline int update_busy(int state) {
  return state==UPDATE_CHECKING||state==UPDATE_DOWNLOADING||
         state==UPDATE_READY||state==UPDATE_APPLYING;
}
static inline int update_can_approve(int state,const update_manifest_t *offer,
                                    const char *tag,size_t len) {
  return state==UPDATE_AVAILABLE && len>0 && len<UPDATE_TAG_CAP &&
         strlen(offer->tag)==len && !memcmp(offer->tag,tag,len);
}
static inline int update_can_apply(int state) {return state==UPDATE_READY;}

static inline int update_number(const char **p,uint32_t *out) {
  const char *s=*p;
  if(*s<'0'||*s>'9'||(*s=='0'&&s[1]>='0'&&s[1]<='9')) return -1;
  uint32_t n=0;
  do {
    unsigned digit=(unsigned)(*s-'0');
    if(n>(UINT32_MAX-digit)/10) return -1;
    n=n*10+digit;s++;
  } while(*s>='0'&&*s<='9');
  *out=n;*p=s;return 0;
}
static inline int update_version(const char *tag,update_version_t *v) {
  memset(v,0,sizeof *v);
  if(*tag++!='v'||update_number(&tag,&v->major)||*tag++!='.'||
     update_number(&tag,&v->minor)) return -1;
  int patch_present=*tag=='.';
  if(patch_present) {
    tag++;
    if(update_number(&tag,&v->patch))return -1;
  }
  if(!*tag) {v->stable=1;return 0;}
  if(!strcmp(tag,"b")) {
    /* The canonical compact first beta omits a zero patch. */
    if(patch_present&&!v->patch)return -1;
    v->beta=1;return 0;
  }
  if(!patch_present)return -1;
  if(!strncmp(tag,"-alpha",6))tag+=6;
  else if(!strncmp(tag,"-beta",5)){v->beta=1;tag+=5;}
  else return -1;
  if(!*tag)return 0;
  if(*tag++!='.'||update_number(&tag,&v->alpha)||!v->alpha||*tag)return -1;
  return 0;
}
static inline int update_newer(const char *candidate,const char *current) {
  update_version_t a,b;
  if(update_version(candidate,&a)||update_version(current,&b))return 0;
  if(a.major!=b.major)return a.major>b.major;
  if(a.minor!=b.minor)return a.minor>b.minor;
  if(a.patch!=b.patch)return a.patch>b.patch;
  if(a.stable!=b.stable)return a.stable>b.stable;
  if(a.beta!=b.beta)return a.beta>b.beta;
  return a.alpha>b.alpha;
}
/* Legacy settings granted manual updates, never automatic installation.
 * Preserve the independent backup pause preference during migration. */
static inline int update_controls_parse(const unsigned char *data,size_t len,int *automatic,int *paused) {
  const char current[]="auto_install_payload_updates=0\nbackups_paused=0\n";
  const char legacy[]="software_updates=0\nbackups_paused=0\n";
  const char *fmt=NULL;
  size_t first=0,second=0;
  int old=0;
  if(len==sizeof current-1){fmt=current;first=sizeof("auto_install_payload_updates=")-1;}
  else if(len==sizeof legacy-1){fmt=legacy;first=sizeof("software_updates=")-1;old=1;}
  else return -1;
  second=len-2;
  for(size_t i=0;i<len;i++){
    if(i==first||i==second){if(data[i]!='0'&&data[i]!='1')return -1;}
    else if(data[i]!=(unsigned char)fmt[i])return -1;
  }
  *automatic=!old&&data[first]=='1';
  *paused=data[second]=='1';
  return 0;
}
static inline int update_auto_allowed(int enabled,int manual,int fresh,int newer) {
  return enabled&&!manual&&fresh&&newer;
}
static inline int update_manifest_parse(const unsigned char *data,size_t len,update_manifest_t *m) {
  if(len>=UPDATE_MANIFEST_CAP||len<sizeof UPDATE_MAGIC||memchr(data,0,len))return -1;
  char buf[UPDATE_MANIFEST_CAP];memcpy(buf,data,len);buf[len]=0;
  if(strncmp(buf,UPDATE_MAGIC,sizeof UPDATE_MAGIC-1))return -1;
  char *tag=buf+sizeof UPDATE_MAGIC-1,*end=strchr(tag,'\n');
  if(!end||end==tag||(size_t)(end-tag)>=sizeof m->tag)return -1;
  *end++=0;
  update_version_t v;if(update_version(tag,&v))return -1;
  const char *size=end;uint32_t n;
  if(update_number(&size,&n)||*size++!='\n'||n<64||n>UPDATE_MAX_ELF)return -1;
  if(strlen(size)!=65||size[64]!='\n'||strspn(size,"0123456789abcdef")!=64)return -1;
  memset(m,0,sizeof *m);strcpy(m->tag,tag);m->size=n;memcpy(m->sha256,size,64);
  return 0;
}
static inline uint64_t update_le(const unsigned char *p,unsigned n) {
  uint64_t r=0;for(unsigned i=0;i<n;i++)r|=(uint64_t)p[i]<<(8*i);return r;
}
/* Check the actual target executable layout before handing it to elfldr.
 * Digest and TLS validation are separate, mandatory checks. */
static inline int update_elf_valid(const unsigned char *b,size_t n) {
  if(n<64||memcmp(b,"\177ELF\2\1\1",7)|| (b[7]!=0&&b[7]!=9) ||
     (update_le(b+16,2)!=2&&update_le(b+16,2)!=3)||update_le(b+18,2)!=62||
     update_le(b+20,4)!=1||update_le(b+52,2)!=64)return 0;
  uint64_t ph=update_le(b+32,8),ents=update_le(b+54,2),count=update_le(b+56,2);
  if(ents!=56||!count||ph<64||ph>n||count>(n-ph)/ents)return 0;
  int loads=0;
  for(uint64_t i=0;i<count;i++) {
    const unsigned char *p=b+ph+i*ents;
    if(update_le(p,4)!=1)continue;
    uint64_t off=update_le(p+8,8),files=update_le(p+32,8),mem=update_le(p+40,8);
    if(off>n||files>n-off||files>mem)return 0;
    if(files)loads++;
  }
  return loads>0;
}
#endif

/* Bounded JSON reader for Payload Manager API v1. The parser ignores unknown
 * fields, rejects malformed/duplicate requested keys and never treats text
 * embedded in a string as an API field. */
#ifndef PS5SAVEPLUS_PLDMGR_JSON_H
#define PS5SAVEPLUS_PLDMGR_JSON_H
#include <stddef.h>
#include <string.h>
#include <ctype.h>
#define PM_JSON_TOKENS 512
#define PM_SLOT_CAP 128
/* No implicit independent update for a known managed installation, or
 * when the manager reports an ambiguous/disabled API. */
static inline int pm_standalone_allowed(int status,int known_managed) {
  return !known_managed&&(status==0||status==-2);
}
typedef struct {size_t start,end;int next;char type;} pm_token_t;
typedef struct {const char *s;size_t n,pos;int count;pm_token_t t[PM_JSON_TOKENS];} pm_json_t;
static inline void pm_ws(pm_json_t *j) {
  while(j->pos<j->n&&strchr(" \t\r\n",j->s[j->pos])&&j->s[j->pos])j->pos++;
}
static inline int pm_string_end(pm_json_t *j) {
  if(j->pos>=j->n||j->s[j->pos++]!='"')return -1;
  while(j->pos<j->n) {
    unsigned char ch=(unsigned char)j->s[j->pos++];
    if(ch=='"')return 0;
    if(ch<32)return -1;
    if(ch=='\\') {
      if(j->pos>=j->n)return -1;
      ch=(unsigned char)j->s[j->pos++];
      if(ch=='u') {
        for(int i=0;i<4;i++)if(j->pos>=j->n||!isxdigit((unsigned char)j->s[j->pos++]))return -1;
      } else if(!ch||!strchr("\"\\/bfnrt",ch))return -1;
    }
  }
  return -1;
}
static inline int pm_value(pm_json_t *j,int depth) {
  pm_ws(j);
  if(depth>16||j->count>=PM_JSON_TOKENS||j->pos>=j->n)return -1;
  int i=j->count++;
  pm_token_t *t=&j->t[i];
  t->start=j->pos;
  char ch=j->s[j->pos];t->type=ch;
  if(ch=='"' ) {
    if(pm_string_end(j))return -1;
  } else if(ch=='{'||ch=='[') {
    char end=ch=='{'?'}':']';
    j->pos++;pm_ws(j);
    if(j->pos>=j->n)return -1;
    if(j->s[j->pos]!=end)for(;;) {
      pm_ws(j);
      if(ch=='{') {
        if(j->pos>=j->n||j->s[j->pos]!='"'||pm_value(j,depth+1)<0)return -1;
        pm_ws(j);
        if(j->pos>=j->n||j->s[j->pos++]!=':')return -1;
      }
      if(pm_value(j,depth+1)<0)return -1;
      pm_ws(j);
      if(j->pos>=j->n)return -1;
      if(j->s[j->pos]==end)break;
      if(j->s[j->pos++]!=',')return -1;
    }
    j->pos++;
  } else {
    while(j->pos<j->n&&!strchr(",]} \t\r\n",j->s[j->pos])) {
      if(!j->s[j->pos])return -1;
      j->pos++;
    }
    size_t n=j->pos-t->start;
    const char *p=j->s+t->start;
    if(!n)return -1;
    if(!((n==4&&(!memcmp(p,"true",4)||!memcmp(p,"null",4)))||
         (n==5&&!memcmp(p,"false",5)))) {
      size_t k=0;
      if(p[k]=='-')k++;
      if(k>=n||p[k]<'0'||p[k]>'9')return -1;
      if(p[k]=='0')k++;
      else while(k<n&&isdigit((unsigned char)p[k]))k++;
      if(k<n&&p[k]=='.') {
        size_t first=++k;while(k<n&&isdigit((unsigned char)p[k]))k++;
        if(k==first)return -1;
      }
      if(k<n&&(p[k]=='e'||p[k]=='E')) {
        k++;if(k<n&&(p[k]=='+'||p[k]=='-'))k++;
        size_t first=k;while(k<n&&isdigit((unsigned char)p[k]))k++;
        if(k==first)return -1;
      }
      if(k!=n)return -1;
    }
  }
  t->end=j->pos;t->next=j->count;return i;
}
static inline int pm_parse(pm_json_t *j,const char *s,size_t n) {
  memset(j,0,sizeof *j);j->s=s;j->n=n;
  if(pm_value(j,0)!=0)return -1;
  pm_ws(j);return j->pos==n&&j->t[0].type=='{'?0:-1;
}
static inline int pm_text_eq(const pm_json_t *j,int i,const char *s) {
  return i>=0&&i<j->count&&j->t[i].type=='"'&&
    j->t[i].end-j->t[i].start==strlen(s)+2&&
    !memcmp(j->s+j->t[i].start+1,s,strlen(s));
}
static inline int pm_field(const pm_json_t *j,int obj,const char *key) {
  if(obj<0||obj>=j->count||j->t[obj].type!='{')return -1;
  int result=-1;
  for(int i=obj+1;i<j->t[obj].next;) {
    int val=j->t[i].next;
    if(val>=j->t[obj].next)return -1;
    if(pm_text_eq(j,i,key)) {if(result>=0)return -1;result=val;}
    i=j->t[val].next;
  }
  return result;
}
static inline int pm_bool(const pm_json_t *j,int i) {
  if(i<0||i>=j->count)return -1;
  size_t n=j->t[i].end-j->t[i].start;const char *p=j->s+j->t[i].start;
  if(n==4&&!memcmp(p,"true",4))return 1;
  if(n==5&&!memcmp(p,"false",5))return 0;
  return -1;
}
static inline int pm_string(const pm_json_t *j,int i,char *out,size_t cap) {
  if(i<0||i>=j->count||j->t[i].type!='"')return -1;
  size_t n=j->t[i].end-j->t[i].start-2;
  const char *p=j->s+j->t[i].start+1;
  if(n>=cap||memchr(p,'\\',n))return -1;
  memcpy(out,p,n);out[n]=0;return 0;
}
#include <stdio.h>
#define PS5SAVEPLUS_RELEASE_URL "https://github.com/jolissipo/PS5SavePlus/releases"
#define PM_CATALOG PS5SAVEPLUS_RELEASE_URL "/latest/download/ps5saveplus.json"
#define UPDATE_CATALOG_CAP 32768
static inline int update_catalog_parse(const char *buf,size_t n,update_manifest_t *out) {
  pm_json_t j;
  if(n>=UPDATE_CATALOG_CAP||pm_parse(&j,buf,n))return -1;
  int items=pm_field(&j,0,"payloads");
  if(items<0||j.t[items].type!='[')return -1;
  int i=items+1;
  if(i>=j.t[items].next||j.t[i].next!=j.t[items].next||
     !pm_text_eq(&j,pm_field(&j,i,"id"),"ps5saveplus"))return -1;
  update_manifest_t m={0};
  update_version_t v;
  if(pm_string(&j,pm_field(&j,i,"version"),m.tag,sizeof m.tag)||
     update_version(m.tag,&v)||
     pm_string(&j,pm_field(&j,i,"checksum"),m.sha256,sizeof m.sha256)||
     strlen(m.sha256)!=64||strspn(m.sha256,"0123456789abcdef")!=64)return -1;
  int si=pm_field(&j,i,"size");
  if(si<0)return -1;
  const char *p=j.s+j.t[si].start;
  uint32_t size;
  if(update_number(&p,&size)||p!=j.s+j.t[si].end||
     size<64||size>UPDATE_MAX_ELF)return -1;
  m.size=size;
  char elf[UPDATE_TAG_CAP+24],url[256];
  int len=snprintf(elf,sizeof elf,"ps5saveplus_%s.elf",m.tag);
  if(len<0||(size_t)len>=sizeof elf||
     !pm_text_eq(&j,pm_field(&j,i,"filename"),elf))return -1;
  len=snprintf(url,sizeof url,PS5SAVEPLUS_RELEASE_URL "/download/%s/%s",m.tag,elf);
  if(len<0||(size_t)len>=sizeof url||
     !pm_text_eq(&j,pm_field(&j,i,"url"),url))return -1;
  *out=m;return 0;
}
#define PM_OFFICIAL "https://itsplk.github.io/ps5-payloads-mirror/payloads_v2.json"
typedef struct {char slot[PM_SLOT_CAP],installed[UPDATE_TAG_CAP],latest[UPDATE_TAG_CAP];int available;} pm_copy_t;
static inline int pm_safe_slot(const char *s) {
  if(strncmp(s,"repo/ps5saveplus@",17)||strlen(s)!=25)return 0;
  for(const char *p=s+17;*p;p++)if(!isxdigit((unsigned char)*p))return 0;
  return 1;
}
/* Compact beta tags are canonical. Only historical alpha catalog aliases
 * need expansion to the original GitHub release tag. */
static inline int pm_normalize_tag(char tag[UPDATE_TAG_CAP]) {
  update_version_t v;
  if(!update_version(tag,&v))return 0;
  size_t n=strlen(tag);
  if(n<2||n+5>=UPDATE_TAG_CAP||tag[n-1]!='a')return -1;
  char full[UPDATE_TAG_CAP];
  memcpy(full,tag,n-1);full[n-1]=0;
  strcat(full,"-alpha");
  if(update_version(full,&v)||v.stable||v.alpha||v.beta)return -1;
  strcpy(tag,full);
  return 0;
}
/* 1 = exactly one supported managed slot, 0 = not catalog-managed,
 * -1 = ambiguous, stale or malformed. Never choose a slot heuristically. */
static inline int pm_parse_status(const char *buf,size_t n,pm_copy_t *out) {
  pm_json_t j;
  memset(out,0,sizeof *out);
  if(pm_parse(&j,buf,n)||pm_bool(&j,pm_field(&j,0,"ok"))!=1||
     !pm_text_eq(&j,pm_field(&j,0,"id"),"ps5saveplus"))return -1;
  int slots=pm_field(&j,0,"slots");
  if(slots<0||j.t[slots].type!='[')return -1;
  int first=slots+1,end=j.t[slots].next;
  if(first==end)return 0;
  if(j.t[first].next!=end)return -1;
  if(pm_text_eq(&j,pm_field(&j,first,"kind"),"local"))return 0;
  if(!pm_text_eq(&j,pm_field(&j,first,"kind"),"repo"))return -1;
  int source=pm_field(&j,first,"source_url");
  if(!pm_text_eq(&j,source,PM_CATALOG)&&!pm_text_eq(&j,source,PM_OFFICIAL))return -1;
  if(pm_bool(&j,pm_field(&j,first,"updatable"))!=1||
     pm_bool(&j,pm_field(&j,first,"stale"))!=0||
     pm_string(&j,pm_field(&j,first,"slot"),out->slot,sizeof out->slot)||
     !pm_safe_slot(out->slot)||
     pm_string(&j,pm_field(&j,first,"installed_version"),out->installed,sizeof out->installed)||
     pm_string(&j,pm_field(&j,first,"latest_version"),out->latest,sizeof out->latest))return -1;
  if(pm_normalize_tag(out->installed)||pm_normalize_tag(out->latest))return -1;
  out->available=pm_bool(&j,pm_field(&j,first,"update_available"));
  return out->available<0?-1:1;
}
static inline int pm_parse_action(const char *buf,size_t n,char slot[PM_SLOT_CAP],char tag[UPDATE_TAG_CAP]) {
  pm_json_t j;
  if(pm_parse(&j,buf,n)||pm_bool(&j,pm_field(&j,0,"ok"))!=1||
     pm_string(&j,pm_field(&j,0,"slot"),slot,PM_SLOT_CAP)||!pm_safe_slot(slot)||
     pm_string(&j,pm_field(&j,0,"version"),tag,UPDATE_TAG_CAP))return -1;
  return pm_normalize_tag(tag);
}
#endif

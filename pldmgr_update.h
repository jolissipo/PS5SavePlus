/* Only the documented loopback API may touch manager-owned installations. */
#ifndef PS5SAVEPLUS_PLDMGR_UPDATE_H
#define PS5SAVEPLUS_PLDMGR_UPDATE_H
#include "pldmgr_json.h"
#define PM_RESPONSE_CAP 32768
static int pm_request(const char *endpoint,int post,char *buf,size_t *n,long timeout) {
  *n=0;
  if(!update_curl_ready)return -1;
  CURL *curl=curl_easy_init();
  if(!curl)return -1;
  char url[512];
  int len=snprintf(url,sizeof url,"http://127.0.0.1:8084/api/v1/%s",endpoint);
  if(len<=0||(size_t)len>=sizeof url){curl_easy_cleanup(curl);return -1;}
  update_buffer_t data={(unsigned char *)buf,0,PM_RESPONSE_CAP-1};
  struct curl_slist *headers=NULL;
  CURLcode code=CURLE_OK;
#define PM_OPT(k,v) do {if(code==CURLE_OK)code=curl_easy_setopt(curl,k,v);}while(0)
  PM_OPT(CURLOPT_URL,url);
  PM_OPT(CURLOPT_PROTOCOLS_STR,"http");
  PM_OPT(CURLOPT_PROXY,"");
  PM_OPT(CURLOPT_CONNECTTIMEOUT,2L);
  PM_OPT(CURLOPT_TIMEOUT,timeout);
  PM_OPT(CURLOPT_NOSIGNAL,1L);
  PM_OPT(CURLOPT_WRITEFUNCTION,update_receive);
  PM_OPT(CURLOPT_WRITEDATA,&data);
  if(post) {
    headers=curl_slist_append(NULL,"X-PLDMGR-Request: 1");
    if(!headers)code=CURLE_OUT_OF_MEMORY;
    PM_OPT(CURLOPT_HTTPHEADER,headers);
    PM_OPT(CURLOPT_POST,1L);
    PM_OPT(CURLOPT_POSTFIELDS,"");
    PM_OPT(CURLOPT_POSTFIELDSIZE,0L);
  }
#undef PM_OPT
  if(code==CURLE_OK)code=curl_easy_perform(curl);
  long status=0;
  if(code==CURLE_OK)curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);
  curl_slist_free_all(headers);curl_easy_cleanup(curl);
  if(code!=CURLE_OK||status!=200||!data.used)return -1;
  buf[data.used]=0;*n=data.used;return 0;
}
static int pm_status(int refresh,pm_copy_t *out) {
  char *buf=malloc(PM_RESPONSE_CAP);
  if(!buf)return -1;
  size_t n;
  /* -2: manager unavailable, -3: API explicitly disabled.
   * Neither proves that a previously managed slot has disappeared. */
  int rc=-2;
  if(!pm_request("info",0,buf,&n,5L)) {
    pm_json_t j;
    if(pm_parse(&j,buf,n)||pm_bool(&j,pm_field(&j,0,"ok"))!=1)rc=-1;
    else if(pm_bool(&j,pm_field(&j,0,"enabled"))==0)rc=-3;
    else if(pm_bool(&j,pm_field(&j,0,"enabled"))==1) {
      int api=pm_field(&j,0,"api");
      if(api<0||j.t[api].end-j.t[api].start>9||
         strspn(j.s+j.t[api].start,"0123456789")!=j.t[api].end-j.t[api].start||
         j.s[j.t[api].start]=='0')rc=-1;
      else {
        rc=pm_request(refresh?"status?id=ps5saveplus&refresh=1":"status?id=ps5saveplus",0,buf,&n,120L)?
          -1:pm_parse_status(buf,n,out);
      }
    } else rc=-1;
  }
  free(buf);return rc;
}
static int pm_action(const char *method,const char *slot,char result_slot[PM_SLOT_CAP],
                     char tag[UPDATE_TAG_CAP]) {
  if(!pm_safe_slot(slot))return -1;
  char endpoint[256],encoded[PM_SLOT_CAP*3];
  size_t pos=0;
  for(const char *p=slot;*p;p++) {
    if(*p=='/'||*p=='@') {
      int n=snprintf(encoded+pos,sizeof encoded-pos,"%%%02X",(unsigned char)*p);
      if(n!=3)return -1;
      pos+=3;
    } else encoded[pos++]=*p;
  }
  encoded[pos]=0;
  int len=snprintf(endpoint,sizeof endpoint,"%s?slot=%s",method,encoded);
  if(len<=0||(size_t)len>=sizeof endpoint)return -1;
  char *buf=malloc(PM_RESPONSE_CAP);if(!buf)return -1;
  size_t n;
  int rc=pm_request(endpoint,1,buf,&n,!strcmp(method,"launch")?10L:120L)?
    -1:pm_parse_action(buf,n,result_slot,tag);
  free(buf);return rc;
}
#endif

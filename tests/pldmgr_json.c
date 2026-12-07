#include <assert.h>
#include <stdio.h>
#include "../update_format.h"
#include "../pldmgr_json.h"
#define SLOT "repo/ps5saveplus@1a2b3c4d"
#define ITEM "{\"slot\":\"" SLOT "\",\"kind\":\"repo\",\"source_url\":\"" PM_CATALOG "\",\"installed_version\":\"v0.1.8-alpha\",\"latest_version\":\"v0.1.9-alpha\",\"update_available\":true,\"updatable\":true,\"stale\":false}"
#define PREFIX "{\"ok\":true,\"id\":\"ps5saveplus\",\"installed\":true,\"slots\":["
int main(void) {
  pm_copy_t copy;
  const char one[]=PREFIX ITEM "]}";
  assert(pm_parse_status(one,strlen(one),&copy)==1);
  assert(!strcmp(copy.slot,SLOT)&&copy.available);
  assert(!strcmp(copy.latest,"v0.1.9-alpha"));
  const char short_status[]=PREFIX "{\"slot\":\"" SLOT "\",\"kind\":\"repo\",\"source_url\":\"" PM_CATALOG "\",\"installed_version\":\"v0.1.9a\",\"latest_version\":\"v0.1.10a\",\"update_available\":true,\"updatable\":true,\"stale\":false}]}";
  assert(pm_parse_status(short_status,strlen(short_status),&copy)==1);
  assert(!strcmp(copy.installed,"v0.1.9-alpha"));
  assert(!strcmp(copy.latest,"v0.1.10-alpha"));
  assert(update_newer(copy.latest,copy.installed));
  const char mixed_status[]=PREFIX "{\"slot\":\"" SLOT "\",\"kind\":\"repo\",\"source_url\":\"" PM_CATALOG "\",\"installed_version\":\"v0.1.8-alpha\",\"latest_version\":\"v0.1.9a\",\"update_available\":true,\"updatable\":true,\"stale\":false}]}";
  assert(pm_parse_status(mixed_status,strlen(mixed_status),&copy)==1);
  assert(!strcmp(copy.installed,"v0.1.8-alpha")&&!strcmp(copy.latest,"v0.1.9-alpha"));
  const char two[]=PREFIX ITEM "," ITEM "]}";
  assert(pm_parse_status(two,strlen(two),&copy)==-1);
  const char local[]=PREFIX "{\"kind\":\"local\"}]}";
  assert(pm_parse_status(local,strlen(local),&copy)==0);
  const char malformed[]=PREFIX ITEM ",]}";
  assert(pm_parse_status(malformed,strlen(malformed),&copy)==-1);
  const char action[]="{\"ok\":true,\"slot\":\"" SLOT "\",\"version\":\"v0.1.9-alpha\"}";
  char slot[PM_SLOT_CAP],tag[UPDATE_TAG_CAP];
  assert(!pm_parse_action(action,strlen(action),slot,tag));
  assert(!strcmp(tag,"v0.1.9-alpha"));
  const char short_action[]="{\"ok\":true,\"slot\":\"" SLOT "\",\"version\":\"v0.1.9a\"}";
  assert(!pm_parse_action(short_action,strlen(short_action),slot,tag));
  assert(!strcmp(tag,"v0.1.9-alpha"));
  char aliases[][UPDATE_TAG_CAP]={"v0.1.9a","v0.1.10a","v1.0.0","v0.1.9-alpha.2","v01.1.9a","v0.1.9aa","v0.1.9a/../","0.1.9a","v0.1.9a.1","v0.1.9-a"};
  const char *expected[]={"v0.1.9-alpha","v0.1.10-alpha","v1.0.0","v0.1.9-alpha.2"};
  for(size_t i=0;i<sizeof aliases/sizeof aliases[0];i++){
    if(i<sizeof expected/sizeof expected[0]){
      assert(!pm_normalize_tag(aliases[i]));
      assert(!strcmp(aliases[i],expected[i]));
    }else assert(pm_normalize_tag(aliases[i]));
  }
  char beta[UPDATE_TAG_CAP]="v0.2b";
  assert(!pm_normalize_tag(beta)&&!strcmp(beta,"v0.2b"));
  strcpy(beta,"v0.2.1b");assert(!pm_normalize_tag(beta)&&!strcmp(beta,"v0.2.1b"));
  strcpy(beta,"v0.2.0-beta");assert(!pm_normalize_tag(beta)&&!strcmp(beta,"v0.2.0-beta"));
  assert(!pm_safe_slot("repo/ps5save@1a2b3c4d"));
  assert(pm_standalone_allowed(0,0));
  assert(pm_standalone_allowed(-2,0));
  for(int s=-3;s<=1;s++)assert(!pm_standalone_allowed(s,1));
  assert(!pm_standalone_allowed(-3,0));
  assert(!pm_standalone_allowed(-1,0));
  assert(!pm_standalone_allowed(1,0));
  #define META "{\"name\":\"PS5Save+ Repository\",\"icons_url\":\"" PM_CATALOG "\",\"icons\":{\"ps5saveplus\":\"data:image/png;base64,abc=\"},\"payloads\":[{"
  #define DATA "\"id\":\"ps5saveplus\",\"version\":\"v0.2b\",\"filename\":\"ps5saveplus_v0.2b.elf\",\"url\":\"" PS5SAVEPLUS_RELEASE_URL "/download/v0.2b/ps5saveplus_v0.2b.elf\",\"checksum\":\"0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\","
  const char good[]=META DATA "\"size\":128}]}";
  update_manifest_t manifest;
  assert(!update_catalog_parse(good,strlen(good),&manifest));
  assert(manifest.size==128&&!strcmp(manifest.tag,"v0.2b"));
  const char dup[]=META DATA "\"size\":128,\"size\":129}]}";
  assert(update_catalog_parse(dup,strlen(dup),&manifest));
  const char huge[]=META DATA "\"size\":16777217}]}";
  assert(update_catalog_parse(huge,strlen(huge),&manifest));
  const char decimal[]=META DATA "\"size\":128.0}]}";
  assert(update_catalog_parse(decimal,strlen(decimal),&manifest));
  const char strsize[]=META DATA "\"size\":\"128\"}]}";
  assert(update_catalog_parse(strsize,strlen(strsize),&manifest));
  char bad[sizeof good];memcpy(bad,good,sizeof good);
  char *p=strstr(bad,"/download/v0.2b/");assert(p);p[12]='9';
  assert(update_catalog_parse(bad,strlen(bad),&manifest));
  memcpy(bad,good,sizeof good);p=strstr(bad,"0123456789abcdef");assert(p);*p='g';
  assert(update_catalog_parse(bad,strlen(bad),&manifest));
  assert(update_catalog_parse(good,strlen(good)-1,&manifest));
  puts("PASS unified catalog integrity and strict metadata parsing");
  puts("PASS managed update JSON, exact slot identity, local and ambiguous slot rejection, managed fallback protection");
  return 0;
}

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
  assert(!pm_safe_slot("repo/ps5save@1a2b3c4d"));
  assert(pm_standalone_allowed(0,0));
  assert(pm_standalone_allowed(-2,0));
  for(int s=-3;s<=1;s++)assert(!pm_standalone_allowed(s,1));
  assert(!pm_standalone_allowed(-3,0));
  assert(!pm_standalone_allowed(-1,0));
  assert(!pm_standalone_allowed(1,0));
  puts("PASS managed update JSON, exact slot identity, local and ambiguous slot rejection, managed fallback protection");
  return 0;
}

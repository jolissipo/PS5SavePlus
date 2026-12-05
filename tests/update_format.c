#include <assert.h>
#include <stdio.h>
#include "../update_format.h"
#define GOOD "PS5SAVEPLUS-UPDATE-1\nv0.1.10-alpha\n128\n" \
             "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n"
int main(void) {
  update_manifest_t m;
  assert(update_newer("v0.1.10-alpha","v0.1.9-alpha"));
  assert(update_newer("v0.1.4-alpha.2","v0.1.4-alpha"));
  assert(update_newer("v1.0.0","v1.0.0-alpha.9"));
  assert(!update_newer("v1.0.0-alpha","v1.0.0"));
  assert(!update_newer("v0.1.4-alpha","v0.1.4-alpha"));
  assert(!update_newer("v0.1.3-alpha","v0.1.4-alpha"));
  assert(!update_newer("v999999999999999.0.1","v0.1.4-alpha"));
  assert(!update_newer("v01.1.0","v0.1.4-alpha"));
  assert(!update_newer("v0.1.5-alpha/../../x","v0.1.4-alpha"));
  assert(!update_manifest_parse((const unsigned char *)GOOD,sizeof GOOD-1,&m));
  assert(!strcmp(m.tag,"v0.1.10-alpha")&&m.size==128&&strlen(m.sha256)==64);
  assert(update_manifest_parse((const unsigned char *)GOOD,sizeof GOOD-2,&m));
  assert(update_manifest_parse((const unsigned char *)GOOD "\n",sizeof GOOD,&m));
  assert(update_manifest_parse((const unsigned char *)"garbage",7,&m));
  char bad[]=GOOD;bad[sizeof bad-3]='g';
  assert(update_manifest_parse((const unsigned char *)bad,sizeof bad-1,&m));
  char nul[]=GOOD;nul[20]=0;
  assert(update_manifest_parse((const unsigned char *)nul,sizeof nul-1,&m));
  unsigned char elf[128]={0};
  memcpy(elf,"\177ELF\2\1\1",7);elf[7]=9;elf[16]=3;elf[18]=62;elf[20]=1;
  elf[32]=64;elf[52]=64;elf[54]=56;elf[56]=1;
  elf[64]=1;elf[64+8]=120;elf[64+32]=8;elf[64+40]=8;
  assert(update_elf_valid(elf,sizeof elf));
  elf[18]=3;assert(!update_elf_valid(elf,sizeof elf));elf[18]=62;
  elf[64+32]=9;assert(!update_elf_valid(elf,sizeof elf));
  elf[64+32]=8;assert(!update_elf_valid(elf,100));
  assert(update_can_approve(UPDATE_AVAILABLE,&m,m.tag,strlen(m.tag)));
  assert(!update_can_approve(UPDATE_CHECKING,&m,m.tag,strlen(m.tag)));
  assert(!update_can_approve(UPDATE_DOWNLOADING,&m,m.tag,strlen(m.tag)));
  assert(!update_can_approve(UPDATE_AVAILABLE,&m,"v0.1.11-alpha",13));
  assert(!update_can_approve(UPDATE_AVAILABLE,&m,m.tag,strlen(m.tag)-1));
  assert(!update_can_approve(UPDATE_AVAILABLE,&m,"",0));
  for(int state=UPDATE_IDLE;state<=UPDATE_DOWNLOADING;state++)
    assert(update_can_apply(state)==(state==UPDATE_READY));
  assert(update_busy(UPDATE_DOWNLOADING)&&!update_busy(UPDATE_AVAILABLE));
  puts("PASS update release ordering, strict metadata, ELF architecture and bounds");
  puts("PASS explicit version-bound approval and install state gate");
  return 0;
}

#include "detail/Portal.h"
#include <assert.h>
#include <string.h>
using namespace tct_detail;
int main() {
  char magic[maxMagic+1];
  assert(parsePortal("https://captive4.tokuyama.ac.jp:1003/fgtauth?0123456789abcdef",magic));
  assert(!strcmp(magic,"0123456789abcdef"));
  assert(parsePortal("https://captive4.tokuyama.ac.jp:1003/fgtauth?magic=0123456789abcdef",magic));
  const char* bad[]={
    "http://captive4.tokuyama.ac.jp:1003/fgtauth?0123456789abcdef",
    "https://captive4.tokuyama.ac.jp.evil:1003/fgtauth?0123456789abcdef",
    "https://captive4.tokuyama.ac.jp@evil:1003/fgtauth?0123456789abcdef",
    "https://evil/captive4.tokuyama.ac.jp:1003/fgtauth?0123456789abcdef",
    "https://captive4.tokuyama.ac.jp:443/fgtauth?0123456789abcdef",
    "https://captive4.tokuyama.ac.jp:1003/fgtauth?0123456789abcdef&x=1",
    "https://captive4.tokuyama.ac.jp:1003/fgtauth?0123456789abcdef#x",
    "https://captive4.tokuyama.ac.jp:1003/fgtauth?xyz"
  };
  for(auto s:bad) assert(!parsePortal(s,magic));
  assert(findPortal("<script>window.location=\"https://captive4.tokuyama.ac.jp:1003/fgtauth?0123456789abcdef\";</script>",magic));
  assert(!findPortal("<script>window.location=\"https://evil/\";</script>",magic));
  char out[64];
  assert(urlEncode("a+b&c= %",out,sizeof(out)));
  assert(!strcmp(out,"a%2Bb%26c%3D%20%25"));
  assert(!urlEncode("abc",out,3));
  assert(elapsed(5,UINT32_MAX-4,10));
  char clear[]="abc"; wipe(clear,sizeof(clear)); assert(clear[0]==0 && clear[2]==0);
}

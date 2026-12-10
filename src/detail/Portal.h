#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace tct_detail {
static constexpr char portalPrefix[] = "https://captive4.tokuyama.ac.jp:1003/fgtauth?";
static constexpr char discoveryURL[] = "http://www.msftconnecttest.com/connecttest.txt";
static constexpr char probeURL[] = "https://www.google.com/generate_204";
static constexpr size_t maxMagic = 128;

inline bool hex(char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
inline bool parsePortal(const char* s, char (&magic)[maxMagic+1]) {
  magic[0] = 0;
  const size_t prefix = sizeof(portalPrefix)-1;
  if (!s || strncmp(s, portalPrefix, prefix)) return false;
  s += prefix;
  if (!strncmp(s,"magic=",6)) s += 6;
  size_t n = 0;
  while (hex(s[n])) {
    if (++n > maxMagic) return false;
  }
  if (n < 8 || s[n] != '\0') return false;
  memcpy(magic,s,n); magic[n] = 0;
  return true;
}
// Only accept a complete quoted URL, not a URL substring in an arbitrary hostname.
inline bool findPortal(const char* body, char (&magic)[maxMagic+1]) {
  magic[0] = 0;
  if (!body) return false;
  for (const char* p = body; *p; ++p) {
    if (*p != '"' && *p != '\'') continue;
    const char* end = strchr(p+1,*p);
    if (!end) continue;
    size_t n = static_cast<size_t>(end-p-1);
    if (n >= sizeof(portalPrefix)-1 && n <= sizeof(portalPrefix)+6+maxMagic) {
      char url[sizeof(portalPrefix)+6+maxMagic+1];
      memcpy(url,p+1,n); url[n]=0;
      if (parsePortal(url,magic)) return true;
    }
  }
  return false;
}
inline bool urlEncode(const char* in, char* out, size_t cap) {
  static constexpr char digits[] = "0123456789ABCDEF";
  if (!in || !out || !cap) return false;
  size_t n=0;
  for (; *in; ++in) {
    unsigned char c=static_cast<unsigned char>(*in);
    bool safe=(c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~';
    if (cap-n <= (safe?1u:3u)) { out[0]=0; return false; }
    if (safe) out[n++]=c;
    else { out[n++]='%'; out[n++]=digits[c>>4]; out[n++]=digits[c&15]; }
  }
  out[n]=0;
  return true;
}
inline void wipe(void* p,size_t n) {
  volatile unsigned char* v=static_cast<volatile unsigned char*>(p);
  while(n--) *v++=0;
}
inline bool elapsed(uint32_t now,uint32_t start,uint32_t ms) {
  return static_cast<uint32_t>(now-start)>=ms;
}
}

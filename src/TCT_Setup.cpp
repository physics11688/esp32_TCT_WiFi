#include "TCT_Setup.h"
#include "detail/Portal.h"
#include <esp_random.h>
#include <stdio.h>
#include <strings.h>
#include <stdlib.h>

namespace {
using namespace tct_detail;
constexpr size_t lineCap=512, bodyCap=512;
constexpr uint32_t requestTimeout=3000;
const char* const pageStart=
  "<!doctype html><html lang=ja><meta charset=utf-8>"
  "<meta name=viewport content='width=device-width,initial-scale=1'>"
  "<title>TCT Wi-Fi Setup</title><style>body{font:16px system-ui;max-width:360px;margin:40px auto;padding:16px}"
  "input,button{box-sizing:border-box;width:100%;padding:10px;margin:8px 0;font:inherit}</style>"
  "<h2>TCT Wi-Fi Setup</h2><form method=post action='/setup'>"
  "<label>ユーザー名<input name=u required maxlength=64 autocomplete=username></label>"
  "<label>パスワード<input name=p type=password required maxlength=64 autocomplete=current-password></label>"
  "<input type=hidden name=t value='";
const char* const pageEnd="'><button>設定する</button></form><p>設定後、アクセスポイントは停止します。</p></html>";
int nextByte(WiFiClient& c,uint32_t start) {
  while (!elapsed(millis(),start,requestTimeout)) {
    if (c.available()) return c.read();
    if (!c.connected()) return -1;
    delay(5);
  }
  return -1;
}
bool readLine(WiFiClient& c,char* out,size_t cap,uint32_t start) {
  size_t n=0;
  while(n+1<cap) {
    int b=nextByte(c,start);
    if(b<0 || b==0) return false;
    if(b=='\n') {
      if(!n || out[n-1]!='\r') return false;
      out[n-1]=0; return true;
    }
    out[n++]=static_cast<char>(b);
  }
  return false;
}
int digit(char c) {
  if(c>='0'&&c<='9') return c-'0';
  if(c>='a'&&c<='f') return c-'a'+10;
  if(c>='A'&&c<='F') return c-'A'+10;
  return -1;
}
bool decode(const char* p,char* out,size_t cap) {
  size_t n=0;
  while(*p) {
    unsigned char c=*p++;
    if(c=='%') {
      if(!p[0]||!p[1]) return false;
      int a=digit(p[0]),b=digit(p[1]);
      if(a<0||b<0) return false;
      c=(a<<4)|b; p+=2;
    } else if(c=='+') c=' ';
    if(c==0 || c<32 || c==127 || n+1>=cap) return false;
    out[n++]=static_cast<char>(c);
  }
  out[n]=0;
  return n>0;
}
bool parseForm(char* body,const char* token,TCTCredentials& out) {
  bool u=false,p=false,t=false;
  char* cursor=body;
  while(cursor && *cursor) {
    char* amp=strchr(cursor,'&');
    if(amp) *amp=0;
    char* eq=strchr(cursor,'=');
    if(!eq) return false;
    *eq++=0;
    if(!strcmp(cursor,"u")&&!u) { u=decode(eq,out.username,sizeof(out.username)); if(!u) return false; }
    else if(!strcmp(cursor,"p")&&!p) { p=decode(eq,out.password,sizeof(out.password)); if(!p) return false; }
    else if(!strcmp(cursor,"t")&&!t) { t=!strcmp(eq,token); if(!t) return false; }
    else return false;
    cursor=amp?amp+1:nullptr;
  }
  return u&&p&&t;
}
void headers(WiFiClient& c,const char* status,size_t length) {
  c.printf("HTTP/1.1 %s\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %u\r\n"
           "Cache-Control: no-store\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\n"
           "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'\r\n\r\n",
           status,static_cast<unsigned>(length));
}
void message(WiFiClient& c,const char* status,const char* text) {
  headers(c,status,strlen(text)); c.print(text);
}
bool handle(WiFiClient& c,const char* token,TCTCredentials& out) {
  uint32_t start=millis();
  char line[lineCap],body[bodyCap+1];
  if(!readLine(c,line,sizeof(line),start)) return false;
  bool get=!strcmp(line,"GET / HTTP/1.1")||!strcmp(line,"GET / HTTP/1.0");
  bool post=!strcmp(line,"POST /setup HTTP/1.1")||!strcmp(line,"POST /setup HTTP/1.0");
  int length=-1;
  bool host=false,content=false;
  for(unsigned i=0;i<24;++i) {
    if(!readLine(c,line,sizeof(line),start)) return false;
    if(!line[0]) {
      if(!host) return false;
      if(get) {
        headers(c,"200 OK",strlen(pageStart)+strlen(token)+strlen(pageEnd));
        c.print(pageStart);c.print(token);c.print(pageEnd);return false;
      }
      if(!post || !content || length<=0 || length>static_cast<int>(bodyCap)) {
        message(c,"400 Bad Request","Invalid request");return false;
      }
      for(int j=0;j<length;++j) {
        int b=nextByte(c,start);
        if(b<=0) { wipe(body,sizeof(body));return false; }
        body[j]=static_cast<char>(b);
      }
      body[length]=0;
      bool ok=parseForm(body,token,out);
      wipe(body,sizeof(body));
      if(ok) message(c,"200 OK","設定を受け付けました。");
      else { out.clear(); message(c,"400 Bad Request","入力が不正です。"); }
      return ok;
    }
    if(!strncasecmp(line,"Host:",5)) {
      if(host) return false;
      const char* p=line+5; while(*p==' ') ++p;
      host=!strcmp(p,"192.168.21.1")||!strcmp(p,"192.168.21.1:80");
      if(!host) return false;
    } else if(!strncasecmp(line,"Content-Length:",15)) {
      if(length!=-1) return false;
      const char* p=line+15; while(*p==' ') ++p;
      if(!*p) return false;
      unsigned v=0;
      while(*p) {
        if(*p<'0'||*p>'9') return false;
        v=v*10+(*p++-'0');
        if(v>bodyCap) return false;
      }
      length=static_cast<int>(v);
    } else if(!strncasecmp(line,"Content-Type:",13)) {
      const char* p=line+13; while(*p==' ') ++p;
      content=!strcmp(p,"application/x-www-form-urlencoded");
    } else if(!strncasecmp(line,"Transfer-Encoding:",18)) return false;
  }
  return false;
}
}

bool tctSetupAP(TCTCredentials& out,const char* apSSID,const char* apPassword,uint32_t timeoutMs) {
  if(TCTWiFi.running() || !apSSID || !apPassword || !*apSSID ||
      strnlen(apSSID,33)>32 || strnlen(apPassword,64)<16 ||
      strnlen(apPassword,64)>63 || timeoutMs==0 || timeoutMs>300000) return false;
  out.clear();
  WiFi.persistent(false);
  if(!WiFi.mode(WIFI_AP)) return false;
  IPAddress ip(192,168,21,1);
  if(!WiFi.softAPConfig(ip,ip,IPAddress(255,255,255,0)) ||
     !WiFi.softAP(apSSID,apPassword,1,0,1)) {
    WiFi.mode(WIFI_OFF);return false;
  }
  char token[33];
  uint8_t random[16]; esp_fill_random(random,sizeof(random));
  for(size_t i=0;i<sizeof(random);++i) snprintf(token+i*2,3,"%02x",random[i]);
  WiFiServer server(80);
  server.begin();
  uint32_t start=millis();
  bool ok=false;
  while(!elapsed(millis(),start,timeoutMs)) {
    WiFiClient c=server.accept();
    if(c) {
      c.setTimeout(1000);
      ok=handle(c,token,out);
      c.stop();
      if(ok) break;
    }
    delay(10);
  }
  server.end();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  wipe(token,sizeof(token)); wipe(random,sizeof(random));
  if(!ok) out.clear();
  return ok;
}

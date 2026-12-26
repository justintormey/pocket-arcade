// Phone controller: the board makes its own Wi-Fi network and talks to one phone at a time.
#pragma once
#include <WiFi.h>
#include <esp_http_server.h>
#include <esp_netif.h>

const char *AP_NAME = "PocketArcade";
const uint32_t PHONE_GONE_MS = 5000;

static const char PAGE[] = R"HTML(<!doctype html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1,user-scalable=no,viewport-fit=cover">
<title>Pocket Arcade</title><style>
*{box-sizing:border-box;-webkit-user-select:none;user-select:none;-webkit-touch-callout:none;-webkit-tap-highlight-color:transparent;touch-action:none}
html,body{margin:0;height:100%;overflow:hidden;color:#fff;background:#141433;font:800 18px ui-rounded,system-ui,sans-serif}
body{display:flex;flex-direction:column;padding:max(10px,env(safe-area-inset-top)) max(14px,env(safe-area-inset-right)) max(14px,env(safe-area-inset-bottom)) max(14px,env(safe-area-inset-left));gap:10px}
.row{display:flex;gap:10px;align-items:center;justify-content:space-between}
#m{flex:1;text-align:center;color:#ffd166}.off #m{color:#bbb}
b{display:flex;align-items:center;justify-content:center;background:#2b2b66;border:2px solid #6a6ab8;border-radius:14px;min-width:70px;min-height:48px;padding:0 10px}
b.d{background:#e0413a;border-color:#fff}
.v{flex:1;min-height:0;display:none;gap:14px;align-items:center;justify-content:space-around}
.menu #menu,.doom #doom,.pad #pad{display:flex}#menu{flex-direction:column;justify-content:center}#menu b{width:min(90%,420px);height:min(64px,17vh);font-size:24px}
.menu #games{visibility:hidden}
.st,.pd{width:min(46vw,60vh);max-width:300px;aspect-ratio:1}
.st{position:relative;border-radius:50%;background:#22224d;border:3px solid #6a6ab8}
#k{position:absolute;left:30%;top:30%;width:40%;height:40%;border-radius:50%;background:#e0413a}
.pd{display:grid;grid-template-columns:1fr 1fr 1fr;grid-template-rows:1fr 1fr 1fr;gap:4px}.pd b{min-width:0;font-size:28px}
.r{display:grid;grid-template-columns:1fr 1fr;gap:10px;width:min(44vw,60vh);max-width:300px}.r b{min-width:0;height:clamp(46px,13vh,70px)}
.r .f{height:clamp(80px,26vh,140px);font-size:30px;background:#b3271b}.r .w{grid-column:1/3}
@media(orientation:portrait){#doom,#pad{flex-direction:column-reverse}.st,.pd,.r{width:min(76vw,38vh)}}
</style></head><body class=off><div class=row><b id=games data-g=menu>GAMES</b><div id=m>Connecting...</div></div>
<div class=v id=menu><b data-g=doom>Doom</b><b data-g=bricks>Brickfall</b><b data-g=sleigh>Sleigh Run</b><b data-g=gb id=rom>No game loaded</b></div>
<div class=v id=doom><div class=st id=s><div id=k></div></div>
<div class=r><b class="f w" data-k=2>FIRE</b><b data-k=1>OPEN</b><b data-k=9>GUN</b><b data-k=4>&#9664; STEP</b><b data-k=8>STEP &#9654;</b><b data-k=256>MENU</b><b data-k=512>MAP</b></div></div>
<div class=v id=pad><div class=pd><i></i><b data-k=64>&#9650;</b><i></i><b data-k=32>&#9664;</b><i></i><b data-k=16>&#9654;</b><i></i><b data-k=128>&#9660;</b><i></i></div>
<div class=r><b class=f data-k=2>B</b><b class=f data-k=1>A</b><b data-k=4>SELECT</b><b data-k=8>START</b></div></div>
<script>
var w,last=0,B=document.body,$=function(i){return document.getElementById(i)},held={},stick=0,sent='',game='menu';
function out(s){if(w&&w.readyState==1){w.send(s);return 1}}
function send(f){var m=stick,gun=0;for(var i in held){m|=held[i];if(held[i]==9)gun=1}
if(game=='doom'&&(m&9)==9&&!gun)m&=~8;m=(game=='doom'?'m':'b')+m.toString(16);if((f||m!=sent)&&out(m))sent=m}
function show(s){if(s.game!=game){held={};stick=0;game=s.game}
B.className=game=='menu'?'menu':game=='doom'?'doom':'pad';$('rom').textContent=s.rom||'No game loaded';
$('m').textContent=s.err||(s.state=='load'?'Loading...':s.state=='ready'?'Press A to fly':game=='bricks'||game=='sleigh'?'Score '+s.score+'  Best '+s.best:game=='gb'?s.rom:game=='doom'?'Doom':'Pick a game')}
function go(){if(document.hidden||w&&w.readyState<2)return;w=new WebSocket('ws://'+location.host+'/ws');
w.onopen=function(){last=Date.now();out('?')};
w.onmessage=function(e){last=Date.now();show(JSON.parse(e.data))};
w.onclose=function(){B.className='off';$('m').textContent='Reconnecting...';setTimeout(go,700)}}
document.querySelectorAll('b').forEach(function(b){
b.addEventListener('pointerdown',function(e){e.preventDefault();b.classList.add('d');if(b.dataset.g){out('g'+b.dataset.g);return}
try{b.setPointerCapture(e.pointerId)}catch(x){}held[e.pointerId]=+b.dataset.k;send()});
['pointerup','pointercancel','pointerleave'].forEach(function(n){b.addEventListener(n,function(e){delete held[e.pointerId];b.classList.remove('d');send()})})});
var S=$('s'),K=$('k'),pid=null;
function mv(e){var r=S.getBoundingClientRect(),x=(e.clientX-r.left)/r.width*2-1,y=(e.clientY-r.top)/r.height*2-1,d=Math.hypot(x,y),m=0;
if(d>.25){if(y<-d*.38)m|=16;if(y>d*.38)m|=32;if(x<-d*.38)m|=64;if(x>d*.38)m|=128}
if(d>.8){x*=.8/d;y*=.8/d}K.style.transform='translate('+x*125+'%,'+y*125+'%)';stick=m;send()}
S.addEventListener('pointerdown',function(e){e.preventDefault();if(pid!==null)return;pid=e.pointerId;try{S.setPointerCapture(pid)}catch(x){}mv(e)});
S.addEventListener('pointermove',function(e){if(e.pointerId===pid)mv(e)});
['pointerup','pointercancel'].forEach(function(n){S.addEventListener(n,function(e){if(e.pointerId!==pid)return;pid=null;stick=0;K.style.transform='';send()})});
document.addEventListener('visibilitychange',function(){if(document.hidden){held={};stick=0;send();out('p');if(w)w.close()}else go()});
document.addEventListener('contextmenu',function(e){e.preventDefault()});
setInterval(function(){if(w&&w.readyState==1&&Date.now()-last>6000)w.close();send(1)},1000);go();
</script></body></html>)HTML";

// from doom.ino
bool command(const char *s);                          // does what the phone asked; false: no answer needed
void stateJson(char *to, int len, const char *err);   // err null: the board's own message
extern volatile bool loading;

httpd_handle_t web = nullptr;
esp_err_t webErr = -1;
httpd_req_t *volatile romReq = nullptr;               // an upload waiting for the main loop
const int JSON_MAX = 360;

// How far a phone got, for the INFO line: Wi-Fi, then an address, then a web connection.
volatile uint32_t joins = 0, leaves = 0, leaveWhy = 0, phoneIp = 0, webOpens = 0, wsOpens = 0;
void netEvent(arduino_event_id_t e, arduino_event_info_t i) {
  if (e == ARDUINO_EVENT_WIFI_AP_STACONNECTED) joins = joins + 1;
  else if (e == ARDUINO_EVENT_WIFI_AP_STADISCONNECTED) { leaves = leaves + 1; leaveWhy = i.wifi_ap_stadisconnected.reason; }
  else if (e == ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED) phoneIp = i.wifi_ap_staipassigned.ip.addr;
}

// ---------- Who has control: a WebSocket, or the USB cable ----------
const int BY_USB = -2, NOBODY = -1;
volatile int controller = NOBODY;
volatile uint32_t phoneSeen = 0;
bool phoneReady() {
  uint32_t seen = phoneSeen;                          // before millis(): the web task may move it past a time read earlier
  return controller != NOBODY && millis() - seen < PHONE_GONE_MS;
}

esp_err_t wsText(int fd, char *s) {
  httpd_ws_frame_t f = {};
  f.final = true; f.type = HTTPD_WS_TYPE_TEXT; f.payload = (uint8_t *)s; f.len = strlen(s);
  return httpd_ws_send_frame_async(web, fd, &f);
}

esp_err_t wsHandler(httpd_req_t *r) {
  int fd = httpd_req_to_sockfd(r);
  if (r->method == HTTP_GET) return ESP_OK;
  char buf[16] = {}, json[JSON_MAX];
  httpd_ws_frame_t f = {};
  f.payload = (uint8_t *)buf;
  esp_err_t e = httpd_ws_recv_frame(r, &f, sizeof buf - 1);
  if (e != ESP_OK) return e;
  if (f.type != HTTPD_WS_TYPE_TEXT) return ESP_OK;
  bool fresh = !r->sess_ctx;                          // the first message on a new connection: the newest phone wins
  if (fresh) wsOpens = wsOpens + 1;                   // counted here: the server doesn't call us for the handshake
  r->sess_ctx = (void *)PAGE; r->free_ctx = [](void *) {};
  if (!fresh && fd != controller && phoneReady()) {
    if (buf[0] == 't') return ESP_OK;
    stateJson(json, sizeof json, "Another phone is playing.");
    return wsText(fd, json);
  }
  controller = fd; phoneSeen = millis();
  if (!command(buf)) return ESP_OK;
  stateJson(json, sizeof json, nullptr);
  return wsText(fd, json);
}

void pushWork(void *) {                               // runs in the web server's task
  int fd = controller;
  char json[JSON_MAX];
  if (fd < 0 || httpd_ws_get_fd_info(web, fd) != HTTPD_WS_CLIENT_WEBSOCKET) return;
  stateJson(json, sizeof json, nullptr);
  wsText(fd, json);
}

void phonePush() {                                    // the state changed: tell whoever plays
  if (controller >= 0) httpd_queue_work(web, pushWork, nullptr);
  else if (controller == BY_USB) {
    char json[JSON_MAX];
    stateJson(json, sizeof json, nullptr);
    SerialLock l;
    Serial.printf("<%s\n", json);
  }
}

// ---------- Pages ----------
esp_err_t pageHandler(httpd_req_t *r) {
  httpd_resp_set_type(r, "text/html");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  httpd_resp_set_hdr(r, "Connection", "close");
  return httpd_resp_send(r, PAGE, HTTPD_RESP_USE_STRLEN);
}

void uploadJson(char *to, int len, bool ok, const char *s) {
  snprintf(to, len, ok ? "{\"ok\":true,\"rom\":\"%s\"}" : "{\"ok\":false,\"err\":\"%s\"}", s);
}

void romReply(httpd_req_t *r, const char *status, const char *s) {
  char json[160];
  uploadJson(json, sizeof json, status[0] == '2', s);
  httpd_resp_set_status(r, status);
  httpd_resp_set_type(r, "application/json");
  httpd_resp_set_hdr(r, "Connection", "close");
  httpd_resp_send(r, json, HTTPD_RESP_USE_STRLEN);
}

void romDrain(httpd_req_t *r) {                       // let the phone finish talking, or it never sees the answer
  char junk[256];
  for (uint32_t t = millis(); millis() - t < 2000 && httpd_req_recv(r, junk, sizeof junk) > 0;) {}
}

esp_err_t romHandler(httpd_req_t *r) {                // the main loop does the work, so /ws keeps answering
  httpd_req_t *copy;
  if (romReq || loading) { romReply(r, "409 Conflict", "Another game is loading."); romDrain(r); return ESP_FAIL; }
  esp_err_t e = httpd_req_async_handler_begin(r, &copy);
  if (e == ESP_OK) romReq = copy;
  return e;
}

void unescape(char *s) {                              // %20 and friends
  char *to = s;
  for (; *s; s++) {
    if (*s == '%' && isxdigit(s[1]) && isxdigit(s[2])) { char h[] = {s[1], s[2], 0}; *to++ = strtoul(h, nullptr, 16); s += 2; }
    else *to++ = *s == '+' ? ' ' : *s;
  }
  *to = 0;
}

void phoneBegin() {
  Network.onEvent(netEvent);
  WiFi.persistent(false);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_NAME);                               // it must offer a router (the default): without one iOS joins, then calls the network down
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.max_open_sockets = 5; c.lru_purge_enable = true;
  c.open_fn = [](httpd_handle_t, int) { webOpens = webOpens + 1; return ESP_OK; };
  c.send_wait_timeout = 1; c.recv_wait_timeout = 2;
  webErr = httpd_start(&web, &c);
  if (webErr != ESP_OK) return;
  httpd_uri_t ws = {}; ws.uri = "/ws"; ws.method = HTTP_GET; ws.handler = wsHandler; ws.is_websocket = true;
  httpd_uri_t up = {}; up.uri = "/rom"; up.method = HTTP_POST; up.handler = romHandler;
  httpd_uri_t pg = {}; pg.uri = "/"; pg.method = HTTP_GET; pg.handler = pageHandler;
  httpd_register_uri_handler(web, &ws);
  httpd_register_uri_handler(web, &up);
  httpd_register_uri_handler(web, &pg);
}

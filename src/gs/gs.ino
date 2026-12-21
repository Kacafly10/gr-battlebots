// gr-bot vehicle: ESP32-S2 WiFi access point + web server, ESC outputs via ESP32Servo.
#include <WiFi.h>
#include <WebServer.h>
#include <ESP32Servo.h>

// ---------- config ----------
#define REVERSIBLE 0                      // 0 = one-way ESC (1000 us stopped), 1 = reversible (1500 us neutral)
static const char *AP_SSID = "gr-bot";
static const char *AP_PASS = "grbot1234"; // at least 8 characters
static const int pinL = 1, pinR = 2, pinS = 3;
static const int PWM_FREQ = 50;
static const int MAX_PCT = 30;            // cap on motor output, % of range. Raise only after testing.
static const int YAW_GAIN = 50;           // steering mix, %
static const uint32_t FAILSAFE_MS = 400;  // no command for this long -> motors stop

WebServer server(80);
Servo escL, escR, srvS;
bool armed = false, haveCmd = false;
int cmdT = 0, cmdY = 0, cmdS = 0;         // throttle, steer, servo: -100..100
uint32_t lastCmd = 0;
int usL = -1, usR = -1, usS = -1;         // last written pulses

const char PAGE[] PROGMEM = R"rawliteral(
<!doctype html><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1">
<title>gr-bot</title>
<style>body{font:16px sans-serif;margin:20px}b{font-family:monospace}#st{padding:8px 14px;border-radius:6px;display:inline-block;font-weight:bold}</style>
<h2>gr-bot control</h2>
<div id=st>DISARMED</div>
<p>Throttle <b id=dt>0</b> &nbsp; Steer <b id=dy>0</b> &nbsp; Servo <b id=ds>0</b></p>
<p id=info>-</p>
<p><b>X</b> arm/disarm &middot; <b>W/S</b> throttle +/-5 &middot; <b>Space</b> stop + disarm &middot; <b>A/D</b> steer (hold) &middot; <b>Q/E</b> servo (hold)<br>
Leaving this tab also disarms. Gamepad (only if this page is opened from a saved file): left stick up/down = throttle, right stick = steer / servo, Options = arm, Cross = stop.</p>
<script>
const BOT = location.protocol==='file:' ? 'http://192.168.4.1' : '';
let armed=false, thr=0, yaw=0, srv=0, busy=false;
const keys={}, prev={};
const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
function edge(b,name,fn){ const p=!!(b&&b.pressed); if(p&&!prev[name]) fn(); prev[name]=p; }
addEventListener('keydown',e=>{
  if(e.repeat) return;
  const k=e.key.toLowerCase(); keys[k]=true;
  if(k==='x') armed=!armed;
  else if(k===' '){ armed=false; thr=0; e.preventDefault(); }
  else if(k==='w') thr=clamp(thr+5,-100,100);
  else if(k==='s') thr=clamp(thr-5,-100,100);
});
addEventListener('keyup',e=>{ keys[e.key.toLowerCase()]=false; });
addEventListener('blur',()=>{ armed=false; thr=0; });
function readInputs(){
  yaw=(keys['d']?100:0)-(keys['a']?100:0);
  srv=(keys['e']?100:0)-(keys['q']?100:0);
  const gp=(navigator.getGamepads?[...navigator.getGamepads()]:[]).find(g=>g);
  if(gp){
    const dz=v=>Math.abs(v)<0.12?0:v;
    thr=Math.round(-dz(gp.axes[1])*100);
    yaw=Math.round(dz(gp.axes[2])*100);
    srv=Math.round(-dz(gp.axes[3])*100);
    edge(gp.buttons[9],'opt',()=>{armed=!armed;});
    edge(gp.buttons[0],'cross',()=>{armed=false;});
  }
}
function render(){
  dt.textContent=thr; dy.textContent=yaw; ds.textContent=srv;
  st.textContent=armed?'ARMED':'DISARMED';
  st.style.background=armed?'#f99':'#9f9';
}
function send(){
  if(busy) return; busy=true;
  fetch(BOT+`/c?a=${armed?1:0}&t=${thr}&y=${yaw}&s=${srv}`,{cache:'no-store',signal:AbortSignal.timeout(300)})
    .then(r=>r.text()).then(x=>{info.textContent=x;})
    .catch(()=>{info.textContent='NO LINK';})
    .finally(()=>{busy=false;});
}
setInterval(()=>{ readInputs(); render(); send(); },50);
</script>
)rawliteral";

static void updateOutputs() {
  bool link = haveCmd && (millis() - lastCmd < FAILSAFE_MS);
  bool live = armed && link;

  int l = 0, r = 0;
  if (live) {
    l = cmdT + cmdY * YAW_GAIN / 100;
    r = cmdT - cmdY * YAW_GAIN / 100;
    int lo = REVERSIBLE ? -MAX_PCT : 0;
    l = constrain(l, lo, MAX_PCT);
    r = constrain(r, lo, MAX_PCT);
  }
  int nl = REVERSIBLE ? 1500 + l * 5 : 1000 + l * 10;
  int nr = REVERSIBLE ? 1500 + r * 5 : 1000 + r * 10;
  int ns = live ? 1500 + cmdS * 5 : 1500;

  if (nl != usL) { usL = nl; escL.writeMicroseconds(nl); }
  if (nr != usR) { usR = nr; escR.writeMicroseconds(nr); }
  if (ns != usS) { usS = ns; srvS.writeMicroseconds(ns); }
}

void handleCtl() {
  armed = server.arg("a") == "1";
  cmdT = constrain(server.arg("t").toInt(), -100, 100);
  cmdY = constrain(server.arg("y").toInt(), -100, 100);
  cmdS = constrain(server.arg("s").toInt(), -100, 100);
  lastCmd = millis();
  haveCmd = true;
  updateOutputs();
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/plain",
              String("L ") + usL + " us   R " + usR + " us   S " + usS + " us   " +
              (armed ? "ARMED" : "disarmed"));
}

void setup() {
  ESP32PWM::allocateTimer(0);
  ESP32PWM::allocateTimer(1);
  ESP32PWM::allocateTimer(2);
  ESP32PWM::allocateTimer(3);
  escL.setPeriodHertz(PWM_FREQ);
  escR.setPeriodHertz(PWM_FREQ);
  srvS.setPeriodHertz(PWM_FREQ);
  escL.attach(pinL, 1000, 2000);
  escR.attach(pinR, 1000, 2000);
  srvS.attach(pinS, 1000, 2000);
  updateOutputs();                         // send the stopped pulse right away so the ESCs can arm

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS, 1, 0, 2);  // channel 1, visible, max 2 clients
  WiFi.setSleep(false);

  server.on("/", HTTP_GET, []() { server.send_P(200, "text/html", PAGE); });
  server.on("/c", HTTP_GET, handleCtl);
  server.begin();
}

void loop() {
  server.handleClient();
  updateOutputs();                         // also applies the failsafe timeout
  delay(1);
}
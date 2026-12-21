// gr-bot vehicle: ESP32-S2 WiFi access point + web server, ESCs via ESP32Servo.
// Outputs: L drive (GPIO1), R drive (GPIO2), W weapon spinner (GPIO3).
#include <WiFi.h>
#include <WebServer.h>
#include <ESP32Servo.h>

// ---------- config ----------
#define REVERSIBLE 1                      // drive ESCs: 0 = one-way (1000 us stopped), 1 = reversible (1500 us neutral)
#define SPIN_REVERSIBLE 1                 // spinner ESC: 0 = one-way (1000 us stopped), 1 = bidirectional (1500 us neutral, forward only here)
static const char *AP_SSID = "gr-bot";
static const char *AP_PASS = "grbot1234"; // at least 8 characters
static const int pinL = 1, pinR = 2, pinW = 3;
static const int PWM_FREQ = 50;
static const int MAX_PCT = 95;            // cap on drive output, % of ESC range
static const int YAW_GAIN = 50;           // steering mix, %
static const int SPIN_MAX_PCT = 95;       // spinner output at page level 100, % of ESC range. Raise only after testing.
static const float SPIN_RAMP_PCT_PER_S = 60.0f;   // spinner spin-up rate, % of range per second (stopping is instant)
static const uint32_t FAILSAFE_MS = 400;  // no command for this long -> everything stops

WebServer server(80);
Servo escL, escR, wpn;
bool armed = false, haveCmd = false;
int cmdT = 0, cmdY = 0, cmdP = 0;         // throttle, steer: -100..100; spinner level: 0..100
uint32_t lastCmd = 0, lastRamp = 0;
float spinF = 0;                          // current spinner output, % of ESC range (ramped)
int usL = -1, usR = -1, usW = -1;         // last written pulses

const char PAGE[] PROGMEM = R"rawliteral(
<!doctype html><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1">
<title>gr-bot</title>
<style>body{font:16px sans-serif;margin:20px}b{font-family:monospace}.badge{padding:8px 14px;border-radius:6px;display:inline-block;font-weight:bold;margin-right:8px}</style>
<h2>gr-bot control</h2>
<div class=badge id=st>DISARMED</div><div class=badge id=sp>SPINNER OFF</div>
<p>Throttle <b id=dt>0</b> &nbsp; Steer <b id=dy>0</b> &nbsp; Spinner level <b id=dl>50</b>%</p>
<p id=info>-</p>
<p><b>X</b> arm/disarm &middot; <b>W/S</b> throttle +/-5 &middot; <b>Space</b> stop everything + disarm &middot; <b>A/D</b> steer (hold)<br>
<b>F</b> spinner on/off (only while armed) &middot; <b>Z/C</b> spinner level -/+10<br>
Leaving this tab disarms and stops the spinner. Gamepad (only if this page is opened from a saved file): left stick = throttle, right stick X = steer, R1 = spinner toggle, D-pad up/down = spinner level, Options = arm, Cross = stop everything.</p>
<script>
const BOT = location.protocol==='file:' ? 'http://192.168.4.1' : '';
let armed=false, thr=0, yaw=0, spinOn=false, spinLvl=50, busy=false;
const keys={}, prev={};
const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
function edge(b,name,fn){ const p=!!(b&&b.pressed); if(p&&!prev[name]) fn(); prev[name]=p; }
function setArmed(a){ armed=a; if(!armed){ spinOn=false; thr=0; } }
addEventListener('keydown',e=>{
  if(e.repeat) return;
  const k=e.key.toLowerCase(); keys[k]=true;
  if(k==='x') setArmed(!armed);
  else if(k===' '){ setArmed(false); e.preventDefault(); }
  else if(k==='w') thr=clamp(thr+5,-100,100);
  else if(k==='s') thr=clamp(thr-5,-100,100);
  else if(k==='f'){ if(armed) spinOn=!spinOn; }
  else if(k==='z') spinLvl=clamp(spinLvl-10,0,100);
  else if(k==='c') spinLvl=clamp(spinLvl+10,0,100);
});
addEventListener('keyup',e=>{ keys[e.key.toLowerCase()]=false; });
addEventListener('blur',()=>setArmed(false));
function readInputs(){
  yaw=(keys['d']?100:0)-(keys['a']?100:0);
  const gp=(navigator.getGamepads?[...navigator.getGamepads()]:[]).find(g=>g);
  if(gp){
    const dz=v=>Math.abs(v)<0.12?0:v;
    thr=Math.round(-dz(gp.axes[1])*100);
    yaw=Math.round(dz(gp.axes[2])*100);
    edge(gp.buttons[9],'opt',()=>setArmed(!armed));
    edge(gp.buttons[0],'cross',()=>setArmed(false));
    edge(gp.buttons[5],'r1',()=>{ if(armed) spinOn=!spinOn; });
    edge(gp.buttons[12],'up',()=>{ spinLvl=clamp(spinLvl+10,0,100); });
    edge(gp.buttons[13],'down',()=>{ spinLvl=clamp(spinLvl-10,0,100); });
  }
}
function render(){
  dt.textContent=thr; dy.textContent=yaw; dl.textContent=spinLvl;
  st.textContent=armed?'ARMED':'DISARMED';
  st.style.background=armed?'#f99':'#9f9';
  const on=armed&&spinOn;
  sp.textContent=on?'SPINNER ON':'SPINNER OFF';
  sp.style.background=on?'#f66':'#ddd';
}
function send(){
  if(busy) return; busy=true;
  const p=(armed&&spinOn)?spinLvl:0;
  fetch(BOT+`/c?a=${armed?1:0}&t=${thr}&y=${yaw}&p=${p}`,{cache:'no-store',signal:AbortSignal.timeout(300)})
    .then(r=>r.text()).then(x=>{info.textContent=x;})
    .catch(()=>{info.textContent='NO LINK';})
    .finally(()=>{busy=false;});
}
setInterval(()=>{ readInputs(); render(); send(); },50);
</script>
)rawliteral";

static void updateOutputs() {
  uint32_t now = millis();
  float dt = (now - lastRamp) / 1000.0f;
  lastRamp = now;

  bool link = haveCmd && (now - lastCmd < FAILSAFE_MS);
  bool live = armed && link;

  // drive
  int l = 0, r = 0;
  if (live) {
    l = cmdT + cmdY * YAW_GAIN / 100;
    r = cmdT - cmdY * YAW_GAIN / 100;
    int lo = REVERSIBLE ? -MAX_PCT : 0;
    l = constrain(l, lo, MAX_PCT);
    r = constrain(r, lo, MAX_PCT);
  }
  int nl = REVERSIBLE ? 1500 + l * 5 : 1000 + l * 10;
  int nr = REVERSIBLE ? 1500 - r * 5 : 1000 + r * 10;

  // spinner: stops instantly when not live, spins up gradually
  float target = live ? (float)(cmdP * SPIN_MAX_PCT / 100) : 0.0f;
  if (target <= spinF) spinF = target;
  else spinF = min(spinF + SPIN_RAMP_PCT_PER_S * dt, target);
  int nw = SPIN_REVERSIBLE ? 1500 + (int)(spinF * 5) : 1000 + (int)(spinF * 10);

  if (nl != usL) { usL = nl; escL.writeMicroseconds(nl); }
  if (nr != usR) { usR = nr; escR.writeMicroseconds(nr); }
  if (nw != usW) { usW = nw; wpn.writeMicroseconds(nw); }
}

void handleCtl() {
  armed = server.arg("a") == "1";
  cmdT = constrain(server.arg("t").toInt(), -100, 100);
  cmdY = constrain(server.arg("y").toInt(), -100, 100);
  cmdP = constrain(server.arg("p").toInt(), 0, 100);
  lastCmd = millis();
  haveCmd = true;
  updateOutputs();
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/plain",
              String("L ") + usL + " us   R " + usR + " us   W " + usW + " us (" + (int)spinF + "%)   " +
              (armed ? "ARMED" : "disarmed"));
}

void setup() {
  ESP32PWM::allocateTimer(0);
  ESP32PWM::allocateTimer(1);
  ESP32PWM::allocateTimer(2);
  ESP32PWM::allocateTimer(3);
  escL.setPeriodHertz(PWM_FREQ);
  escR.setPeriodHertz(PWM_FREQ);
  wpn.setPeriodHertz(PWM_FREQ);
  escL.attach(pinL, 1000, 2000);
  escR.attach(pinR, 1000, 2000);
  wpn.attach(pinW, 1000, 2000);
  lastRamp = millis();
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
  updateOutputs();                         // also applies the failsafe timeout and the spinner ramp
  delay(1);
}
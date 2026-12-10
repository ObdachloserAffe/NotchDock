#pragma once
#include <string_view>

namespace controller_web {
inline constexpr std::string_view manifest = R"JSON({"name":"NotchDock Controller","short_name":"Controller","start_url":"./","scope":"./","display":"standalone","background_color":"#101218","theme_color":"#101218","icons":[{"src":"controller-icon","sizes":"any","type":"image/svg+xml"}]})JSON";
inline constexpr std::string_view icon = R"SVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 192 192"><rect width="192" height="192" rx="32" fill="#101218"/><path d="M56 133V55l80 78V55" fill="none" stroke="#92bbff" stroke-width="14" stroke-linecap="round" stroke-linejoin="round"/></svg>)SVG";
inline constexpr std::string_view pageStart = R"HTML(<!doctype html><html lang="de"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="theme-color" content="#101218">
<link rel="manifest" href="manifest.webmanifest"><link rel="apple-touch-icon" href="controller-icon">
<title>NotchDock Controller</title><style>
*{box-sizing:border-box}html,body{overflow:hidden;overscroll-behavior:none}
body{margin:0;background:#101218;color:#edf2ff;font:14px system-ui;display:flex;flex-direction:column;gap:6px;height:100vh;height:100dvh;padding:max(6px,env(safe-area-inset-top)) max(6px,env(safe-area-inset-right)) max(6px,env(safe-area-inset-bottom)) max(6px,env(safe-area-inset-left))}
header{position:relative;display:flex;align-items:center;justify-content:space-between;gap:4px;flex-wrap:wrap;padding:3px;background:#171c28;border-radius:15px}
nav,.status,.presets{display:flex;align-items:center;gap:3px}
button,summary{background:#242b3a;color:inherit;border:1px solid #3c465c;border-radius:20px;padding:0 10px;min-height:38px;line-height:36px;font:inherit;white-space:nowrap;cursor:pointer}
summary{display:grid;place-items:center;min-width:42px}
button[aria-pressed=true]{background:#92bbff;color:#101218;border-color:transparent}
output{color:#bbcae6;font-size:12px;padding:0 4px}
.settings{position:absolute;z-index:1;top:calc(100% + 6px);right:0;width:min(224px,100%);padding:10px;background:#242b3a;border:1px solid #53617c;border-radius:14px}
.settings label{display:flex;align-items:center;justify-content:space-between}.settings input{width:100%;margin:8px 0;accent-color:#92bbff}
canvas{display:block;touch-action:none;user-select:none;-webkit-user-select:none;flex:1;min-height:0;width:100%;border:1px solid #31394b;border-radius:14px;background:#171c28}
</style></head><body><header>
<nav aria-label="Eingabemodus"><button id="pad" aria-pressed="true">Trackpad</button><button id="draw" aria-pressed="false">Zeichnen</button><button id="right" aria-label="Rechtsklick">Rechts</button><button id="clear" hidden>Leeren</button></nav>
<div class="status"><output id="connection" aria-live="polite">Verbinde …</output><button id="connect" hidden>Verbinden</button><button id="disconnect" hidden>Trennen</button>
<details id="settings"><summary aria-label="Trackpad-Empfindlichkeit">DPI</summary><div class="settings">
<label for="gain">Empfindlichkeit <output id="gain-value" for="gain"></output></label>
<input id="gain" type="range" min="0.5" max="3" step="0.05" value="1">
<div class="presets"><button data-gain="0.75">Fein</button><button data-gain="1">Normal</button><button data-gain="1.75">Schnell</button></div>
</div></details></div></header>
<canvas aria-label="Trackpad- und Zeichenfläche"></canvas>)HTML";
inline constexpr std::string_view script = R"JS(
const canvas=document.querySelector('canvas'), ctx=canvas.getContext('2d');
const by=id=>document.getElementById(id);
const output=by('connection');
let socket, ready=false, drawing=false, stroke=null, pending=null, frame=0, frameTime=0;
const trackpad = new Trackpad((type,x,y)=>send(type+' '+x+' '+y));
const gainKey='notchdock.trackpad.gain';
let gain=1;
function setGain(value,persist){
 gain=sensitivity(value);
 by('gain').value=gain;
 by('gain-value').value=Math.round(gain*100)+' %';
 if(persist)try{localStorage.setItem(gainKey,String(gain));}catch{}
}
try{setGain(Number.parseFloat(localStorage.getItem(gainKey)),false);}catch{setGain(1,false);}
by('gain').oninput=e=>setGain(e.target.valueAsNumber,true);
for(const button of document.querySelectorAll('[data-gain]'))
 button.onclick=()=>setGain(Number(button.dataset.gain),true);
const numeric=v=>Number.isFinite(v)?v:0;
function send(message){if(ready && socket.readyState===1) socket.send(message);}
function flush(){if(pending){send(pending);pending=null;}}
function schedule(){
 if(!frame)frame=requestAnimationFrame(now=>{
  frame=0;
  if(now-frameTime<8){schedule();return;}
  frameTime=now;
  if(drawing)flush();
  else trackpad.flush();
  if(!drawing&&trackpad.delta.some(value=>Math.abs(value)>=1))schedule();
 });
}
function connect(){
 if(socket&&(socket.readyState===0||socket.readyState===1))return;
 ready=false; output.value='Verbinde …';by('connect').hidden=true;
 const url=new URL('controller-socket',location.href);url.protocol='wss:';
 const current=socket=new WebSocket(url);
 let authenticated=false;
 const client=/iPad/.test(navigator.userAgent)||(/Mac/.test(navigator.platform)&&navigator.maxTouchPoints>1)
  ?'ipad':/iPhone/.test(navigator.userAgent)?'iphone':'browser';
 current.onopen=()=>current.send('hello '+client);
 current.onmessage=e=>{
  if(current!==socket)return;
  if(e.data==='hello')current.send('auth');
  if(e.data==='auth ok'){
   authenticated=ready=true;output.value='Verbunden';
   by('connect').hidden=true;by('disconnect').hidden=false;
  }
 };
 current.onclose=current.onerror=()=>{
  if(current!==socket)return;
  ready=false;pending=null;stroke=null;trackpad.reset();by('disconnect').hidden=true;
  by('connect').hidden=authenticated||current.readyState!==WebSocket.CLOSED;
  output.value=authenticated?'Getrennt':'Nicht verbunden';
 };
}
function resize(){
 const box=canvas.getBoundingClientRect();
 const width=Math.max(1,Math.round(box.width*devicePixelRatio));
 const height=Math.max(1,Math.round(box.height*devicePixelRatio));
 if(canvas.width!==width||canvas.height!==height){canvas.width=width;canvas.height=height;}
}
new ResizeObserver(resize).observe(canvas); resize();
function point(e){
 const rect=canvas.getBoundingClientRect();
 return [limit((e.clientX-rect.left)/rect.width,0,1),limit((e.clientY-rect.top)/rect.height,0,1)];
}
function pointer(e,phase){
 const [x,y]=point(e), pressure=limit(numeric(e.pressure),0,1);
 const type=['pen','touch','mouse'].includes(e.pointerType)?e.pointerType:'mouse';
 return ['pointer',phase,type,x.toFixed(5),y.toFixed(5),pressure.toFixed(3),
  limit(numeric(e.tiltX),-90,90).toFixed(1),limit(numeric(e.tiltY),-90,90).toFixed(1)].join(' ');
}
canvas.onpointerdown=e=>{
 if(by('settings').open){by('settings').open=false;return;}
 if(!ready||e.button!==0)return;
 if(drawing){
  if(stroke)return;
  stroke={id:e.pointerId,last:point(e)};
  send(pointer(e,'down'));
 }else if(!trackpad.down(e.pointerId,e.pointerType,e.clientX,e.clientY,e.timeStamp))return;
 canvas.setPointerCapture(e.pointerId);
};
canvas.onpointermove=e=>{
 if(drawing){
  if(stroke?.id!==e.pointerId)return;
  const next=point(e), last=stroke.last;
  ctx.strokeStyle='#92bbff';ctx.lineCap='round';ctx.lineWidth=(1+5*numeric(e.pressure))*devicePixelRatio;
  ctx.beginPath();ctx.moveTo(last[0]*canvas.width,last[1]*canvas.height);
  ctx.lineTo(next[0]*canvas.width,next[1]*canvas.height);ctx.stroke();stroke.last=next;
  pending=pointer(e,'move');
 }else{
  if(!trackpad.contacts.has(e.pointerId))return;
  trackpad.move(e.pointerId,e.clientX,e.clientY,gain);
 }
 schedule();
};
function end(e,cancel){
 if(drawing){
  if(stroke?.id!==e.pointerId)return;
  flush();send(pointer(e,cancel?'cancel':'up'));stroke=null;
 }else if(trackpad.end(e.pointerId,cancel,e.timeStamp)){
  send('button left down');send('button left up');
 }
}
canvas.onpointerup=e=>end(e,false);
canvas.onpointercancel=canvas.onlostpointercapture=e=>end(e,true);
canvas.oncontextmenu=e=>e.preventDefault();
canvas.addEventListener('wheel',e=>{
 e.preventDefault(); const factor=e.deltaMode?120:3;
 send('scroll '+limit(e.deltaX*factor,-120,120)+' '+limit(-e.deltaY*factor,-120,120));
},{passive:false});
function mode(draw){
 if(draw===drawing)return;
 if(stroke){flush();send('button left up');stroke=null;}
 trackpad.reset();
 drawing=draw;by('draw').setAttribute('aria-pressed',draw);by('pad').setAttribute('aria-pressed',!draw);
 by('clear').hidden=!draw;
}
by('draw').onclick=()=>mode(true);by('pad').onclick=()=>mode(false);
by('right').onclick=()=>{send('button right down');send('button right up');};
by('clear').onclick=()=>ctx.clearRect(0,0,canvas.width,canvas.height);by('connect').onclick=connect;
by('disconnect').onclick=()=>socket?.close(1000);
document.addEventListener('visibilitychange',()=>{
 if(!document.hidden)return;
 pending=null;
 if(stroke)send('button left up');
 stroke=null;
 trackpad.reset();
});
connect();
)JS";
}

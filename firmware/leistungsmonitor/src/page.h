#pragma once
#include <Arduino.h>
static const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Leistungsmonitor</title><style>
:root{color-scheme:dark;font:16px/1.5 system-ui,sans-serif;background:#0d0d0d;color:#fff}
body{max-width:560px;margin:0 auto;padding:24px 16px}h1{font-size:1.6rem;margin:0 0 20px}h2{font-size:1.1rem;margin:0 0 12px}
section{background:#1a1a19;border-radius:14px;padding:18px;margin-bottom:16px}
dl{display:grid;grid-template-columns:110px 1fr;gap:6px;margin:0}dt{color:#a8a7a0}dd{margin:0;overflow-wrap:anywhere}
input:not([type=range]){width:100%;box-sizing:border-box;padding:10px;margin:4px 0 12px;border-radius:8px;border:1px solid #444;background:#0d0d0d;color:#fff;font:inherit}
input[type=range],progress{width:100%}button{font:inherit;padding:10px 16px;border:0;border-radius:8px;background:#2a78d6;color:#fff;cursor:pointer}
button:disabled{opacity:.5}button.x{background:#383835;padding:6px 12px}li{display:flex;justify-content:space-between;align-items:center;gap:12px;margin-bottom:8px;overflow-wrap:anywhere}
ul{list-style:none;padding:0;margin:0 0 16px}#m{min-height:1.5em;color:#fab219}p{color:#a8a7a0;margin:0 0 12px}</style></head><body>
<h1>Leistungsmonitor</h1><div id="m" role="status"></div>
<section><h2>Status</h2><dl><dt>PC</dt><dd id="pc"></dd><dt>WLAN</dt><dd id="ssid"></dd><dt>Adresse</dt><dd id="ip"></dd><dt>Firmware</dt><dd id="fw"></dd></dl></section>
<section><h2><label for="b">Helligkeit</label></h2><input id="b" type="range" min="20" max="255"></section>
<section><h2>Gespeicherte WLANs</h2><ul id="n"></ul>
<form id="w"><label>Name<input name="ssid" maxlength="32" required></label><label>Passwort<input name="pass" type="password" maxlength="63" autocomplete="off"></label><button>WLAN hinzufügen</button></form></section>
<section><h2>Firmware-Update</h2><p>Wähle die Datei leistungsmonitor-update.bin aus.</p>
<form id="u"><input id="f" type="file" accept=".bin" aria-label="Firmware-Datei" required><button id="ub">Update starten</button></form><progress id="p" max="100" value="0" hidden></progress></section>
<script>
const $=i=>document.getElementById(i),msg=t=>$('m').textContent=t;
function show(d){$('pc').textContent=d.pc||'nicht verbunden';$('ssid').textContent=d.ssid+' ('+d.rssi+' dBm)';$('ip').textContent=d.ip;
$('fw').textContent=d.fw+' (Board V'+d.board+')';if(document.activeElement!==$('b'))$('b').value=d.brightness;
$('n').replaceChildren(...d.networks.map(s=>{const l=document.createElement('li'),t=document.createElement('span'),b=document.createElement('button');
t.textContent=s;b.textContent='Löschen';b.className='x';b.onclick=()=>post('/api/wifi/delete',{ssid:s});l.append(t,b);return l}))}
async function post(u,o){try{const r=await fetch(u,{method:'POST',headers:{'X-LM':'1'},body:new URLSearchParams(o)});
if(!r.ok)throw Error(await r.text());show(await r.json());msg('Gespeichert');return true}catch(e){msg(e.message);return false}}
let busy=false;const load=()=>busy||fetch('/api/info').then(r=>r.json()).then(show).catch(()=>msg('Display nicht erreichbar'));
$('b').onchange=e=>post('/api/brightness',{value:e.target.value});
$('w').onsubmit=async e=>{e.preventDefault();if(await post('/api/wifi',new FormData(e.target)))e.target.reset()};
$('u').onsubmit=e=>{e.preventDefault();const f=$('f').files[0];if(!f)return;const x=new XMLHttpRequest(),d=new FormData();d.append('f',f);
busy=true;$('ub').disabled=true;$('p').hidden=false;msg('Update wird übertragen …');
x.upload.onprogress=v=>$('p').value=v.loaded/v.total*100;
const end=t=>{msg(t);busy=false;$('ub').disabled=false};
x.onload=()=>{if(x.status==200){msg('Update fertig. Das Display startet neu …');setTimeout(()=>location.reload(),12000)}else end(x.responseText)};
x.onerror=()=>end('Übertragung fehlgeschlagen');x.open('POST','/update');x.setRequestHeader('X-LM','1');x.setRequestHeader('X-Size',f.size);x.send(d)};
load();setInterval(load,5000);
</script></body></html>)HTML";

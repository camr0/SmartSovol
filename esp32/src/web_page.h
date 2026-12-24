#pragma once

#include <pgmspace.h>

static const char kPage[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SmartSovol</title>
<style>
body{font-family:system-ui,sans-serif;max-width:26rem;margin:1rem auto;padding:0 1rem}
h1{font-size:1.3rem}
table{width:100%;border-collapse:collapse}
td{padding:.2rem 0;border-bottom:1px solid #8884}
td+td{text-align:right}
fieldset{margin:1rem 0}
label{display:flex;justify-content:space-between;margin:.3rem 0}
input,select{width:11rem;box-sizing:border-box}
button{padding:.4rem 1rem;margin:.3rem .3rem 0 0}
#msg{min-height:1.2em;font-weight:bold}
@media(prefers-color-scheme:dark){body{background:#111;color:#ddd}}
</style></head><body>
<h1>SmartSovol dryer</h1>
<table id="status"></table>
<p id="msg"></p>
<fieldset><legend>Drying</legend>
<label>Temperature, &deg;C <select id="temp_c"></select></label>
<label>Time, hours <select id="hours"></select></label>
<label>Fan, % <select id="fan_pct"></select></label>
<button id="start">Start</button><button id="stop">Stop</button>
<button data-set="temp_c">Set temp</button><button data-set="fan_pct">Set fan</button>
</fieldset>
<details><summary>Settings</summary>
<form id="settings">
<p>The start profile is also used by Moonraker and MQTT.</p>
<label>Start temp, &deg;C <select name="temp_c"></select></label>
<label>Start time, hours <select name="minutes"></select></label>
<label>Start fan, % <select name="fan_pct"></select></label>
<label>Hostname <input name="hostname" maxlength="32"></label>
<p>Changing the broker or port clears the stored MQTT login: enter the password again.</p>
<label>MQTT broker <input name="mqtt_host" placeholder="empty = off"></label>
<label>MQTT port <input name="mqtt_port" type="number"></label>
<label>MQTT user <input name="mqtt_user" autocomplete="off"></label>
<label>MQTT password <input name="mqtt_pass" type="password" placeholder="unchanged" autocomplete="new-password"></label>
<label>OTA password <input name="ota_pass" type="password" placeholder="unchanged" autocomplete="new-password"></label>
<button>Save</button><button type="button" id="wifi">Forget Wi-Fi</button>
</form></details>
<script>
const $=id=>document.getElementById(id);
const temps=[40,45,50,55,60,65,70],hours=[1,2,3,4,5,6,8,10,12,18,24,32,48,72,96],
  fans=[10,20,30,40,50,60,70,80,90,100];
function options(el,list,value,scale=1){for(const v of list)el.add(new Option(v,v*scale));el.value=value*scale}
options($('temp_c'),temps,50);
options($('hours'),hours,6);
options($('fan_pct'),fans,100);
const form=$('settings').elements;
options(form.temp_c,temps,50);
options(form.minutes,hours,6,60);
options(form.fan_pct,fans,100);
async function post(url,body){
  $('msg').textContent='...';
  try{
    const r=await fetch(url,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body||{})});
    const j=await r.json();
    $('msg').textContent=j.error||j.result||(j.restarting?'Saved, restarting':'Saved');
  }catch(e){$('msg').textContent='Bridge unreachable'}
  refresh();
}
$('start').onclick=()=>post('/api/start',{temp_c:+$('temp_c').value,minutes:60*$('hours').value,fan_pct:+$('fan_pct').value});
$('stop').onclick=()=>post('/api/stop');
for(const b of document.querySelectorAll('[data-set]'))
  b.onclick=()=>post('/api/set',{[b.dataset.set]:+$(b.dataset.set).value});
$('wifi').onclick=()=>confirm('Forget Wi-Fi and reopen the setup network?')&&post('/api/wifi/reset');
$('settings').onsubmit=e=>{
  e.preventDefault();
  const body={};
  for(const el of e.target.elements){
    if(!el.name||(el.type==='password'&&!el.value))continue;
    body[el.name]=el.type==='number'||el.tagName==='SELECT'?+el.value:el.value;
  }
  post('/api/settings',body);
};
const show=(v,unit)=>v===null?'?':v+unit;
async function refresh(){
  let rows;
  try{
    const s=await(await fetch('/api/status')).json(),d=s.dryer;
    rows=[['Link',s.online?'online':'dryer offline']];
    if(d)rows.push(['State',d.state],['Chamber',show(d.chamber_c,' °C')],['Humidity',show(d.humidity_pct,' %')],
      ['Target',d.target_c+' °C'],['Fan',d.fan_pct+' %'],['Heater',d.heater_on?'on':'off'],
      ['Remaining',Math.floor(d.remaining_min/60)+' h '+d.remaining_min%60+' min'],['Error',d.error_code||'none']);
    if(s.last_command)rows.push(['Last command',s.last_command.op+': '+s.last_command.result]);
  }catch(e){rows=[['Link','bridge unreachable']]}
  $('status').replaceChildren(...rows.map(r=>{
    const tr=document.createElement('tr');
    for(const c of r)tr.insertCell().textContent=c;
    return tr;
  }));
}
fetch('/api/settings').then(r=>r.json()).then(s=>{
  for(const el of form)if(el.name in s)el.value=s[el.name];
});
refresh();setInterval(refresh,2000);
</script></body></html>
)HTML";

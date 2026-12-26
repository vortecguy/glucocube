// The device's web pages. Plain HTML, CSS and JS with nothing loaded from the internet, because the
// setup page is used from a phone joined to the device's own hotspot.
#pragma once

static const char PAGE_SETTINGS[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>GlucoCube settings</title>
<style>
[hidden]{display:none!important}
:root{--bg:#0f1316;--card:#171d21;--fg:#e8edf0;--muted:#94a2ab;--line:#2a343b;--accent:#38c172;--warn:#f0b429}
@media (prefers-color-scheme:light){:root{--bg:#f2f5f7;--card:#fff;--fg:#162026;--muted:#5c6b74;--line:#d6dee3;--accent:#198754;--warn:#a86b00}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.45 system-ui,-apple-system,sans-serif}
main{max-width:560px;margin:0 auto;padding:20px 16px 48px;display:grid;gap:16px}
h1{font-size:1.4rem;margin:0}h2{font-size:1rem;margin:0 0 4px}p{margin:0;color:var(--muted)}
section{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:16px;display:grid;gap:12px}
label{display:grid;gap:4px;font-weight:600;font-size:.9rem}small{font-weight:400;color:var(--muted)}
input,select{font:inherit;color:var(--fg);background:var(--bg);border:1px solid var(--line);border-radius:7px;padding:9px 10px;width:100%}
.row{display:grid;grid-template-columns:1fr 1fr;gap:12px}
button{font:600 1rem system-ui,sans-serif;border:0;border-radius:8px;padding:12px;background:var(--accent);color:#fff;cursor:pointer}
button:focus-visible,input:focus-visible,select:focus-visible{outline:2px solid var(--accent);outline-offset:1px}
#status{font-size:.9rem;color:var(--muted)}#msg{font-weight:600}#msg.err{color:var(--warn)}
a{color:var(--accent)}
h3{font-size:.95rem;margin:4px 0 0}
.pick{display:flex;gap:12px;align-items:center;border:1px solid var(--line);border-radius:8px;padding:12px;cursor:pointer}
.pick input{width:22px;height:22px;margin:0;accent-color:var(--accent);flex:none}
.pick span{display:grid;gap:2px}.pick:has(input:checked){border-color:var(--accent)}
.more{display:grid;gap:12px;margin:-4px 0 4px 10px;padding:4px 0 4px 16px;border-left:3px solid var(--accent)}
</style></head><body><main>
<header><h1>GlucoCube</h1><p id="status">Loading…</p></header>
<form id="f">
<section><h2>WiFi</h2>
<label>Network name<input id="ssid" name="ssid" list="nets" autocomplete="off" required><datalist id="nets"></datalist>
<small>2.4 GHz networks only.</small></label>
<label>Password<input id="wifipw" name="wifipw" type="password" autocomplete="new-password"><small id="wifipwHint"></small></label>
<label>Setup hotspot password <small>(optional)</small><input id="appw" name="appw" type="password" autocomplete="new-password" minlength="8" maxlength="16"><small>The GlucoCube-Setup WiFi opens when GlucoCube can't join your network, with its password and a QR code on the screen. It gets a random one; enter 8 to 16 characters to choose your own, or leave empty to keep it.</small></label>
</section>
<section><h2>Glucose source</h2>
<p>Tick where GlucoCube reads glucose from. Its questions open below it.</p>
<label class="pick"><input type="radio" name="src" value="0" id="src0" onchange="srcChanged()"><span>Dexcom Share<small>Value, trend and graph</small></span></label>
<div id="dexSection" class="more">
<p>Use the Dexcom account of the person wearing the sensor (the login in their Dexcom G6/G7 app), not a Follow account. Share must be on in their app.</p>
<label>Username, email or phone<input id="dexuser" name="dexuser" autocomplete="off"></label>
<label>Password<input id="dexpw" name="dexpw" type="password" autocomplete="new-password"><small id="dexpwHint"></small></label>
<label>Account region<select id="region" name="region"><option value="0">United States</option><option value="1">Outside the United States</option></select></label>
</div>
<label class="pick"><input type="radio" name="src" value="1" id="src1" onchange="srcChanged()"><span>Nightscout, Nocturne or Gluroo<small>Adds boluses, carbs, IOB and the forecast</small></span></label>
<div id="nsSection" class="more">
<p>For Gluroo, open Gluroo &gt; Menu &gt; Settings &gt; Global Connect (Nightscout) and copy the URL and the API secret token.</p>
<label>URL<input id="nsurl" name="nsurl" placeholder="https://abc123.ns.gluroo.com" autocomplete="off"></label>
<label>Token or API secret <small>(Nocturne: its noc_ token)</small><input id="nstoken" name="nstoken" type="password" autocomplete="new-password"><small id="nstokenHint"></small></label>
<label>Boluses and carbs<select id="treat" name="treat" onchange="showChanged()"><option value="1">Show</option><option value="0">Hide</option></select></label>
<div id="treatMore">
<div class="row"><label>Active carbs<select id="showac" name="showac" onchange="showChanged()"><option value="1">Show</option><option value="0">Hide</option></select></label>
<label>Insulin on board (IOB)<select id="showiob" name="showiob" onchange="showChanged()"><option value="1">Show</option><option value="0">Hide</option></select></label></div>
<small>On injections rather than a pump, or not counting carbs? Hide what you don't use. The forecast needs both.</small>
<small>IOB is Gluroo's own figure, so the insulin duration is set in Gluroo, not here. A Nightscout site without IOB shows active carbs only. Dose from your pump's own IOB.</small>
<h3>Carbs, insulin and forecast</h3>
<p>Used for active carbs (AC), the carb and insulin curves on the graph, and the estimate. Enter the values from your pump profile.</p>
<div class="row"><label>Correction factor (mg/dL per unit)<input id="isf" name="isf" type="number" min="0" max="400"><small>0 hides the estimate and forecast.</small></label>
<label>Carb ratio (grams per unit)<input id="cr" name="cr" type="number" min="1" max="100"></label></div>
<div class="row"><label>Carbs absorbed over (hours)<input id="carbmin" name="carbmin" type="number" min="1" max="8" step="0.5"></label>
<label>Fastest absorption after (minutes)<input id="cpeak" name="cpeak" type="number" min="15" max="240"></label></div>
<label>Scheduled basal, local time<input id="sched" name="sched" placeholder="0:00=1.0,8:00=1.2,20:00=0.9" autocomplete="off"><small>Basal above or below this counts as extra or missing insulin.</small></label>
<p style="border:2px solid #c00;background:#fee;color:#600;padding:6px"><b>&#9888; Forecast warning:</b> the forecast depends entirely on every carb eaten being logged in Gluroo. Carbs eaten but not logged (snacks, drinks, glucose tabs) make it read low; exercise, illness and stress are not in it at all. It is a picture, not a dosing tool.</p>
<label>Forecast line and estimate (est)<select id="forecast" name="forecast"><option value="1">Show</option><option value="0">Hide</option></select><small id="forecastHint"></small></label>
</div>
</div>
</section>
<section><h2>Display</h2>
<div class="row"><label>Units<select id="units" name="units"><option value="0">mg/dL</option><option value="1">mmol/L</option></select></label>
<label>Clock<select id="h24" name="h24"><option value="0">12-hour</option><option value="1">24-hour</option></select></label></div>
<label>Time zone<select id="tz" name="tz">
<option value="EST5EDT,M3.2.0,M11.1.0">US Eastern</option><option value="CST6CDT,M3.2.0,M11.1.0">US Central</option>
<option value="MST7MDT,M3.2.0,M11.1.0">US Mountain</option><option value="MST7">US Arizona</option>
<option value="PST8PDT,M3.2.0,M11.1.0">US Pacific</option><option value="AKST9AKDT,M3.2.0,M11.1.0">US Alaska</option>
<option value="HST10">US Hawaii</option><option value="GMT0BST,M3.5.0/1,M10.5.0">UK, Ireland</option>
<option value="CET-1CEST,M3.5.0,M10.5.0/3">Central Europe</option><option value="AEST-10AEDT,M10.1.0,M4.1.0/3">Australia Eastern</option>
<option value="UTC0">UTC</option></select></label>
<label>Daytime brightness <small id="brightOut"></small><input id="bright" name="bright" type="range" min="5" max="100" step="5"></label>
<label>Screen rotation <small id="rotOut"></small><select id="rot"><option value="0">0°</option><option value="1">90°</option><option value="2">180°</option><option value="3">270°</option></select></label>
<p>Turn the picture if it shows upside down or sideways. It changes right away and is kept.</p>
</section>
<section><h2>Night dimming</h2>
<label style="display:flex;gap:8px;align-items:center;font-weight:400"><input type="checkbox" id="ndim" name="ndim" value="1" style="width:auto">Dim the screen at night</label>
<div class="row"><label>Night starts<input id="nstart" name="nstart" type="time" value="22:00"></label>
<label>Night ends<input id="nend" name="nend" type="time" value="06:00"></label></div>
<label>Night brightness <small id="nbrightOut"></small><input id="nbright" name="nbright" type="range" min="0" max="100" step="5"></label>
<p>0% turns the screen off at night. Uses the time zone above; the daytime brightness applies the rest of the day. Brightness changes apply and are saved right away.</p>
</section>
<section><h2>Glucose limits <small>(mg/dL)</small></h2>
<div class="row"><label>Urgent low<input id="ulow" name="ulow" type="number" min="40" max="100"></label>
<label>Low<input id="low" name="low" type="number" min="50" max="150"></label>
<label>High<input id="high" name="high" type="number" min="120" max="300"></label>
<label>Urgent high<input id="uhigh" name="uhigh" type="number" min="150" max="400"></label></div>
<label>Show "NO NEW BG" after (minutes)<input id="stale" name="stale" type="number" min="6" max="60"><small>The value is struck through and the arrow hidden; after an hour it is not shown at all.</small></label>
</section>
<section id="updsec" hidden><h2>Updates</h2>
<label>Install new versions automatically<select id="autoupd" name="autoupd"><option value="0">Off: I'll update from the update page</option><option value="1">On</option></select></label>
<label>Check for updates<select id="updhour" name="updhour"><option value="-1">Only when GlucoCube starts</option></select></label>
<p>When on, GlucoCube checks the project site for a newer release each time it starts, and once a day at the time chosen, and installs it by itself. Glucose is not shown for a minute or two while it updates, so pick a time when someone is awake and has another way to see glucose. Settings are kept. A version that fails to install is not tried again for a day.</p>
<p><a href="/update">Update firmware</a> by hand at any time.</p>
</section>
<section><h2>Settings password</h2>
<p>Optional. When set (8 to 64 characters), this page and firmware updates ask for user <b>admin</b> and this password. After a wrong password GlucoCube waits a few seconds before it checks another, and longer after several.</p>
<label>New password<input id="adminpw" name="adminpw" type="password" autocomplete="new-password" minlength="8" maxlength="64"><small id="adminHint"></small></label>
<label style="display:flex;gap:8px;align-items:center;font-weight:400"><input type="checkbox" name="adminclear" value="1" style="width:auto">Remove the settings password</label>
</section>
<section><h2>Erase all settings</h2>
<p>Forgets everything on this GlucoCube (WiFi, logins, tokens, passwords and display settings) and restarts it in setup mode, as new. Do this before you give it to someone else.</p>
<button type="button" id="erase" style="background:#b3261e">Erase all settings</button>
</section>
<button type="submit">Save and restart</button><p id="msg" role="status"></p>
</form>
<p><a href="/update">Update firmware</a></p>
</main><script>
const $=id=>document.getElementById(id)
function showChanged(){const on=$("treat").value=="1",both=$("showac").value=="1"&&$("showiob").value=="1";$("treatMore").hidden=!on
  $("forecast").disabled=!both;$("forecastHint").textContent=both?"":"Off while active carbs or IOB are hidden."}
function srcChanged(){const ns=$("src1").checked,dex=$("src0").checked;$("nsSection").hidden=!ns;$("dexSection").hidden=!dex}
const keepHint="Saved. Leave empty to keep it."
async function load(){
  try{
    for(let h=0;h<24;h++){const o=document.createElement("option");o.value=h;o.textContent="At start-up and daily at "+String(h).padStart(2,"0")+":00 ("+((h+11)%12+1)+(h<12?" AM":" PM")+")";$("updhour").append(o)}
    const s=await (await fetch("/api/settings")).json()
    fetch("/api/panel").then(r=>r.json()).then(p=>{$("rot").value=p.rot}).catch(()=>{})
    for(const k of ["ssid","dexuser","region","nsurl","treat","isf","cr","carbmin","cpeak","sched","forecast","showac","showiob","autoupd","updhour","stale","units","h24","tz","bright","nstart","nend","nbright","ulow","low","high","uhigh"]) if(k in s) $(k).value=s[k]
    $("ndim").checked=!!s.ndim
    $("updsec").hidden=!s.autoupdOk
    $("nbrightOut").textContent=$("nbright").value+"%"
    $("wifipwHint").textContent=s.hasWifiPassword?keepHint+" Choosing another network forgets it.":""
    $("dexpwHint").textContent=s.hasDexcomPassword?keepHint+" Changing the username forgets it.":""
    $("nstokenHint").textContent=s.hasNsToken?keepHint+" Changing the URL forgets it.":""
    if(s.src!==undefined)$(s.src==1?"src1":"src0").checked=true
    srcChanged();showChanged()
    $("adminHint").textContent=s.hasAdminPassword?"A password is set. Leave empty to keep it.":"No password set."
    $("brightOut").textContent=$("bright").value+"%"
    const st=await (await fetch("/api/status")).json()
    $("status").textContent=`${st.board} · v${st.version} · ${st.wifi} · ${st.source||"Dexcom"}: ${st.dexcom}`
  }catch(e){$("status").textContent="Could not load settings."}
  try{
    const nets=await (await fetch("/api/scan")).json()
    $("nets").replaceChildren(...nets.map(n=>{const o=document.createElement("option");o.value=n;return o}))
  }catch(e){}
}
// Brightness acts at once: the screen follows the slider while dragging, and the brightness
// settings are stored when a control is released, without a restart.
let busy=false,next=null
function send(q){if(busy){next=q;return}busy=true
  fetch("/api/brightness?"+q,{method:"POST"}).catch(()=>{}).finally(()=>{busy=false;if(next){const n=next;next=null;send(n)}})}
function storeBrightness(){
  send(new URLSearchParams({bright:$("bright").value,ndim:$("ndim").checked?1:0,nstart:$("nstart").value,
    nend:$("nend").value,nbright:$("nbright").value,save:1}).toString())
  $("msg").className="";$("msg").textContent="Brightness saved."}
for(const [id,out] of [["bright","brightOut"],["nbright","nbrightOut"]]){
  $(id).addEventListener("input",()=>{$(out).textContent=$(id).value+"%";send("preview="+$(id).value)})
  $(id).addEventListener("change",storeBrightness)}
for(const id of ["ndim","nstart","nend"]) $(id).addEventListener("change",storeBrightness)
$("erase").addEventListener("click",async()=>{
  if(!confirm("Erase every setting on this GlucoCube and restart it in setup mode?"))return
  const r=await fetch("/api/reset?confirm=erase",{method:"POST"}).catch(()=>null)
  $("msg").className=r&&r.ok?"":"err"
  $("msg").textContent=r&&r.ok?"Erased. GlucoCube restarts in setup mode: join the GlucoCube-Setup WiFi to set it up again.":"Couldn't erase the settings."})
$("rot").addEventListener("change",async()=>{
  const r=await fetch("/api/panel?rot="+$("rot").value+"&label=UP&hold=3000&save=1",{method:"POST"}).catch(()=>null)
  $("msg").className=r&&r.ok?"":"err";$("msg").textContent=r&&r.ok?"Rotation saved.":"Couldn't change the rotation."})
$("f").addEventListener("submit",async e=>{
  e.preventDefault()
  const l=["ulow","low","high","uhigh"].map(k=>+$(k).value)
  if(!(l[0]<l[1]&&l[1]<l[2]&&l[2]<l[3])){$("msg").className="err";$("msg").textContent="Limits must go up: urgent low < low < high < urgent high.";return}
  $("msg").className="";$("msg").textContent="Saving…"
  const r=await fetch("/api/save",{method:"POST",body:new URLSearchParams(new FormData($("f")))})
  $("msg").className=r.ok?"":"err"
  $("msg").textContent=r.ok?"Saved. GlucoCube is restarting; this page stops responding while it joins your WiFi.":"Could not save: "+await r.text()
})
load()
</script></body></html>)HTML";

// The update page is sent in two parts with the board's details between them:
// <script>const B={"board":...,"version":...,"chip":"esp32"|"esp8266"}</script>
static const char PAGE_UPDATE_A[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>GlucoCube update</title>
<style>*{box-sizing:border-box}body{margin:0;background:#0f1316;color:#e8edf0;font:15px/1.45 system-ui,sans-serif}
main{max-width:560px;margin:0 auto;padding:20px 16px;display:grid;grid-template-columns:minmax(0,1fr);gap:14px}
input,button{font:inherit}button{font-weight:600;border:0;border-radius:8px;padding:12px;background:#38c172;color:#fff}
p{color:#94a2ab;margin:0}b{color:#e8edf0}a{color:#38c172}code{color:#e8edf0;font-size:14px;word-break:break-all}
.box{border:1px solid #26323a;border-radius:10px;padding:12px 14px;display:grid;gap:8px}
ul{margin:0;padding:0;list-style:none;display:grid;gap:8px;color:#94a2ab}li{display:grid;grid-template-columns:22px 1fr}
li i{font-style:normal;font-weight:700}button:disabled{opacity:.5}li.yes i{color:#38c172}li.no i{color:#ff8a65}li.yes code{color:#38c172}
#msg.bad{color:#ff8a65}</style></head><body><main>
<h1>Update firmware</h1><script>const B=)HTML";

static const char PAGE_UPDATE_B[] PROGMEM = R"HTML(</script>
<p id="dev"></p>
<div class="box">
<p><b>The file for this device:</b> <code id="want"></code></p>
<p>A release on GitHub has several files. Pick the one with the check mark:</p>
<ul id="files"></ul>
<p id="latest">Checking for the latest version…</p>
<button id="auto" type="button" hidden></button>
<p><a href="https://github.com/vortecguy/glucocube/releases/latest" target="_blank" rel="noopener">GlucoCube releases on GitHub</a></p>
</div>
<form id="f"><input id="file" type="file" required> <button>Upload</button></form>
<p id="msg" role="status"></p>
<p>Keep the device powered until it restarts. Settings are kept.</p>
<p><a href="/">Back to settings</a></p>
</main><script>
const $=id=>document.getElementById(id),esp32=B.chip=="esp32"
const want=esp32?"glucocube-nm-tv-<version>-update.bin":"glucocube-<version>.bin.gz"
const other=esp32?"Smart Weather Clock":"NM-TV"
$("dev").innerHTML="This device: <b></b> running GlucoCube <b></b>"
$("dev").children[0].textContent=B.board;$("dev").children[1].textContent="v"+B.version
$("want").textContent=want
// Every file in a release: [use it here?, name, what it is]
const FILES=esp32?[
  [1,"glucocube-nm-tv-<version>-update.bin","Use this one: updates this NM-TV over WiFi, on this page."],
  [0,"glucocube-nm-tv-<version>.bin","The complete image for a new NM-TV, flashed once over USB at address 0x0. It won't install here."],
  [0,"glucocube-<version>.bin.gz and glucocube-<version>.bin","For the Smart Weather Clock, a different chip."],
  [0,"…-licenses.zip and SHA256SUMS.txt","License texts and checksums, not firmware."]
]:[
  [1,"glucocube-<version>.bin.gz","Use this one: updates this clock over WiFi, on this page. The plain glucocube-<version>.bin works too."],
  [0,"glucocube-nm-tv-<version>-update.bin and glucocube-nm-tv-<version>.bin","For the NM-TV, a different chip."],
  [0,"…-licenses.zip and SHA256SUMS.txt","License texts and checksums, not firmware."]]
for(const [ok,name,what] of FILES){
  const li=document.createElement("li");li.className=ok?"yes":"no"
  li.innerHTML="<i></i><span><code></code><br></span>"
  li.querySelector("i").textContent=ok?"✓":"✗";li.querySelector("code").textContent=name
  li.querySelector("span").append(what);$("files").append(li)}
$("file").accept=esp32?".bin":".bin,.gz"
// Versions such as 0.2.0-beta5 compare as [0,2,0,5]; a final 0.2.0 comes after all of its betas.
function ver(v){const m=/^(\d+)\.(\d+)\.(\d+)(?:-\D*(\d+))?/.exec(v)||[];return [+m[1]||0,+m[2]||0,+m[3]||0,m[4]===undefined?1e9:+m[4]]}
function cmp(a,b){a=ver(a);b=ver(b);for(let i=0;i<4;i++)if(a[i]!=b[i])return a[i]-b[i];return 0}
// The newest release, as published on the project site with the update files beside it (GitHub's
// own downloads can't be fetched by a web page; GitHub Pages allows it). The query keeps caches out.
let NEW=null
fetch(B.feed+"latest.json?t="+Date.now(),{cache:"no-store"}).then(r=>r.json()).then(j=>{
  const tag=String(j.version||""),f=j[B.chip],l=$("latest")
  if(!tag||!f||!f.file)throw 0
  const d=cmp(tag,B.version)
  if(d==0){l.textContent="This device has the latest version, v"+tag+"."}
  else if(d<0){l.textContent="This device runs v"+B.version+", newer than the latest release (v"+tag+"). No update needed."}
  else{
    NEW={tag,...f}
    l.textContent="A newer version is out: v"+tag+". Install it with the button, or download it yourself: "
    const k=document.createElement("a");k.href="https://github.com/vortecguy/glucocube/releases/download/v"+tag+"/"+f.file;k.textContent=f.file;l.append(k)
    $("auto").textContent="Download and install v"+tag;$("auto").hidden=false}
}).catch(()=>{$("latest").textContent="Couldn't check for a newer version: this browser may have no internet connection. Download the file above from GitHub."})
// What a file is, from its first bytes: gzip; a complete ESP32 image (starts with blank flash);
// an app image (0xE9), which is an ESP32 one when the app descriptor's magic sits at byte 32.
function kind(b){
  if(b[0]==0x1f&&b[1]==0x8b)return"gz"
  if(b[0]==0xff)return"full"
  if(b[0]==0xe9)return b[32]==0x32&&b[33]==0x54&&b[34]==0xcd&&b[35]==0xab?"esp32":"esp8266"
  return"other"}
function problem(k){
  if(k=="other")return"This isn't a GlucoCube firmware file. Download "+want+" from GitHub."
  if(esp32&&k=="full")return"This is the complete image for the first install over USB. For an update here, use "+want+"."
  if(esp32?(k!="esp32"):(k!="gz"&&k!="esp8266"))return"This file is for the "+other+", not this device ("+B.board+"). Download "+want+" instead."
  return""}
// SHA-256 of the downloaded file, checked against the published one: the page is served over plain
// http, where the browser's own crypto is not available.
function sha256(d){
  const K=[],H=[1779033703,3144134277,1013904242,2773480762,1359893119,2600822924,528734635,1541459225]
  for(let n=2,c=0;c<64;n++){let p=1;for(let i=2;i*i<=n;i++)if(n%i==0){p=0;break}if(p)K[c++]=(Math.cbrt(n)%1)*4294967296|0}
  const l=d.length,nb=((l+9+63)>>6)<<6,m=new Uint8Array(nb);m.set(d);m[l]=128
  const v=new DataView(m.buffer);v.setUint32(nb-8,Math.floor(l/536870912));v.setUint32(nb-4,l*8>>>0)
  const w=new Int32Array(64),R=(x,n)=>x>>>n|x<<32-n
  for(let o=0;o<nb;o+=64){
    for(let i=0;i<16;i++)w[i]=v.getInt32(o+i*4)
    for(let i=16;i<64;i++){const a=w[i-15],b=w[i-2];w[i]=(R(a,7)^R(a,18)^a>>>3)+w[i-16]+(R(b,17)^R(b,19)^b>>>10)+w[i-7]|0}
    let [a,b,c,e,f,g,h,k]=H,t
    for(let i=0;i<64;i++){t=k+(R(f,6)^R(f,11)^R(f,25))+(f&g^~f&h)+K[i]+w[i]|0
      const u=(R(a,2)^R(a,13)^R(a,22))+(a&b^a&c^b&c)|0;k=h;h=g;g=f;f=e+t|0;e=c;c=b;b=a;a=t+u|0}
    ;[a,b,c,e,f,g,h,k].forEach((x,i)=>H[i]=H[i]+x|0)}
  return H.map(x=>(x>>>0).toString(16).padStart(8,"0")).join("")}
function say(t,bad){const m=$("msg");m.className=bad?"bad":"";m.textContent=t}
function busy(on){$("auto").disabled=on;$("f").querySelector("button").disabled=on}
async function upload(blob){
  const p=problem(kind(new Uint8Array(await blob.slice(0,64).arrayBuffer())))
  if(p){say(p,1);busy(false);return}
  const fd=new FormData();fd.append("firmware",blob,blob.name||"firmware.bin")
  const x=new XMLHttpRequest();x.open("POST","/update")
  x.upload.onprogress=p=>say("Installing: uploading to the device "+Math.round(p.loaded*100/p.total)+"%")
  x.onload=()=>{if(x.status==200){say("Done. Restarting… This page reloads in 30 seconds.");setTimeout(()=>location.reload(),30000)}else{say("Update failed: "+x.responseText,1);busy(false)}}
  x.onerror=()=>{say("Upload interrupted.",1);busy(false)};x.send(fd)}
$("f").addEventListener("submit",e=>{e.preventDefault();busy(true);say("");upload($("file").files[0])})
$("auto").addEventListener("click",async()=>{
  if(!NEW)return;busy(true)
  try{
    const r=await fetch(B.feed+NEW.file,{cache:"no-store"});if(!r.ok)throw"the download failed ("+r.status+")"
    const rd=r.body.getReader(),parts=[];let got=0
    for(;;){const {done,value}=await rd.read();if(done)break;parts.push(value);got+=value.length
      say("Downloading v"+NEW.tag+": "+Math.round(got*100/NEW.size)+"%")}
    const d=new Uint8Array(got);let o=0;for(const p of parts){d.set(p,o);o+=p.length}
    if(got!=NEW.size)throw"the download was incomplete"
    say("Checking the download…");await new Promise(r=>setTimeout(r,20))
    if(sha256(d)!=NEW.sha256)throw"the download didn't match its checksum"
    const blob=new Blob([d]);blob.name=NEW.file;upload(blob)
  }catch(e){say("Couldn't download the update: "+(typeof e=="string"?e:"no internet connection?")+". Nothing was changed; try again, or download the file yourself.",1);busy(false)}})
</script></body></html>)HTML";

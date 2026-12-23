#pragma once
/*
 * ============================================================================
 *  WebUI.h — Embedded HTML / CSS / JS Control Dashboard + Live Test + Simulator
 * ============================================================================
 */

#include <Arduino.h>

static const char WEB_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Truck InfoDeck v1.5</title>
<style>
body{font-family:system-ui,sans-serif;background:#111418;color:#e6edf3;margin:0;padding:12px}
h1{font-size:1.3rem;margin:0 0 10px;color:#58a6ff}
h2{font-size:1rem;margin:0 0 8px;color:#8b949e;border-bottom:1px solid #30363d;padding-bottom:4px}
.card{background:#161b22;border:1px solid #30363d;border-radius:8px;padding:12px;margin-bottom:12px}
.sim-card{border:2px solid #d29922;background:#1a1710}
.lt-card{border:2px solid #2f81f7;background:#101824}
.banner{background:#d29922;color:#000;font-weight:700;padding:8px 10px;border-radius:6px;margin-bottom:10px;font-size:.85rem}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(145px,1fr));gap:8px}
.stat{background:#0d1117;padding:8px;border-radius:6px;border:1px solid #21262d}
.stat small{color:#8b949e;display:block;font-size:.73rem}
.stat b{font-size:.95rem;color:#f0f6fc}
label{display:block;font-size:.79rem;color:#8b949e;margin-top:6px}
input,select{width:100%;box-sizing:border-box;background:#0d1117;color:#fff;border:1px solid #30363d;border-radius:5px;padding:6px;margin-top:2px}
input[type=range]{padding:0;accent-color:#d29922}
button{background:#238636;color:#fff;border:none;border-radius:6px;padding:8px 10px;font-weight:600;cursor:pointer;margin:3px 2px}
button.warn{background:#d29922;color:#000}
button.danger{background:#da3633}
button.sec{background:#30363d}
button.blue{background:#1f6feb}
.row{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.sw-bar{display:flex;align-items:center;justify-content:space-between;gap:10px}
.switch{position:relative;display:inline-block;width:54px;height:28px;flex-shrink:0}
.switch input{opacity:0;width:0;height:0}
.slider{position:absolute;cursor:pointer;inset:0;background:#30363d;border-radius:28px;transition:.2s}
.slider:before{position:absolute;content:"";height:22px;width:22px;left:3px;bottom:3px;background:#fff;border-radius:50%;transition:.2s}
input:checked+.slider{background:#d29922}
input:checked+.slider.blue{background:#2f81f7}
input:checked+.slider:before{transform:translateX(26px)}
.chk-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:6px;margin:8px 0}
.chk{display:flex;align-items:center;gap:6px;background:#0d1117;padding:7px 9px;border-radius:6px;border:1px solid #30363d;font-size:.82rem;color:#e6edf3;margin:0;cursor:pointer}
.chk input{width:18px;height:18px;margin:0;accent-color:#d29922}
.sl-head{display:flex;justify-content:space-between;font-size:.8rem;color:#c9d1d9;margin-top:6px}
.sl-head b{color:#f0c674}
table.gtbl{width:100%;border-collapse:collapse;margin-top:8px;font-size:.82rem}
table.gtbl th,table.gtbl td{border:1px solid #30363d;padding:5px;text-align:center}
table.gtbl th{background:#0d1117;color:#8b949e}
table.gtbl input{margin:0;padding:4px;text-align:center}
.hint{font-size:.76rem;color:#8b949e;margin-top:4px}
.hidden{display:none}
</style></head><body>
<h1>Truck InfoDeck v1.5 Control</h1>

<div class="card lt-card">
  <div class="sw-bar">
    <div>
      <strong style="font-size:1rem;color:#58a6ff">Live Diagnostic Test Mode (LCD)</strong>
      <div style="font-size:.78rem;color:#8b949e">Cycles real OBD link/Hz, ProCharger Wi-Fi, Gear R/S ratio &amp; inputs on screen</div>
    </div>
    <label class="switch"><input type="checkbox" id="liveTestToggle" onchange="toggleLiveTest(this.checked)"><span class="slider blue"></span></label>
  </div>
</div>

<div class="card">
  <div class="sw-bar">
    <div>
      <strong style="font-size:1rem;color:#f0c674">Bench Simulator Mode</strong>
      <div style="font-size:.78rem;color:#8b949e">Freezes real inputs &amp; hardware-locks relays OFF for bench testing</div>
    </div>
    <label class="switch"><input type="checkbox" id="simToggle" onchange="toggleSim(this.checked)"><span class="slider"></span></label>
  </div>
</div>

<div id="simPanel" class="card sim-card hidden">
  <div class="banner">SIMULATOR ACTIVE — REAL INPUTS FROZEN — PHYSICAL RELAYS LOCKED OFF</div>
  <h2 style="color:#f0c674">Vehicle &amp; Sensor Simulator</h2>

  <div style="margin-bottom:8px">
    <button class="sec" onclick="simPreset('off')">Truck OFF (12.4V)</button>
    <button class="sec" onclick="simPreset('keyon')">Key-ON Drop (11.8V)</button>
    <button class="sec" onclick="simPreset('idle')">Idle (750 RPM)</button>
    <button class="sec" onclick="simPreset('cruise')">Cruise (100 km/h)</button>
    <button class="warn" onclick="simPreset('wot')">WOT VCT Pull</button>
    <button onclick="simAct('lock1')">Sim 1x Lock Pulse</button>
    <button class="warn" onclick="simAct('lock3')">Sim 3x Lock (Remote Start)</button>
  </div>

  <div class="chk-grid">
    <label class="chk"><input type="checkbox" id="s_running" onchange="sendSimNow()"> Engine Running</label>
    <label class="chk"><input type="checkbox" id="s_key" onchange="sendSimNow()"> Key In Ignition</label>
    <label class="chk"><input type="checkbox" id="s_neutral" onchange="sendSimNow()"> Neutral (GPIO 4)</label>
    <label class="chk"><input type="checkbox" id="s_park" onchange="sendSimNow()"> Park Brake (GPIO 9)</label>
    <label class="chk"><input type="checkbox" id="s_door" onchange="sendSimNow()"> Door Open (Chime)</label>
    <label class="chk"><input type="checkbox" id="s_blink" onchange="sendSimNow()"> Blinker Active</label>
    <label class="chk"><input type="checkbox" id="s_perf" onchange="sendSimNow()"> Force Perf HUD</label>
    <label class="chk"><input type="checkbox" id="s_pcfound" onchange="sendSimNow()"> ProCharger Wi-Fi Found</label>
    <label class="chk"><input type="checkbox" id="s_obd" onchange="sendSimNow()"> OBD-II Connected</label>
    <label class="chk"><input type="checkbox" id="s_obdsig" onchange="sendSimNow()"> OBD ECU Signal Active</label>
    <label class="chk"><input type="checkbox" id="s_autofire" onchange="sendSimNow()"> Auto-Fire on Crank</label>
  </div>

  <label style="color:#f0c674">LCD Screen / Animation Override</label>
  <select id="s_screen" onchange="sendSimNow()">
    <option value="0">Auto (Follow Live State Machine)</option>
    <option value="1">Force LCD Off</option>
    <option value="2">Play Animated Greeting (Day/Night)</option>
    <option value="3">Play Turn-On Wave Splash (F350 -> HUD)</option>
    <option value="4">Play Performance (VCT) Wave -> Perf HUD</option>
    <option value="5">Play Turn-Off Curtain Animation</option>
    <option value="6">Force Economy / Gear / Scale HUD</option>
    <option value="7">Force Performance HUD (HP / Timing / Load)</option>
    <option value="8">Force OBD Connecting Screen</option>
    <option value="9">Preview Live Diagnostic Test Mode</option>
    <option value="10">Preview OBD Connection Successful</option>
  </select>

  <div class="row">
    <div>
      <div class="sl-head"><span>Battery Voltage (&lt;10V tests kill)</span><b id="v_volts">12.40 V</b></div>
      <input type="range" id="s_volts" min="8.0" max="15.5" step="0.05" oninput="updSl()" onchange="sendSimNow()">
    </div>
    <div>
      <div class="sl-head"><span>Light Level (LDR)</span><b id="v_ldr">2600</b></div>
      <input type="range" id="s_ldr" min="0" max="4095" step="25" oninput="updSl()" onchange="sendSimNow()">
    </div>
    <div>
      <div class="sl-head"><span>Engine RPM</span><b id="v_rpm">0 RPM</b></div>
      <input type="range" id="s_rpm" min="0" max="6000" step="25" oninput="updSl()" onchange="sendSimNow()">
    </div>
    <div>
      <div class="sl-head"><span>Vehicle Speed</span><b id="v_speed">0 km/h</b></div>
      <input type="range" id="s_speed" min="0" max="180" step="1" oninput="updSl()" onchange="sendSimNow()">
    </div>
    <div>
      <div class="sl-head"><span>Pedal / Throttle %</span><b id="v_pedal">0 %</b></div>
      <input type="range" id="s_pedal" min="0" max="100" step="1" oninput="updSl()" onchange="sendSimNow()">
    </div>
    <div>
      <div class="sl-head"><span>Fuel Tank Level</span><b id="v_fuel">65 %</b></div>
      <input type="range" id="s_fuel" min="0" max="100" step="1" oninput="updSl()" onchange="sendSimNow()">
    </div>
    <div>
      <div class="sl-head"><span>Ignition Timing Advance</span><b id="v_adv">+14 deg</b></div>
      <input type="range" id="s_adv" min="-10" max="45" step="1" oninput="updSl()" onchange="sendSimNow()">
    </div>
  </div>
</div>

<div class="card"><h2>Live Telemetry &amp; Sensors</h2>
<div class="grid" id="stats">Loading...</div></div>

<div class="card"><h2>Remote Start &amp; Hardware Test Bench</h2>
<button onclick="t('remote_start')">Remote Start (Timed)</button>
<button class="warn" onclick="t('wifi_override_start')">Keyless Wi-Fi Start (No Timeout)</button>
<button class="danger" onclick="t('remote_stop')">KILL ENGINE / STOP</button>
<hr style="border-color:#30363d">
<button class="blue" onclick="t('pc_scan')">Scan ProCharger Wi-Fi Now</button>
<button class="sec" onclick="t('rly1')">Toggle RLY1 (IGN)</button>
<button class="warn" onclick="t('rly2_pulse')">Pulse RLY2 (START 0.4s)</button>
<button class="sec" onclick="t('red_led')">Toggle Red LED</button>
<button class="sec" onclick="t('green_led')">Toggle Green LED</button>
<button class="sec" onclick="t('buzzer')">Test Buzzer Chime</button>
<button class="sec" onclick="t('df_door')">Play Door Audio</button>
<button class="sec" onclick="t('df_blink')">Play Blinker Audio</button>
<button class="sec" onclick="t('df_stop')">Stop Audio</button>
<button class="sec" onclick="t('lcd_test')">Test LCD</button>
<button class="sec" onclick="t('lcd_bl')">Toggle LCD Light</button>
<button class="sec" onclick="t('aux2')">Toggle PIN 2 (GPIO2)</button>
<button class="sec" onclick="t('aux3')">Toggle PIN 3 (GPIO10)</button>
<div class="hint">PIN 1 (GPIO 9) is dedicated to Parking Brake Sense input and protected from output toggling.</div>
</div>

<form id="cfgForm" onsubmit="saveCfg(event)">

<div class="card"><h2>12V Voltage, Relays &amp; Input Polarities</h2><div class="row">
<div><label>12V Scale Multiplier</label><input step="0.01" type="number" name="voltScale"></div>
<div><label>12V Offset (V)</label><input step="0.01" type="number" name="voltOffset"></div>
<div><label>Alternator ON Volts</label><input step="0.05" type="number" name="altOnVolts"></div>
<div><label>Engine OFF Volts</label><input step="0.05" type="number" name="engOffVolts"></div>
<div><label>Engine OFF Hold Delay (ms)</label><input type="number" name="engOffDelayMs"></div>
<div><label>Key-On Drop Sensitivity (V)</label><input step="0.05" type="number" name="keyDropVolts"></div>
<div><label>LDR Day/Night Cutoff (0-4095)</label><input type="number" name="ldrThreshold"></div>
<div><label>LDR Polarity</label><select name="ldrHighIsBright"><option value="1">High ADC = Bright (Day)</option><option value="0">Low ADC = Bright (Day)</option></select></div>
<div><label>Global Input Debounce (ms)</label><input type="number" name="debounceMs"></div>
<div><label>RLY1 &amp; RLY2 Trigger Polarity</label><select name="relayActiveHigh"><option value="0">Active-LOW (Turn ON to Negative / GND)</option><option value="1">Active-HIGH (Turn ON to +3.3V)</option></select></div>
<div><label>Door Sense (GPIO 8)</label><select name="doorActiveLow"><option value="1">Grounded = Open (Active-LOW)</option><option value="0">High = Open (Active-HIGH)</option></select></div>
<div><label>Neutral Sense (GPIO 4)</label><select name="neutralActiveLow"><option value="1">Grounded = Neutral (Active-LOW)</option><option value="0">High = Neutral (Active-HIGH)</option></select></div>
<div><label>Park Brake Sense (GPIO 9)</label><select name="parkBrakeActiveLow"><option value="1">Grounded = Set (Active-LOW)</option><option value="0">High = Set (Active-HIGH)</option></select></div>
<div><label>Lock Pulse Polarity (GPIO 46)</label><select name="lockActiveHigh"><option value="1">Active-HIGH Pulse</option><option value="0">Active-LOW Pulse</option></select></div>
</div></div>

<div class="card"><h2>ProCharger Wi-Fi &amp; Performance (VCT) Mode</h2><div class="row">
<div><label>ProCharger Wi-Fi SSID Name</label><input maxlength="31" name="prochargerSsid"></div>
<div><label>Auto-Detect ProCharger Wi-Fi</label><select name="pcAutoDetect"><option value="1">Enabled (Coexists w/ OBD BLE)</option><option value="0">Disabled</option></select></div>
<div><label>ProCharger Scan Interval (ms)</label><input type="number" name="pcScanIntMs"></div>
<div><label>ProCharger Min RSSI (dBm)</label><input type="number" name="pcMinRssi"></div>
<div><label>Missed Scans Before Clear</label><input type="number" name="pcMissCount"></div>
<div><label>Manual Force Perf HUD</label><select name="prochargerMode"><option value="0">Auto / Off</option><option value="1">Always Force ON</option></select></div>
<div><label>Est. HP per g/s MAF Factor</label><input step="0.05" type="number" name="hpMafFactor"></div>
</div></div>

<div class="card"><h2>OBD-II BLE, Display &amp; Live Test Settings</h2><div class="row">
<div><label>OBD BLE Device Name</label><input maxlength="31" name="bleName"></div>
<div><label>OBD Protocol Cmd</label><input maxlength="7" name="obdProto"></div>
<div><label>OBD Poll Interval (ms, lower=faster Hz)</label><input type="number" name="obdPollMs"></div>
<div><label>OBD "Connected" Banner Hold (ms)</label><input type="number" name="obdConnOkMs"></div>
<div><label>Live Test Mode On Boot</label><select name="liveTestMode"><option value="0">OFF (Normal HUD)</option><option value="1">ON (Cycle Diagnostics)</option></select></div>
<div><label>Live Test Page Interval (ms)</label><input type="number" name="liveTestIntMs"></div>
<div><label>Splash Line 1 (16ch)</label><input maxlength="16" name="splash1"></div>
<div><label>Splash Line 2 (16ch)</label><input maxlength="16" name="splash2"></div>
<div><label>Splash Hold Duration (ms)</label><input type="number" name="splashMs"></div>
<div><label>Greeting Animation</label><select name="greetAnim"><option value="0">Typewriter</option><option value="1">Slide-In</option><option value="2">Instant</option></select></div>
<div><label>Greeting Hold Duration (ms)</label><input type="number" name="greetHoldMs"></div>
<div><label>Morning Greeting Text</label><input maxlength="16" name="msgMorning"></div>
<div><label>Evening Greeting Text</label><input maxlength="16" name="msgEvening"></div>
<div><label>LCD Idle Timeout (ms)</label><input type="number" name="lcdIdleMs"></div>
<div><label>Security Red LED Interval (ms)</label><input type="number" name="secLedIntMs"></div>
<div><label>Security Red LED Pulse On (ms)</label><input type="number" name="secLedOnMs"></div>
</div></div>

<div class="card"><h2>Blinker Sensitivity &amp; DFPlayer Audio</h2><div class="row">
<div><label>Blinker Debounce Sensitivity (ms)</label><input type="number" name="blinkDebounceMs"></div>
<div><label>Blinker Trigger Edge</label><select name="blinkTriggerMode"><option value="0">Rising Edge (Flash ON)</option><option value="1">Both Edges (ON + OFF Click)</option><option value="2">Falling Edge (Flash OFF)</option></select></div>
<div><label>Blinker Input Polarity (GPIO 7)</label><select name="blinkerActiveHigh"><option value="1">Active-HIGH (+V = Blink)</option><option value="0">Active-LOW (GND = Blink)</option></select></div>
<div><label>Blinker Fade Reset Timeout (ms)</label><input type="number" name="blinkResetMs"></div>
<div><label>DF Full Volume (0-30)</label><input type="number" name="dfVolume"></div>
<div><label>Blinker Quiet Volume (0-30)</label><input type="number" name="blinkQuietVol"></div>
<div><label>Blinker Loud Clicks Count</label><input type="number" name="blinkLoudClicks"></div>
<div><label>Blinker Fade Clicks Count</label><input type="number" name="blinkFadeClicks"></div>
<div><label>Door Folder,Track,Repeat(ms)</label><input name="doorAudio" placeholder="1,1,1330"></div>
<div><label>Blinker Folder,Track,Lockout(ms)</label><input name="blinkAudio" placeholder="2,1,300"></div>
</div></div>

<div class="card"><h2>ZF6 Gear RPM/Speed Range Tuning &amp; Economy</h2>
<div class="hint">Dial in each gear using <b>RPM / Speed (km/h)</b> ranges. Live measured R/S shows on Live Test Page 3 &amp; Telemetry above.</div>
<div class="row">
<div><label>Diff Ratio (Helper)</label><input step="0.01" type="number" name="diffRatio" id="f_diff"></div>
<div><label>Tire Circumference m (Helper)</label><input step="0.01" type="number" name="tireCircM" id="f_tire"></div>
<div><label>Min Speed to Show Gear (km/h)</label><input step="0.5" type="number" name="gearMinSpeedKmh"></div>
<div><label>Min RPM to Show Gear</label><input type="number" name="gearMinRpm"></div>
<div><label>Optimal Shift RPM Min</label><input type="number" name="optRpmMin"></div>
<div><label>Optimal Shift RPM Max</label><input type="number" name="optRpmMax"></div>
<div><label>Fuel Tank Capacity (Liters)</label><input step="0.1" type="number" name="tankLiters"></div>
<div><label>Economy Rolling Window (km)</label><input step="1" type="number" name="econWindowKm"></div>
</div>
<table class="gtbl">
<tr><th>Gear</th><th>Trans Ratio</th><th>Min RPM/kmh</th><th>Max RPM/kmh</th></tr>
<tr><td><b>L</b></td><td><input step="0.01" type="number" name="gr0"></td><td><input step="0.1" type="number" name="gmin0"></td><td><input step="0.1" type="number" name="gmax0"></td></tr>
<tr><td><b>1</b></td><td><input step="0.01" type="number" name="gr1"></td><td><input step="0.1" type="number" name="gmin1"></td><td><input step="0.1" type="number" name="gmax1"></td></tr>
<tr><td><b>2</b></td><td><input step="0.01" type="number" name="gr2"></td><td><input step="0.1" type="number" name="gmin2"></td><td><input step="0.1" type="number" name="gmax2"></td></tr>
<tr><td><b>3</b></td><td><input step="0.01" type="number" name="gr3"></td><td><input step="0.1" type="number" name="gmin3"></td><td><input step="0.1" type="number" name="gmax3"></td></tr>
<tr><td><b>4</b></td><td><input step="0.01" type="number" name="gr4"></td><td><input step="0.1" type="number" name="gmin4"></td><td><input step="0.1" type="number" name="gmax4"></td></tr>
<tr><td><b>5</b></td><td><input step="0.01" type="number" name="gr5"></td><td><input step="0.1" type="number" name="gmin5"></td><td><input step="0.1" type="number" name="gmax5"></td></tr>
</table>
<button type="button" class="sec" style="margin-top:8px" onclick="recalcGears()">Auto-Calc Min/Max Ranges from Ratios (+/-16%)</button>
</div>

<div class="card"><h2>Remote Start Interlocks &amp; Power Management</h2><div class="row">
<div><label>Require Park Brake (GPIO 9 GND)</label><select name="rsRequireParkBrake"><option value="1">Required (Safe)</option><option value="0">Bypassed</option></select></div>
<div><label>Lock Pulses Required</label><input type="number" name="lockPulses"></div>
<div><label>Lock Pulse Window (ms)</label><input type="number" name="lockWindowMs"></div>
<div><label>Ign Pre-Crank Delay (ms)</label><input type="number" name="ignPreCrankMs"></div>
<div><label>Max Crank Safety (ms)</label><input type="number" name="maxCrankMs"></div>
<div><label>Remote Run Timeout (ms)</label><input type="number" name="remoteRunMs"></div>
<div><label>RS Block If Volts &gt;= (V)</label><input step="0.1" type="number" name="rsBlockVolts"></div>
<div><label>RS Auto-Kill If Volts &lt; (V)</label><input step="0.1" type="number" name="rsLowVoltCut"></div>
<div><label>RS Speed Kill Threshold (km/h)</label><input step="0.5" type="number" name="rsMaxSpeedKmh"></div>
<div><label>Sleep Idle Timeout (ms)</label><input type="number" name="sleepIdleMs"></div>
<div><label>Enable ESP32 Light Sleep</label><select name="enableLightSleep"><option value="0">Disabled (Polling)</option><option value="1">Enabled</option></select></div>
</div></div>

<div class="card"><h2>InfoDeck Wi-Fi AP Credentials</h2><div class="row">
<div><label>AP SSID</label><input maxlength="31" name="wifiSsid"></div>
<div><label>AP Password (min 8 chars)</label><input maxlength="31" name="wifiPass"></div>
</div>
<br><button type="submit">Save All Settings</button>
<button type="button" class="danger" onclick="if(confirm('Reset all settings to defaults?'))t('factory_reset')">Factory Reset</button>
</div></form>

<script>
let busy=false, simTimer=null;
const $=id=>document.getElementById(id);

function recalcGears(){
  let f=$('cfgForm');
  let diff=parseFloat(f.elements['diffRatio'].value)||3.73;
  let tire=parseFloat(f.elements['tireCircM'].value)||2.52;
  let k=(diff*1000)/(tire*60);
  for(let i=0;i<6;i++){
    let r=parseFloat(f.elements['gr'+i].value)||1.0;
    let mid=r*k;
    f.elements['gmin'+i].value=(mid*0.84).toFixed(1);
    f.elements['gmax'+i].value=(mid*1.16).toFixed(1);
  }
}

function updLabels(){
  $('v_volts').textContent=parseFloat($('s_volts').value).toFixed(2)+' V';
  $('v_ldr').textContent=$('s_ldr').value;
  $('v_rpm').textContent=$('s_rpm').value+' RPM';
  $('v_speed').textContent=$('s_speed').value+' km/h';
  $('v_pedal').textContent=$('s_pedal').value+' %';
  $('v_fuel').textContent=$('s_fuel').value+' %';
  let a=parseInt($('s_adv').value,10);
  $('v_adv').textContent=(a>=0?'+':'')+a+' deg';
}
function updSl(){
  updLabels();
  clearTimeout(simTimer);
  simTimer=setTimeout(sendSimNow, 120);
}
function applySimUI(s){
  $('simToggle').checked=!!s.enabled;
  $('simPanel').classList.toggle('hidden', !s.enabled);
  $('s_running').checked=!!s.engineRunning;
  $('s_key').checked=!!s.keyInIgnition;
  $('s_neutral').checked=!!s.neutralOn;
  $('s_park').checked=!!s.parkBrakeOn;
  $('s_door').checked=!!s.doorOpen;
  $('s_blink').checked=!!s.blinkerOn;
  $('s_perf').checked=!!s.perfMode;
  $('s_pcfound').checked=!!s.pcFound;
  $('s_obd').checked=!!s.obdConnected;
  $('s_obdsig').checked=!!s.obdSignal;
  $('s_autofire').checked=!!s.autoFireOnCrank;
  $('s_screen').value=s.screenOverride;
  $('s_volts').value=s.volts;
  $('s_ldr').value=s.ldrRaw;
  $('s_rpm').value=s.rpm;
  $('s_speed').value=s.speedKmh;
  $('s_pedal').value=s.pedalPct;
  $('s_fuel').value=s.fuelPct;
  $('s_adv').value=s.timingAdvDeg;
  updLabels();
}
async function toggleLiveTest(on){
  let fd=new URLSearchParams({enabled:on?1:0});
  let r=await fetch('/api/livetest',{method:'POST',body:fd});
  let d=await r.json();
  $('liveTestToggle').checked=!!d.liveTest;
  let f=$('cfgForm');
  if(f.elements['liveTestMode']) f.elements['liveTestMode'].value=d.liveTest?'1':'0';
  poll();
}
async function loadSim(){
  try{ let r=await fetch('/api/sim'); applySimUI(await r.json()); }catch(e){}
}
async function toggleSim(on){
  let fd=new URLSearchParams({enabled:on?1:0});
  let r=await fetch('/api/sim',{method:'POST',body:fd});
  applySimUI(await r.json());
  poll();
}
async function sendSimNow(){
  if(!$('simToggle').checked) return;
  let fd=new URLSearchParams({
    enabled:1,
    engineRunning:$('s_running').checked?1:0,
    keyInIgnition:$('s_key').checked?1:0,
    neutralOn:$('s_neutral').checked?1:0,
    parkBrakeOn:$('s_park').checked?1:0,
    doorOpen:$('s_door').checked?1:0,
    blinkerOn:$('s_blink').checked?1:0,
    perfMode:$('s_perf').checked?1:0,
    pcFound:$('s_pcfound').checked?1:0,
    obdConnected:$('s_obd').checked?1:0,
    obdSignal:$('s_obdsig').checked?1:0,
    autoFireOnCrank:$('s_autofire').checked?1:0,
    screenOverride:$('s_screen').value,
    volts:$('s_volts').value,
    ldrRaw:$('s_ldr').value,
    rpm:$('s_rpm').value,
    speedKmh:$('s_speed').value,
    pedalPct:$('s_pedal').value,
    fuelPct:$('s_fuel').value,
    timingAdvDeg:$('s_adv').value
  });
  try{ await fetch('/api/sim',{method:'POST',body:fd}); }catch(e){}
}
async function simPreset(p){
  let fd=new URLSearchParams({preset:p});
  let r=await fetch('/api/sim',{method:'POST',body:fd});
  applySimUI(await r.json());
  poll();
}
async function simAct(a){
  let fd=new URLSearchParams({action:a});
  await fetch('/api/sim',{method:'POST',body:fd});
  poll();
}
async function poll(){
  if(busy) return; busy=true;
  try{
    let r=await fetch('/api/status'); let d=await r.json();
    $('liveTestToggle').checked=!!d.liveTest;
    let rlyTag=d.sim?' [LOCKED]':'';
    let obdTxt=d.obdInit?('OK '+d.obdHz.toFixed(1)+'Hz ('+d.obdMs+'ms)'):(d.obdConn?'INIT...':'DISCONNECTED');
    let pcTxt=d.pcFound?('FOUND '+d.pcRssi+'dBm'):(d.pcScan?'SCANNING...':'NOT FOUND');
    $('stats').innerHTML=`
      <div class="stat"><small>Mode (Boot #${d.boot})</small><b>${d.mode}${d.sim?' [SIM]':''}${d.liveTest?' [LIVE]':''}</b></div>
      <div class="stat"><small>Battery (Raw ${d.rawMv}mV)</small><b>${d.volts.toFixed(2)} V</b></div>
      <div class="stat"><small>OBD-II Link / Rate</small><b>${obdTxt}</b></div>
      <div class="stat"><small>ProCharger Wi-Fi / Perf</small><b>${pcTxt} | ${d.pcActive?'ON':'OFF'}</b></div>
      <div class="stat"><small>Neutral (G4) / Park (G9)</small><b>${d.neutral?'NEUTRAL':'IN GEAR'} / ${d.parkBrake?'SET':'OFF'}</b></div>
      <div class="stat"><small>Door / Blinker / Lock</small><b>${d.door?'OPEN':'CLSD'} / ${d.blink?'ON':'OFF'} / ${d.lock?'HI':'LO'}</b></div>
      <div class="stat"><small>RLY1 IGN / RLY2 ST${rlyTag}</small><b>${d.rly1?'ON':'OFF'} / ${d.rly2?'ON':'OFF'}</b></div>
      <div class="stat"><small>Gear / Live RPM/kmh</small><b>G:${d.gear} | R/S:${d.rpmPerKmh.toFixed(1)}</b></div>
      <div class="stat"><small>RPM / Speed / Est HP</small><b>${d.rpm.toFixed(0)} | ${d.speed.toFixed(0)}km/h | ${d.hp.toFixed(0)}HP</b></div>
      <div class="stat"><small>LDR / Econ / Heap</small><b>${d.ldr}(${d.day?'D':'N'}) | ${d.avgL100.toFixed(1)}L | ${d.heap}B</b></div>`;
  }catch(e){}
  busy=false;
}
async function loadCfg(){
  try{
    let r=await fetch('/api/config'); let c=await r.json();
    let f=$('cfgForm');
    for(let k in c){ if(f.elements[k]) f.elements[k].value=c[k]; }
    $('liveTestToggle').checked=!!parseInt(c.liveTestMode,10);
  }catch(e){}
}
async function saveCfg(e){
  e.preventDefault();
  let fd=new URLSearchParams(new FormData(e.target));
  let r=await fetch('/api/config',{method:'POST',body:fd});
  alert(await r.text());
  loadCfg(); poll();
}
async function t(cmd){
  let r=await fetch('/api/test?cmd='+cmd,{method:'POST'});
  console.log(await r.text());
  poll();
}
loadCfg(); loadSim(); poll(); setInterval(poll,1500);
</script></body></html>
)rawliteral";

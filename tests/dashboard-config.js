"use strict";
const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");

const html = fs.readFileSync("dashboard/index.html", "utf8");
const configuration = fs.readFileSync("backup.conf", "utf8");

function extractFunction(name, next) {
  const start = html.indexOf("  function " + name + "(");
  const end = html.indexOf("  function " + next + "(", start);
  assert(start >= 0 && end > start,
    "Cannot find dashboard function " + name);
  return html.slice(start, end);
}

// Execute the actual dashboard functions rather than duplicating their
// regular expressions in the tests.
const context = {};
vm.createContext(context);
vm.runInContext(
  extractFunction("parseConfigurationValues", "usbOptions") +
  extractFunction("replaceKey", "saveConfiguration"),
  context,
  {filename: "dashboard-inline.js"}
);

const values = context.parseConfigurationValues(configuration);
assert.equal(values.backup_usb_device, "auto");
assert.equal(values.backup_debug_logs, "false");
assert.equal(values.backup_interval_seconds, "30");
assert.equal(values.backup_notifications, "all");
assert.equal(values.backup_notifications_in_game, "false");
assert.equal(values.backup_ps4_saves, "true");
assert.equal(values.backup_ps5_saves, "true");
assert.equal(values.backup_encrypted_saves, "true");
assert.equal(values.backup_ps4_trophies, "true");
assert.equal(values.backup_ps5_trophies, "true");
assert.equal(values.daily_snapshots_to_keep, "3");
assert.equal(values.max_title_size_mb, "4096");

const unchanged = context.replaceKey(configuration,
  "backup_usb_device", "auto");
assert.equal(unchanged, configuration);

const moved = context.replaceKey(configuration,
  "backup_usb_device", "/mnt/usb1");
assert.equal(moved,
  configuration.replace("backup_usb_device=auto",
                        "backup_usb_device=/mnt/usb1"));
assert.equal(context.parseConfigurationValues(moved).backup_usb_device,
  "/mnt/usb1");
assert.equal(context.parseConfigurationValues(moved).backup_ps5_saves,
  "true");

const custom = "# Custom source\n/data/my-emulator/saves/\n" +
  "backup_usb_device=auto\nmax_title_size_mb=2048\n";
const changed = context.replaceKey(custom, "backup_usb_device", "/mnt/usb2");
assert.equal(changed,
  "# Custom source\n/data/my-emulator/saves/\n" +
  "backup_usb_device=/mnt/usb2\nmax_title_size_mb=2048\n");

// Reject accidental regressions that submit an uninitialised form.
assert.match(html, /name="max_title_size_mb"[^>]*\brequired\b/);
assert.match(html, /if\(!form\.checkValidity\(\)\)/);


/* Test the actual busy-state logic for both backup checks and USB transfers,
 * including an already-open Settings tab and a paired browser. */
const preferenceControls = [{disabled: false}, {disabled: false}];
const pairControls = [{disabled: false}, {disabled: false}];
const sections = {
  settings: {hidden: false}, overview: {hidden: true},
  preferences: {querySelectorAll: () => preferenceControls},
  pairForm: {querySelectorAll: () => pairControls},
  rawConfig: {disabled: false},
  saveRaw: {disabled: false},
  requestPair: {disabled: false}
};
function tab(name, pressed) {
  return {
    disabled: false,
    attrs: {"data-tab": name, "aria-pressed": pressed},
    getAttribute(key) { return this.attrs[key]; },
    setAttribute(key, value) { this.attrs[key] = value; }
  };
}
const overviewTab = tab("overview", "false");
const settingsTab = tab("settings", "true");
context.byId = id => sections[id];
context.document = {
  querySelector(selector) {
    assert.equal(selector, 'nav button[data-tab="settings"]');
    return settingsTab;
  },
  querySelectorAll(selector) {
    assert.equal(selector, "nav button");
    return [overviewTab, settingsTab];
  }
};
context.sessionToken="";
context.settingsBusy=false;
vm.runInContext(
  extractFunction("syncBusyEditing", "status"),
  context, {filename: "dashboard-tabs.js"}
);
context.syncBusyEditing(true);
assert.equal(settingsTab.disabled, true);
assert.equal(sections.settings.hidden, true);
assert.equal(sections.overview.hidden, false);
assert.equal(settingsTab.getAttribute("aria-pressed"), "false");
assert.equal(overviewTab.getAttribute("aria-pressed"), "true");
assert.ok(preferenceControls.every(control => control.disabled));
assert.ok(pairControls.every(control => control.disabled));
assert.equal(sections.rawConfig.disabled, true);
assert.equal(sections.saveRaw.disabled, true);
assert.equal(sections.requestPair.disabled, true);
context.syncBusyEditing(false);
assert.equal(settingsTab.disabled, false);
assert.ok(preferenceControls.every(control => !control.disabled));
assert.ok(pairControls.every(control => !control.disabled));
assert.equal(sections.rawConfig.disabled, false);
assert.equal(sections.saveRaw.disabled, false);
assert.equal(sections.requestPair.disabled, false);
context.sessionToken="paired-browser";
context.syncBusyEditing(false);
assert.equal(sections.requestPair.disabled, true, "pairing remains independent");
context.sessionToken="";
sections.settings.hidden=false;
sections.overview.hidden=true;
context.syncBusyEditing(true); /* Same lock for USB transfer. */
assert.equal(settingsTab.disabled, true);
context.syncBusyEditing(false);
assert.match(html, /if\(button\.disabled\)return;/);
assert.match(html, /busy=!!\(x\.usbMoving \|\| x\.running\)/);
assert.match(html, /Backup in progress\. You can view the dashboard and logs; Settings is temporarily disabled\./);
assert.match(html, /USB backup transfer in progress/);
assert.match(html, /setInterval\(status,3000\)/);
console.log("PASS Settings lock during backup checks and USB transfers");

/* The editing indicator belongs to this page's token, not a global console
 * flag. Another browser starts locked and can authorize independently. */
const editorNodes={
  requestPair:{disabled:false,textContent:"Unlock settings"},
  pairForm:{hidden:false},settingsForm:{hidden:true},advanced:{hidden:true}
};
context.byId = id => editorNodes[id];
context.settingsBusy = false;
vm.runInContext(extractFunction("setEditingState","verifyEditorSession"),context,
  {filename:"dashboard-editor-state.js"});
context.setEditingState(true);
assert.equal(editorNodes.requestPair.disabled,true);
assert.equal(editorNodes.requestPair.textContent,"Settings unlocked");
assert.equal(editorNodes.pairForm.hidden,true);
assert.equal(editorNodes.settingsForm.hidden,false);
assert.equal(editorNodes.advanced.hidden,false);
context.setEditingState(false);
assert.equal(editorNodes.requestPair.disabled,false);
assert.equal(editorNodes.requestPair.textContent,"Unlock settings");
assert.equal(editorNodes.pairForm.hidden,true);
assert.equal(editorNodes.settingsForm.hidden,true);
assert.equal(editorNodes.advanced.hidden,true);
assert.match(html,/if\(sessionToken\)\{\s*text\("pairMessage","Settings unlocked in this browser\."\)/);
assert.match(html,/post\("\/api\/session","",\{"X-PS5Save-Session":checked\}\)/);
assert.match(html,/error\.status!==403/);
console.log("PASS editing button state and browser-local token validation");

vm.runInContext(extractFunction("size","date")+extractFunction("lines","line")+
  extractFunction("activityEntries","activityDate"),context);
const row=(kind,bytes,copied,failed,skipped,snapshot)=>["2026-12-05 18:16 UTC",kind,bytes,copied,failed,skipped,snapshot].join("\t");
const entries=context.activityEntries([
  row("success",123,2,0,0,0),row("deferred",0,0,0,0,0),
  row("success",0,0,0,0,0),row("success",0,0,0,0,1),
  row("error",0,0,1,0,0),row("error",0,0,1,0,0),
  row("partial",100,1,0,1,0),row("deferred",100,1,0,0,0),
  "bad input"
].join("\n"));
assert.equal(entries.length,5);
assert.equal(entries[0].label,"Backup completed");
assert.match(entries[0].detail,/waiting for the game/);
assert.equal(entries[1].label,"Backup partially completed");
assert.equal(entries[2].label,"Backup needs attention");
assert.equal(entries[2].count,2);
assert.equal(entries[3].label,"Daily snapshot created");
assert.equal(entries[4].label,"Backup completed");
assert.match(html, /id="payloadVersion"[^]*?id="checkUpdate"/);
assert.match(html,/<h2>PS5Save\+ updates<\/h2>/);
assert.doesNotMatch(html,/<h2>Software updates<\/h2>/);
assert.match(html,/Never updates PS5 system software/);
assert.match(html,/historyExpanded\?25:5/);
assert.match(html,/updateAction\("\/api\/update","","Checking for updates…"/);
console.log("PASS concise activity, legacy filtering, grouped failures and compact update button");

vm.runInContext(extractFunction("frequency","status"),context);
assert.equal(context.frequency(30),"Every 30 seconds");
assert.equal(context.frequency(60),"Every 1 minute");
assert.equal(context.frequency(3600),"Every 1 hour");
assert.equal(context.frequency(0),"—");
const healthy={usbOnline:true,hasRun:true,copied:0,failed:0,skipped:0};
assert.equal(context.backupPresentation(healthy).label,"Active");
assert.equal(context.backupPresentation({...healthy,backupsPaused:true}).label,"Paused");
assert.equal(context.backupPresentation({...healthy,backupsPaused:true,running:true}).label,"Pausing");
assert.equal(context.backupPresentation({...healthy,usbOnline:false}).label,"USB unavailable");
assert.equal(context.backupPresentation({...healthy,running:true,failed:1}).label,"Checking backups");
assert.equal(context.backupPresentation({...healthy,usbMoving:true}).label,"Transferring");
assert.equal(context.backupPresentation({...healthy,hasRun:false}).label,"Initializing");
assert.equal(context.backupPresentation({...healthy,snapshot:-1}).label,"Needs attention");
assert.equal(context.backupPresentation({...healthy,failed:1}).tone,"bad");
assert.equal(context.backupPresentation({...healthy,skipped:1}).tone,"warn");
assert.equal(context.backupPresentation({...healthy,deferred:true}).label,"Waiting for game");
assert.match(html,/<h2>Backup status<\/h2>/);
assert.doesNotMatch(html,/<h2>Latest pass<\/h2>/);
const logNodes={logs:{hidden:true,textContent:""},viewLogs:{textContent:"View logs",attrs:{},setAttribute(key,value){this.attrs[key]=value;}}};
const requests=[];
context.byId=id=>logNodes[id];
context.request=path=>{
  assert.equal(path,"/api/logs");
  return new Promise((resolve,reject)=>requests.push({resolve,reject}));
};
const logStart=html.indexOf("  var logRequest=0;");
const logEnd=html.indexOf('  byId("viewLogs").addEventListener',logStart);
assert.ok(logStart>=0&&logEnd>logStart);
vm.runInContext(html.slice(logStart,logEnd),context);
(async()=>{
  const first=context.toggleLogs();
  assert.equal(logNodes.logs.hidden,false);
  assert.equal(logNodes.viewLogs.textContent,"Close logs");
  assert.equal(logNodes.viewLogs.attrs["aria-expanded"],"true");
  await context.toggleLogs();
  assert.equal(logNodes.logs.hidden,true);
  assert.equal(logNodes.viewLogs.textContent,"View logs");
  assert.equal(logNodes.viewLogs.attrs["aria-expanded"],"false");
  assert.equal(requests.length,1,"closing does not fetch");
  const second=context.toggleLogs();
  requests[1].resolve({text:()=>Promise.resolve("new entries")});
  await second;
  requests[0].resolve({text:()=>Promise.resolve("stale entries")});
  await first;
  assert.equal(logNodes.logs.textContent,"new entries");
  await context.toggleLogs();
  const third=context.toggleLogs();
  requests[2].reject(Error("unavailable"));
  await third;
  assert.match(logNodes.logs.textContent,/Logs are unavailable/);
  assert.equal(logNodes.viewLogs.textContent,"Close logs");
  await context.toggleLogs();
  const fourth=context.toggleLogs();
  requests[3].resolve({text:()=>Promise.resolve("")});
  await fourth;
  assert.equal(logNodes.logs.textContent,"No log entries yet.");
  await context.toggleLogs();
  assert.equal(logNodes.logs.hidden,true);
  console.log("PASS backup status wording, frequency and accessible log toggle with stale-response protection");
})().catch(error=>{console.error(error);process.exitCode=1;});

/* Test the actual status/confirmation UI with fake HTTP and timers. */
const uc={};vm.createContext(uc);
const updateNodes={
  checkUpdate:{disabled:false,setAttribute(k,v){this[k]=v;}},
  installUpdate:{hidden:true,disabled:true,setAttribute(k,v){this[k]=v;}},
  updateStatus:{textContent:"",className:""}
};
uc.byId=id=>updateNodes[id];
let timerFn=null;
uc.setTimeout=fn=>{timerFn=fn;return 1;};
uc.clearTimeout=()=>{timerFn=null;};
let calls=[];
uc.post=(path,body)=>{calls.push({path,body});return Promise.resolve("OK");};
uc.status=()=>{};
const updateStart=html.indexOf("  var updateManual=");
const updateEnd=html.indexOf("  function frequency(",updateStart);
assert.ok(updateStart>=0&&updateEnd>updateStart);
vm.runInContext(html.slice(updateStart,updateEnd)+
  extractFunction("updateAction","checkForUpdates")+
  extractFunction("checkForUpdates","installOfferedUpdate")+
  html.slice(html.indexOf("  function installOfferedUpdate("),html.indexOf('  byId("checkUpdate").addEventListener("click",checkForUpdates)')),uc);
const offer={version:"v0.1.7-alpha",updateState:6,updateTag:"v0.1.8-alpha",updateMessage:"A new version is available."};
uc.displayUpdate(offer);
assert.equal(updateNodes.updateStatus.textContent,"v0.1.8-alpha available");
assert.equal(updateNodes.installUpdate.hidden,false);
assert.equal(timerFn,null,"offer remains visible");
assert.equal(calls.length,0,"displaying startup offer must not install");
assert.equal(updateNodes.installUpdate["aria-label"],"Update to v0.1.8-alpha");
(async()=>{
  await uc.checkForUpdates();
  assert.equal(calls.length,1);
  assert.equal(calls[0].path,"/api/update");
  assert.equal(calls[0].body,"");
  uc.displayUpdate(offer);
  assert.equal(calls.length,1,"checking does not approve");
  await uc.installOfferedUpdate();
  assert.equal(calls.length,2);
  assert.equal(calls[1].path,"/api/update/install");
  assert.equal(calls[1].body,"v0.1.8-alpha");
  uc.displayUpdate({...offer,updateState:7});
  assert.equal(updateNodes.installUpdate.hidden,true);
  assert.equal(updateNodes.checkUpdate.disabled,true);
  assert.equal(updateNodes.updateStatus.textContent,"Downloading update…");
  uc.displayUpdate({...offer,updateState:4,updateTag:""});
  assert.equal(updateNodes.updateStatus.textContent,"You're up to date.");
  assert.equal(updateNodes.installUpdate.hidden,true);
  assert.ok(timerFn);timerFn();
  assert.equal(updateNodes.updateStatus.textContent,"");
  uc.displayUpdate({...offer,autoInstallUpdates:false});
  assert.equal(updateNodes.checkUpdate.disabled,false);
  assert.equal(updateNodes.installUpdate.hidden,false);
  uc.displayUpdate({...offer,autoInstallUpdates:true});
  assert.equal(updateNodes.checkUpdate.disabled,false);
  assert.equal(updateNodes.installUpdate.hidden,false);
  assert.match(html,/role="status" aria-live="polite" aria-atomic="true"/);
  assert.doesNotMatch(html,/\.update-feedback\{[^}]*position\s*:\s*absolute/);
  assert.doesNotMatch(html,/\.update-feedback\{[^}]*box-shadow/);
  console.log("PASS inline update feedback, startup offer, explicit version-bound confirmation");
})().catch(error=>{console.error(error);process.exitCode=1;});

/* Exercise the new paused and import status labels. */
assert.equal(context.backupPresentation({...healthy,importState:1}).label,"Import available");
assert.equal(context.backupPresentation({...healthy,importState:3}).label,"Importing");
console.log("PASS paused backup, explicit import and manual offers independent of automatic install preference");

assert.match(html, /#overall::before\{[^}]*background:currentColor/);
assert.match(html, /id="backupSettings"[^]*?<input type="checkbox" id="backupToggle" disabled>Pause automatic backups/);
assert.match(html, /id="backupSettings"><h2>Preferences<\/h2>/);
assert.doesNotMatch(html, /<h2>Backup settings<\/h2>/);
assert.match(html, /restoring saves, managing backup files manually or troubleshooting/);
assert.match(html, /restarting the PS5 does not resume them/);
assert.doesNotMatch(html, /id="backupServiceSettings"|Enable automatic backups/);
assert.match(html, /pause\.checked=!!x\.backupsPaused/);
assert.match(html, /"backups="\+\(this\.checked\?"0":"1"\)/);
assert.match(html, /id="backupToggle"[^]*?id="settingsForm" hidden/);
assert.doesNotMatch(html, /<button[^>]*id="backupToggle"/);
assert.match(html, /pause\.disabled=controlPosting\|\|!sessionToken\|\|settingsBusy/);
assert.match(context.backupPresentation({...healthy,failed:1}).summary,/diagnostic logs/i);
assert.match(context.backupPresentation({...healthy,skipped:1}).summary,/diagnostic logs/i);
console.log("PASS compact status indicator and Settings-only backup control");

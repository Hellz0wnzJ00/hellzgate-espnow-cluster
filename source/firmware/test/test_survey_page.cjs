// Exercise the actual C-embedded Survey page, including mode changes and stale responses.
const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path'),vm=require('node:vm');
const source=fs.readFileSync(path.join(__dirname,'../main/web.c'),'utf8');
const block=source.slice(source.indexOf('static const char page[] ='),source.indexOf('\n\nstatic esp_err_t page_get'));
const html=block.match(/"(?:\\.|[^"\\])*"/g).map(s=>JSON.parse(s)).join('');
const script=html.match(/<script>([\s\S]*?)<\/script>/)[1];
const elements=new Map(),requests=[];let confirmed=true;
const el=id=>{if(!elements.has(id))elements.set(id,{textContent:'',innerHTML:'',className:'',disabled:false,hidden:false,value:''});return elements.get(id);};
const ctx=vm.createContext({document:{getElementById:el,createElement:()=>({textContent:'',innerHTML:''})},confirm:()=>confirmed,AbortSignal,setInterval(){},console,fetch:(url,options)=>new Promise((resolve,reject)=>requests.push({url,options,resolve,reject}))});
const status=(scan_mode=1)=>({scan_mode,session:{name:'test',running:false,on_card:false,seconds:0,records:0},counts:{},unique_tracker:{incomplete:false,pending:0,backend:'ram',dropped:0,errors:0},gnss:{fix:false,sats:0},card:{mounted:false,rows:0,saved:0,errors:0,free_mb:0},nodes:[{id:0,state:'up',link:'espnow',scan_applied:true,records:0,lost:0}],hotspot:true,fan:false,time:''});
const response=data=>({ok:true,json:async()=>data});
const flush=()=>new Promise(r=>setImmediate(r));
async function settle(action,mode){const change=requests.shift();change.resolve(response({mode:mode===2?'sense':'survey'}));await flush();assert.equal(requests[0].url,'/api/status');requests.shift().resolve(response(status(mode)));await action;return change;}
vm.runInContext(script,ctx,{filename:'web.c/Survey'});
(async()=>{
 assert.match(html,/id=sense-open href=\/sense hidden/);
 assert.match(html,/id=record-stop[^>]*>Stop recording/);
 assert.equal(requests[0].url,'/api/status');requests.shift().resolve(response(status()));await flush();
 assert.equal(el('sense-toggle').textContent,'Enable Sense');assert.equal(el('sense-open').hidden,true);assert.equal(el('record-start').disabled,false);
 confirmed=false;ctx.toggleSense();assert.equal(requests.length,0,'Cancelling must not send a mode request');confirmed=true;
 const enable=ctx.toggleSense();assert.equal(el('sense-toggle').disabled,true);ctx.toggleSense();assert.equal(requests.length,1,'Repeated click sends only one request');
 assert.equal(requests[0].url,'/api/mode?mode=sense');assert.equal(requests[0].options.method,'POST');assert.equal(requests[0].options.headers['X-HellzGate-Client'],'1');
 await settle(enable,2);
 assert.equal(el('sense-toggle').textContent,'Disable Sense');assert.equal(el('sense-open').hidden,false);assert.equal(el('mode-label').textContent,'Sense active');
 for(const id of ['sm','record-start','record-stop','hs'])assert.equal(el(id).disabled,true,id+' must not conflict with sensing');
 ctx.setscan();ctx.go('start');ctx.flip('hotspot');assert.equal(requests.length,0);
 // A pre-change poll cannot overwrite the successful Disable response.
 const old=ctx.tick(),oldRequest=requests.shift();const disable=ctx.toggleSense(),change=requests.shift();
 assert.equal(change.url,'/api/mode?mode=survey');change.resolve(response({mode:'survey'}));await disable;
 oldRequest.resolve(response(status(2)));await old;
 assert.equal(el('sense-toggle').textContent,'Enable Sense');assert.equal(el('sense-open').hidden,true);assert.match(el('mode-message').textContent,/recording stays stopped/);
 assert.equal(requests.length,0,'Disabling never starts a recording');
 const update=ctx.tick();requests.shift().resolve(response(status()));await update;
 // Preserve the distinct Survey Wi-Fi/BLE control.
 const scan=ctx.setscan();assert.equal(requests[0].url,'/api/scan?mode=wifi');requests.shift().resolve(response(status(0)));await flush();requests.shift().resolve(response(status(0)));await scan;
 assert.equal(el('sm').textContent,'Wi-Fi Only');
 const recording=status(0);recording.session.running=true;
 el('name').value='first run';el('preset').value='wardriving';
 const start=ctx.go('start');const startRequest=requests.shift();
 assert.equal(startRequest.url,'/api/start?name=first%20run&preset=wardriving');
 assert.equal(startRequest.options.headers['X-HellzGate-Client'],'1');
 startRequest.resolve(response(recording));await flush();requests.shift().resolve(response(recording));await start;
 assert.equal(el('record-start').disabled,true);assert.equal(el('record-pause').disabled,false);
 const paused=status(0);paused.session.running=true;paused.session.paused=true;
 const pause=ctx.go('pause');const pauseRequest=requests.shift();
 assert.equal(pauseRequest.url,'/api/pause?action=pause');
 pauseRequest.resolve(response(paused));await flush();requests.shift().resolve(response(paused));await pause;
 assert.equal(el('record-pause').textContent,'Resume recording');
 paused.session.card_fault=true;paused.card.file='/sd/HellzGate_test_2026-01-01_00_00_00.csv';
 const fault=ctx.tick();requests.shift().resolve(response(paused));await fault;
 assert.equal(el('record-pause').disabled,true);assert.equal(el('record-stop').disabled,false);
 assert.equal(el('download-csv').href,'/api/log.csv?file=HellzGate_test_2026-01-01_00_00_00.csv');
 // An ambiguous request failure plus failed refresh must not claim a known mode.
 const fail=ctx.toggleSense();requests.shift().reject(Error('Lost connection'));await flush();requests.shift().reject(Error('Offline'));await fail;
 assert.equal(el('mode-label').textContent,'Master unavailable');assert.equal(el('sense-toggle').disabled,true);assert.equal(el('sense-open').hidden,true);assert.match(el('mode-message').textContent,/Could not confirm/);
 const reconnect=ctx.tick();requests.shift().resolve(response(status(2)));await reconnect;
 assert.equal(el('sense-toggle').textContent,'Disable Sense');assert.equal(el('sense-toggle').disabled,false);
 console.log('Survey UI passed: enable/disable, separate link, cancel/double-click, recording isolation, scan control, stale polls, failed requests and reconnection. No hardware requests sent.');
})().catch(e=>{console.error(e);process.exitCode=1;});

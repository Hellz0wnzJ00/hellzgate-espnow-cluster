// Run the actual embedded UI script against a minimal DOM/network fixture.
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const vm=require('node:vm');
class Element {
  constructor(tag){this.tag=tag;this.children=[];this.textContent='';this.className='';this.style={};this.attributes={};this.classList={toggle(){}};}
  append(...items){this.children.push(...items);}
  replaceChildren(...items){this.children=items;}
  setAttribute(name,value){this.attributes[name]=value;}
}
const elements=new Map(),requests=[],saved=new Map([['hellzgate.sense.areas.v1','{"0":"Front door"}']]);let answer='Garage';
const context=vm.createContext({document:{getElementById(id){if(!elements.has(id))elements.set(id,new Element('div'));return elements.get(id);},createElement(tag){return new Element(tag);}},location:{search:''},URLSearchParams,localStorage:{getItem:k=>saved.get(k),setItem:(k,v)=>saved.set(k,v)},prompt:()=>answer,AbortSignal,console,confirm:()=>true,setInterval(){},fetch(url,options){return new Promise((resolve,reject)=>requests.push({url,options,resolve,reject}));}});
const html=fs.readFileSync(path.join(__dirname,'../main/sense_page.html'),'utf8');
const script=html.match(/<script>([\s\S]*?)<\/script>/)[1];
vm.runInContext(script,context,{filename:'sense_page.html'});
const state=(mode='sense',ready=true)=>({mode,nodes:[{id:0,state:ready?'motion':'waiting',ready,score:ready?.9:null,threshold:ready?.6:null,mode_applied:ready,accepted_pps:ready?100:0,occupancy:ready?.95:0,rssi:ready?-48:-128,age_ms:ready?200:null}]});
const response=data=>({ok:true,json:async()=>data});
const flush=()=>new Promise(resolve=>setImmediate(resolve));
const view=id=>vm.runInContext('cards.get('+id+')',context);
(async()=>{
  assert.equal(requests.length,1);
  requests.shift().resolve(response(state())); await flush();
  assert.match(elements.get('nodes').children[0].className,/motion/);
  assert.equal(elements.get('active-mode').textContent,'SENSE');
  assert.equal(view(0).room.textContent,'Front door');
  const firstCard=view(0).card;
  const multi=state();multi.nodes.push({...multi.nodes[0],id:1,state:'idle',score:.02},{...multi.nodes[0],id:2,state:'calibrating',ready:false,score:null});
  context.render(multi);
  assert.equal(view(0).state.textContent,'MOTION');assert.equal(view(1).state.textContent,'IDLE');assert.equal(view(2).state.textContent,'CALIBRATING');
  assert.equal(elements.get('summary').textContent,'1 sensing motion · 2/3 ready');
  context.renameNode(1);assert.equal(view(1).room.textContent,'Garage');assert.equal(JSON.parse(saved.get('hellzgate.sense.areas.v1'))['1'],'Garage');
  answer='<img src=x onerror=alert(1)>';context.renameNode(1);assert.equal(view(1).room.textContent,answer);
  assert.equal(view(0).card,firstCard,'Polling must preserve the card DOM and expanded details');
  // Expired or unacknowledged telemetry must never stay MOTION/IDLE.
  multi.nodes[0].age_ms=3000;multi.nodes[1].mode_applied=false;context.render(multi);
  assert.equal(view(0).state.textContent,'WAITING');assert.equal(view(1).state.textContent,'WAITING');assert.equal(view(0).metric.textContent,'—');
  context.render(state('sense',false));
  assert.equal(view(0).state.textContent,'WAITING');
  assert.equal(view(0).metric.textContent,'—');
  assert.equal(view(1).state.textContent,'OFFLINE','Missing nodes remain visible as offline');
  assert.match(view(0).last.textContent,/Last motion/);
  const offline=context.poll();requests.shift().reject(Error('offline'));await offline;
  assert.equal(elements.get('connection').textContent,'Master disconnected');
  assert.equal(elements.get('active-mode').textContent,'UNKNOWN');
  assert.equal(view(0).state.textContent,'UNAVAILABLE');assert.equal(view(0).metric.textContent,'—');
  // A slow old poll must not overwrite the acknowledged mode change.
  const old=context.poll(),oldRequest=requests.shift();
  const mode=context.choose('survey'),change=requests.shift();
  assert.equal(change.url,'/api/mode?mode=survey');
  assert.equal(change.options.headers['X-HellzGate-Client'],'1');
  assert.equal(change.options.method,'POST');
  change.resolve(response(state('survey',false)));await mode;
  oldRequest.resolve(response(state('sense',true)));await old;
  assert.equal(elements.get('active-mode').textContent,'SURVEY');
  const failed=context.choose('sense'),bad=requests.shift();
  bad.resolve({ok:false,text:async()=>'<untrusted error>'});await failed;
  assert.equal(elements.get('message').textContent,'<untrusted error>');
  assert.equal(elements.get('sense').disabled,false);
  const controls=state();controls.controls=true;controls.revision=42;
  controls.nodes=Array.from({length:20},(_,id)=>({...controls.nodes[0],id,boot:id+100,control:{request:0,status:'none'}}));context.render(controls);
  assert.equal(view(19).state.textContent,'MOTION');assert.equal(view(0).apply.disabled,false);
  view(0).slider.value='80';view(0).slider.oninput();context.render(controls);assert.equal(view(0).slider.value,'80');
  const control=context.nodeControl(0,'threshold'),sent=requests.shift();
  assert.equal(sent.url,'/api/sense/control?id=0&boot=100&action=threshold&value=2000');
  assert.equal(sent.options.headers['X-HellzGate-Client'],'1');
  assert.equal(view(1).apply.disabled,true);await context.nodeControl(1,'recalibrate');assert.equal(requests.length,0);
  controls.nodes[0].control={request:77,status:'pending',action:1};sent.resolve(response(controls));await control;
  assert.match(view(0).feedback.textContent,/Waiting/);assert.equal(view(0).apply.disabled,true);assert.equal(view(1).apply.disabled,false);
  controls.nodes[0].control.status='applied';controls.nodes[0].threshold=.2;context.render(controls);
  assert.match(view(0).feedback.textContent,/applied by this node/);assert.equal(view(0).apply.disabled,false);
  const calibration=context.nodeControl(1,'recalibrate'),cs=requests.shift();assert.match(cs.url,/id=1&boot=101&action=recalibrate/);
  controls.nodes[1].control={request:78,status:'calibrating',action:2};cs.resolve(response(controls));await calibration;
  assert.match(view(1).feedback.textContent,/Keep its area still/);assert.equal(view(0).calibrate.disabled,false);
  controls.nodes[1].control.status='failed';context.render(controls);assert.match(view(1).feedback.textContent,/failure/);
  context.render(controls,false);assert.equal(view(0).apply.disabled,true);
  controls.controls=false;context.render(controls);assert.equal(view(0).controls.hidden,true);
  console.log('sense page: independent node cards, area naming, stale/unready/offline display, disconnect, mode request and late-poll isolation passed (twenty-card/control fixtures only, not hardware capacity validation)');
})().catch(error=>{console.error(error);process.exitCode=1;});

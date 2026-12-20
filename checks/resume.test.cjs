'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const {EventEmitter}=require('node:events');
const {PassThrough}=require('node:stream');
const {setTimeout:delay}=require('node:timers/promises');
const {createScrcpy}=require('../scrcpy.cjs');

async function until(check){
 const untilTime=Date.now()+2500;
 while(!check()){if(Date.now()>untilTime)assert.fail('Timed out waiting for '+check);await delay(6);}
}
function createFixture(t,mode='wireless',profileFile){
 const state={serial:mode==='usb'?'PHONE123':'192.168.1.3:38415',hardware:'PHONE123',status:'device',locked:false,players:[],docks:[],time:0,frames:0};
 function spawn(file,args){
  const player=file.endsWith('scrcpy.exe');
  const proc=Object.assign(new EventEmitter(),{pid:100+state.players.length,args,stdin:new PassThrough(),stdout:new PassThrough(),stderr:new PassThrough(),
   finish(code){if(this.exitCode!=null)return;this.exitCode=code;this.emit('exit',code);},kill(){this.finish(1);}});
  if(player)state.players.push(proc);else state.docks.push(proc);
  return proc;
 }
 async function run(file,args){
  if(args[0]==='--scrcpy-close'){state.players.at(-1).finish(0);return '';}
  if(args[0]==='devices')return state.status?`${state.serial} ${state.status} transport_id:1`:'';
  if(args.includes('policy')){
   if(state.policyGate)await state.policyGate;
   return `KeyguardServiceDelegate\n  showing=${state.locked}\n  inputRestricted=${state.locked}\n`;
  }
  if(args.includes('getprop'))return {'ro.serialno':state.hardware,'ro.build.version.sdk':'35','persist.adb.wifi.guid':state.guid??'adb-PHONE123-original'}[args.at(-1)]||'';
  if(args.includes('size'))return 'Physical size: 1080x2400';
  throw Error('unexpected call '+args.join(' '));
 }
 const cp=createScrcpy('.',{profileFile,windows:true,have:()=>true,run,spawn,privateDaemon:false,endpoint:async()=>42300,
  now:()=>state.time+=1000,watchEvery:15,resumeEvery:15,slowProbe:30,firstFrame:()=>state.frames++});
 t.after(()=>cp.close());
 state.cp=cp;
 state.frame=()=>state.players.at(-1).stdout.write('INFO: Texture (D3D11VA): 1080x2400\n');
 state.start=async()=>{await cp.start({mode,res:'1080p',fps:60});state.frame();assert.equal(state.frames,1);};
 state.lock=async()=>{state.locked=true;await until(()=>cp.sessionState().paused);state.time+=600000;};
 return state;
}
for(const mode of ['usb','wireless'])test(mode+' long lock, unlock and resume with original settings',async t=>{
 const s=createFixture(t,mode);await s.start();await s.lock();await delay(45);assert.equal(s.players.length,1);
 s.locked=false;await until(()=>s.players.length===2);s.frame();assert.equal(s.frames,2);
 assert.equal(s.cp.sessionState().paused,false);assert.equal(s.docks.length,2);
 for(const arg of ['--max-fps=60','--max-size=1920'])assert.ok(s.players[1].args.includes(arg));
 s.players.at(-1).finish(0);await delay(65);assert.equal(s.cp.isActive(),false);assert.equal(s.players.length,2);
});
test('wireless comes back as the same mDNS device after an outage and four failed starts',async t=>{
 const s=createFixture(t);await s.start();s.status='';s.players[0].finish(2);await until(()=>s.cp.sessionState().paused);
 await delay(60);assert.equal(s.players.length,1);s.serial='adb-PHONE123-original._adb-tls-connect._tcp.';s.status='device';
 for(let n=2;n<=5;n++){await until(()=>s.players.length===n);s.players.at(-1).finish(1);}
 await until(()=>s.players.length===6);s.frame();assert.equal(s.frames,2);assert.equal(s.cp.sessionState().paused,false);
});
test('unlock with a rotated wireless port reuses the authorized device',async t=>{
 const s=createFixture(t);await s.start();await s.lock();
 s.serial='192.168.1.3:41235';s.locked=false;
 await until(()=>s.players.length===2);
 assert.ok(s.players[1].args.includes(s.serial));s.frame();assert.equal(s.frames,2);
});
test('a different wireless GUID on a rotated port cannot resume',async t=>{
 const s=createFixture(t);await s.start();await s.lock();
 s.serial='192.168.1.3:41235';s.guid='adb-PHONE123-other';s.locked=false;
 await until(()=>s.cp.sessionState().reason==='identity');assert.equal(s.players.length,1);
});
test('changed hardware does not resume even if the network endpoint matches',async t=>{
 const s=createFixture(t);await s.start();await s.lock();s.hardware='OTHER';s.locked=false;
 await until(()=>s.cp.sessionState().reason==='identity');await delay(65);assert.equal(s.players.length,1);
});
test('no automatic restart after revoked authorization or explicit stop',async t=>{
 for(const revoke of [true,false]){
  const s=createFixture(t);await s.start();await s.lock();if(revoke)s.status='unauthorized';else await s.cp.stop();
  await until(()=>!s.cp.isActive());s.status='device';s.locked=false;await delay(60);assert.equal(s.players.length,1);
 }
});
test('stop while an unlock check is in flight cancels that retry',async t=>{
 const s=createFixture(t);await s.start();await s.lock();
 const gate=Promise.withResolvers();s.policyGate=gate.promise;s.locked=false;
 await delay(55);await s.cp.stop();gate.resolve();await delay(80);
 assert.equal(s.players.length,1);assert.equal(s.cp.isActive(),false);
});
test('an interrupted unlock and a second lock resume only once on the original device',async t=>{
 const s=createFixture(t);await s.start();await s.lock();s.locked=false;
 await until(()=>s.players.length===2);s.locked=true;
 await until(()=>s.cp.sessionState().paused);await delay(40);assert.equal(s.players.length,2);
 s.locked=false;await until(()=>s.players.length===3);s.frame();
 assert.equal(s.frames,2);assert.equal(s.docks.length,2);assert.equal(s.cp.sessionState().paused,false);
});
test('transport errors resume but a normal close does not',async t=>{
 const s=createFixture(t);await s.start();s.players[0].stderr.write('ERROR: Device disconnected\n');
 s.players[0].finish(1);await until(()=>s.players.length===2);s.frame();
 s.players[1].finish(0);await delay(50);assert.equal(s.players.length,2);assert.equal(s.cp.isActive(),false);
});

for(const audio of ['phone','pc'])test('preserves '+audio+' audio after unlock',async t=>{
 const s=createFixture(t);
 await s.cp.start({mode:'wireless',res:'1080p',fps:60,audio});
 s.frame();await s.lock();s.locked=false;
 await until(()=>s.players.length===2);
 for(const {args} of s.players){
  assert.equal(args.includes('--no-audio'),audio==='phone');
  assert.equal(args.includes('--audio-source=output'),audio==='pc');
 }
});

test('remember only after first frame, restore settings by identity and honor stop and forget',async t=>{
 const fs=require('node:fs'),path=require('node:path');
 const dir=fs.mkdtempSync(path.join(require('node:os').tmpdir(),'cp-devices-'));
 const file=path.join(dir,'devices.json');
 t.after(()=>fs.rmSync(dir,{recursive:true,force:true}));
 const first=createFixture(t,'wireless',file);
 await first.cp.start({mode:'wireless',fps:120,res:'720p',audio:'pc',remember:true,auto:true});
 assert.equal(fs.existsSync(file),false);first.frame();
 await until(()=>fs.existsSync(file));
 assert.doesNotMatch(fs.readFileSync(file,'utf8'),/PHONE123|192\.168/);
 await first.cp.stop();
 const next=createFixture(t,'wireless',file);
 next.serial='192.168.1.250:45555';
 next.locked=true;assert.equal((await next.cp.connectSaved()).ok,false);
 next.locked=false;next.hardware='OTHER';assert.equal((await next.cp.connectSaved()).ok,false);
 next.hardware='PHONE123';assert.equal((await next.cp.connectSaved()).ok,true);
 assert.ok(next.players[0].args.includes('--max-fps=120'));assert.ok(next.players[0].args.includes('--audio-source=output'));
 next.frame();await next.cp.stop();assert.equal((await next.cp.connectSaved()).ok,false);
 const [profile]=(await next.cp.status()).profiles;
 next.cp.preference(profile.id,false);
 assert.equal((await next.cp.status()).profiles[0].auto,false);
 next.cp.forget(profile.id);assert.deepEqual((await next.cp.status()).profiles,[]);
});
test('saved device cannot start after cancellation during identity checks',async t=>{
 const s=createFixture(t);
 await s.cp.start({mode:'wireless',fps:60,res:'1080p',remember:true,auto:true});
 s.frame();await s.cp.stop();
 const [profile]=(await s.cp.status()).profiles;
 const gate=Promise.withResolvers();s.policyGate=gate.promise;
 const pending=s.cp.connectSaved(profile.id);await delay(15);await s.cp.stop();gate.resolve();
 assert.equal((await pending).ok,false);assert.equal(s.players.length,1);
});

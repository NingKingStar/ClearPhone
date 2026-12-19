'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const {once}=require('node:events');
const tls=require('node:tls'),dgram=require('node:dgram'),crypto=require('node:crypto');
const {setTimeout:delay}=require('node:timers/promises');
const {startReverse,DISCOVERY_PORT,checkId}=require('../reverse-lan.cjs');
const address='127.0.0.1',peer='127.0.0.2';
const id=()=>crypto.randomBytes(16).toString('hex');
async function setup(t,discover=true){
 const r=await startReverse(address,{discover,networkInterfaces:()=>[{name:'test',address,netmask:'255.255.255.0'}],
  isPrivate:s=>/^127\.0\.0\.\d+$/.test(s),onControl:async()=>{},onClose:()=>{},note:()=>{},ttl:10000});
 t.after(()=>r.close());
 const [,host,port,pin,token]=r.code.split('|');return {r,host,port:Number(port),pin,token};
}
async function offer(t,f){
 const u=dgram.createSocket('udp4');t.after(()=>{try{u.close();}catch{}});
 await new Promise(resolve=>u.bind(0,peer,resolve));
 const nonce=id(), query=Buffer.from('CP-DISCOVER-1|'+nonce);
 const received=once(u,'message');u.send(query,DISCOVERY_PORT,address);
 const [msg,from]=await Promise.race([received,delay(1500).then(()=>{throw Error('discovery timed out');})]);
 assert.equal(from.port,DISCOVERY_PORT);
 const d=JSON.parse(msg);assert.equal(d.nonce,nonce);assert.equal(d.address,address);assert.equal(d.pin,f.pin);
 assert.equal(d.port,f.port);assert.equal(d.type,'CP-OFFER-1');
 assert.equal(Object.hasOwn(d,'token'),false);assert.ok(!msg.toString().includes(f.token));return d;
}
async function dial(t,f,d,localAddress=peer){
 const s=tls.connect({host:f.host,port:f.port,localAddress,rejectUnauthorized:false});
 t.after(()=>s.destroy());s.on('error',()=>{});await once(s,'secureConnect');
 assert.equal(crypto.createHash('sha256').update(s.getPeerCertificate().raw).digest('hex'),f.pin);
 s.write(JSON.stringify(d)+'\n');return s;
}
function reply(s){
 return new Promise((resolve,reject)=>{
  let buf='';const timer=setTimeout(()=>{cleanup();reject(Error('reply timeout'));},2500);
  function cleanup(){clearTimeout(timer);s.off('data',read);s.off('close',close);}
  function close(){cleanup();resolve(null);}
  function read(b){buf+=b.toString();if(buf.includes('\n')){cleanup();resolve(JSON.parse(buf.split('\n')[0]));}}
  s.on('data',read);s.once('close',close);
 });
}
async function request(t,f){
 const requestId=id(),s=await dial(t,f,{role:'discover',id:requestId,name:'Android test'});
 const result=reply(s);
 for(let i=0;i<50&&!f.r.discoveryState().request;i++)await delay(10);
 assert.equal(f.r.discoveryState().request?.id,requestId);
 assert.equal(f.r.discoveryState().request.check,checkId(f.pin,requestId));
 return {s,requestId,result};
}
test('nearby offer has no secret; explicit approval grants a new peer-bound token',async t=>{
 const f=await setup(t);await offer(t,f);
 const a=await request(t,f);
 assert.equal(f.r.answer(true,id()),false);
 assert.equal(f.r.discoveryState().approved,false);
 assert.equal(f.r.answer(true,a.requestId),true);
 const d=await a.result;assert.equal(d.event,'approved');assert.match(d.token,/^[a-f0-9]{40}$/);assert.notEqual(d.token,f.token);
 assert.equal(f.r.discoveryState().available,false);
 const bad=await dial(t,f,{role:'control',token:d.token},'127.0.0.3');assert.equal(await reply(bad),null);
 const good=await dial(t,f,{role:'control',token:d.token});assert.equal((await reply(good)).event,'accepted');
});
test('denial does not grant a token and allows the next request',async t=>{
 const f=await setup(t);const a=await request(t,f);
 assert.equal(f.r.answer(false,a.requestId),true);
 assert.deepEqual(await a.result,{event:'rejected'});
 assert.equal(f.r.discoveryState().approved,false);assert.equal(f.r.discoveryState().available,true);
 const b=await request(t,f);assert.equal(f.r.answer(false,b.requestId),true);await b.result;
});
test('legacy CP03R remains available without discovery',async t=>{
 const f=await setup(t,false);
 assert.equal(f.r.discoveryState().available,false);
 const bad=await dial(t,f,{role:'discover',id:id(),name:'Android test'});assert.equal((await reply(bad)).event,'rejected');
 const s=await dial(t,f,{role:'control',token:f.token});assert.equal((await reply(s)).event,'accepted');
});
test('cancelling waiting invalidates the pending request',async t=>{
 const f=await setup(t);const a=await request(t,f);
 f.r.close();assert.equal(await a.result,null);assert.equal(f.r.answer(true,a.requestId),false);
});

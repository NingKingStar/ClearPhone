'use strict';
const {test}=require('node:test');
const assert=require('node:assert/strict');
const html=require('node:fs').readFileSync(require('node:path').join(__dirname,'../index.html'),'utf8');
const reader=require('node:vm').runInNewContext(html.slice(html.indexOf('function packetReader('),html.indexOf('async function read(ab'))+';packetReader');
test('video, heartbeat and PCM packets survive splits and coalescing',()=>{
 const bodies=[13,973,180001,14].map((size,i)=>Buffer.alloc(size,i));
 const stream=Buffer.concat(bodies.flatMap(b=>{
  const prefix=Buffer.alloc(4);prefix.writeUInt32BE(b.length);return [prefix,b];
 }));
 for(const step of [1,3,4096,stream.length]){
  const seen=[],feed=reader(b=>seen.push(Buffer.from(b)));
  for(let i=0;i<stream.length;i+=step)feed(stream.subarray(i,i+step));
  assert.deepEqual(seen,bodies);
 }
});
test('rejects short and oversized packets before allocating the body',()=>{
 for(const size of [0,12,8388609,4294967295]){
  const prefix=Buffer.alloc(4);prefix.writeUInt32BE(size);
  assert.throws(()=>reader(()=>{})(prefix),/CP-VIDEO-FORMAT/);
 }
});

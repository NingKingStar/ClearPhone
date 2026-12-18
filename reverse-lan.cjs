'use strict';
const os=require('node:os'),tls=require('node:tls'),crypto=require('node:crypto');
const iv=s=>{if(typeof s!=='string'||!/^\d{1,3}(\.\d{1,3}){3}$/.test(s))return null;const n=s.split('.').map(Number);return n.every((x,i)=>x<256&&String(x)===s.split('.')[i])?n.reduce((a,b)=>(a*256+b)>>>0,0):null;};
const privateIP=s=>{const n=iv(s);return n!==null&&((n>>>24)===10||(n>>>20)===0xac1||(n>>>16)===0xc0a8);};
function interfaces(){
 try{
 return Object.entries(os.networkInterfaces()).flatMap(([name,list])=>list.filter(x=>x.family==='IPv4'&&!x.internal&&privateIP(x.address)&&iv(x.netmask)!==null&&x.cidr&&+x.cidr.split('/')[1]>=8&&+x.cidr.split('/')[1]<=30).map(x=>({name,address:x.address,netmask:x.netmask}))).filter((x,i,a)=>a.filter(y=>y.address===x.address).length===1);
 }catch{return [];}
}
const der=(tag,...chunks)=>{
 const b=Buffer.concat(chunks);
 let size=[b.length];
 if(b.length>=128){size=[];for(let n=b.length;n;n>>>=8)size.unshift(n&255);size.unshift(128|size.length);}
 return Buffer.concat([Buffer.from([tag,...size]),b]);
};
const h=s=>Buffer.from(s,'hex');
function identity(){
 const {privateKey,publicKey}=crypto.generateKeyPairSync('ec',{namedCurve:'prime256v1'});
 const alg=h('300a06082a8648ce3d040302');
 const name=der(48,der(49,der(48,h('0603550403'),der(12,Buffer.from('ClearPhone local')))));
 const time=t=>der(24,Buffer.from(new Date(t).toISOString().replace(/[-:]/g,'').replace('T','').replace(/\.\d+Z/,'Z')));
 const now=Date.now();
 const serial=crypto.randomBytes(16);serial[0]=(serial[0]&127)||1;
 const body=der(48,der(160,h('020102')),der(2,serial),alg,name,der(48,time(now-86400000),time(now+86400000)),name,publicKey.export({type:'spki',format:'der'}));
 const raw=der(48,body,alg,der(3,h('00'),crypto.sign('sha256',body,privateKey)));
 const cert=new crypto.X509Certificate(raw).toString();
 return {key:privateKey.export({type:'pkcs8',format:'pem'}),cert,pin:crypto.createHash('sha256').update(raw).digest('hex')};
}
function hello(s){
 return new Promise((resolve,reject)=>{
  let buf=Buffer.alloc(0);
  const timer=setTimeout(fail,3000);
  function clean(){clearTimeout(timer);s.off('readable',read);s.off('close',fail);}
  function fail(){clean();reject(Error('invalid greeting'));}
  function read(){
   let b;
   while((b=s.read())!==null){
    buf=Buffer.concat([buf,b]);const end=buf.indexOf(10);
    if(end>1024||(end<0&&buf.length>1024)){fail();return;}
    if(end>=0){
     clean();if(end+1<buf.length)s.unshift(buf.subarray(end+1));
     try{resolve(JSON.parse(buf.subarray(0,end).toString('utf8')));}catch{reject(Error('invalid greeting'));}
     return;
    }
   }
  }
  s.on('readable',read);s.once('close',fail);
 });
}
async function startReverse(address,{onControl,onClose,note,ttl=120000}){
 const iface=interfaces().find(i=>i.address===address);
 if(!iface)throw Error('请选择当前有效的专用 IPv4 网卡。');
 const {key,cert,pin}=identity(), token=crypto.randomBytes(20).toString('hex'), expected=Buffer.from(token,'hex');
 const mask=iv(iface.netmask), subnet=iv(address)&mask;
 let control=null,pending=null,closed=false,port,expiry,watch,connected=false;
 const localPeer=s=>privateIP(s.remoteAddress)&&(iv(s.remoteAddress)&mask)===subnet;
 const peers=new Set();
 function dispose(stage){
  if(closed)return;closed=true;clearTimeout(expiry);clearInterval(watch);server.close();
  if(pending)pending.finish(null);for(const s of peers)s.destroy();expected.fill(0);
  onClose(stage);
 }
 const server=tls.createServer({key,cert,minVersion:'TLSv1.2',handshakeTimeout:4000},async s=>{
  s.on('error',()=>s.destroy());
  if(closed||!localPeer(s)){s.destroy();return;}
  try{
   const d=await hello(s);
   if(closed||typeof d?.token!=='string'||!/^[a-f0-9]{40}$/.test(d.token)||!crypto.timingSafeEqual(expected,Buffer.from(d.token,'hex')))return s.destroy();
   if(d.role==='control'&&!control){
    control=s;clearTimeout(expiry);
    s.once('close',()=>dispose('closed'));
    note('control','CP-REVERSE-AUTH',port);
    const confirmation=onControl(s,port);
    s.write('{"event":"accepted"}\n');s.resume();
    await confirmation;connected=true;return;
   }
   if(d.role==='video'&&connected&&control?.remoteAddress===s.remoteAddress&&pending){
    s.write('{"event":"accepted"}\n');note('video','CP-REVERSE-AUTH',port);pending.finish(s);return;
   }
   s.destroy();
  }catch{s.destroy();}
 });
 server.on('connection',s=>{
  if(closed||peers.size>=6||!localPeer(s)){s.destroy();return;}
  peers.add(s);s.on('error',()=>s.destroy());s.once('close',()=>peers.delete(s));
 });
 await new Promise((resolve,reject)=>{server.once('error',reject);server.listen({host:address,port:0},resolve);});
 server.removeAllListeners('error');server.on('error',()=>dispose('closed'));
 port=server.address().port; const expiresAt=Date.now()+ttl;
 expiry=setTimeout(()=>dispose('expired'),ttl);expiry.unref();
 watch=setInterval(()=>{if(!interfaces().some(x=>x.name===iface.name&&x.address===address&&x.netmask===iface.netmask)){note('control','CP-REVERSE-NIC',port);dispose('interface-changed');}},2500);watch.unref();
 note('control','CP-REVERSE-WAITING',port);
 return {code:['CP03R',address,port,pin,token].join('|'),expiresAt,
  close:()=>dispose('closed'),
  video(send){
   if(!connected||closed||pending)return Promise.reject(Error('画面连接尚不可用。'));
   return new Promise((resolve,reject)=>{
    const finish=s=>{clearTimeout(timer);pending=null;if(s)resolve(s);else reject(Error('[CP-REVERSE-VIDEO] 手机未建立画面通道。'));};
    const timer=setTimeout(()=>finish(null),6500);
    pending={finish};if(!send())finish(null);
   });
  }};
}
module.exports={interfaces,startReverse,identity};

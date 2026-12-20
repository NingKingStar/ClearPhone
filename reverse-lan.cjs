'use strict';
const os=require('node:os'),tls=require('node:tls'),crypto=require('node:crypto'),dgram=require('node:dgram');
const DISCOVERY_PORT=47731;
const safeName=value=>String(value||'ClearPhone').replace(/[\p{Cc}\p{Cf}]/gu,'').trim().slice(0,64)||'ClearPhone';
const checkId=(pin,id)=>crypto.createHash('sha256').update(pin+':'+id).digest('hex').slice(0,12).toUpperCase().match(/.{4}/g).join(' ');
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
function verifiedPhone(d,pin){
 if(typeof d.identity!=='string'||typeof d.signature!=='string')return '';
 try{
  const key=crypto.createPublicKey({key:Buffer.from(d.identity,'base64'),type:'spki',format:'der'});
  if(key.asymmetricKeyType!=='ec'||key.asymmetricKeyDetails.namedCurve!=='prime256v1')return '';
  const message=Buffer.from('ClearPhone-nearby-v1|'+pin+'|'+d.id);
  if(!crypto.verify('sha256',message,key,Buffer.from(d.signature,'base64')))return '';
  return crypto.createHash('sha256').update(key.export({type:'spki',format:'der'})).digest('hex');
 }catch{return '';}
}
async function startReverse(address,{trusted,canApprove=()=>true,onControl,onClose,onPause=()=>false,resumeMs=90000,note,ttl=120000,discover=false,networkInterfaces=interfaces,isPrivate=privateIP}){
 const iface=networkInterfaces().find(i=>i.address===address);
 if(!iface)throw Error('请选择当前有效的专用 IPv4 网卡。');
 const {key,cert,pin}=identity(), token=crypto.randomBytes(20).toString('hex'), expected=Buffer.from(token,'hex');
 const mask=iv(iface.netmask), subnet=iv(address)&mask;
 let resumeKey=null,originalPeer=null,resumeUntil=0;
 let control=null,pending=null,closed=false,port,expiry,watch,connected=false;
 let udp=null,available=false,request=null,grant=null,controlToken=null;
 const computer=safeName(os.hostname());
 function stopDiscovery(){available=false;if(udp){try{udp.close();}catch{}udp=null;}}
 function answer(allow,id,remember=false){
  if(!request||request.id!==id||closed||control||grant)return false;
  const r=request;request=null;clearTimeout(r.timer);
  if(r.socket.destroyed)return false;
  if(!allow){r.socket.end('{"event":"rejected"}\n');return true;}
  // A new token is only delivered over the pinned TLS connection after local approval.
  if(remember&&r.identity&&trusted){
   try{trusted.remember({id:r.identity,mode:'lan',name:r.name});}catch{r.socket.end('{"event":"rejected"}\n');return false;}
  }
  grant={token:crypto.randomBytes(20).toString('hex'),peer:r.peer,identity:r.identity};
  r.socket.end(JSON.stringify({event:'approved',token:grant.token})+'\n');
  stopDiscovery();
  return true;
 }
 const localPeer=s=>isPrivate(s.remoteAddress)&&(iv(s.remoteAddress)&mask)===subnet;
 const peers=new Set();
 function dispose(stage){
  if(closed)return;closed=true;clearTimeout(expiry);clearInterval(watch);server.close();stopDiscovery();if(request){clearTimeout(request.timer);request.socket.destroy();request=null;}grant=null;controlToken=null;resumeKey=null;
  if(pending)pending.finish(null);for(const s of peers)s.destroy();expected.fill(0);
  onClose(stage);
 }
 const server=tls.createServer({key,cert,minVersion:'TLSv1.2',handshakeTimeout:4000},async s=>{
  s.on('error',()=>s.destroy());
  if(closed||!localPeer(s)){s.destroy();return;}
  try{
   const d=await hello(s);
   if(closed)return s.destroy();
   if(d?.role==='discover'){
    if(!available||control||request||grant||typeof d.id!=='string'||!/^[a-f0-9]{32}$/.test(d.id)||typeof d.name!=='string'||d.name.length>64)return s.end('{"event":"rejected"}\n');
    const r={identity:verifiedPhone(d,pin),id:d.id,name:safeName(d.name),peer:s.remoteAddress,check:checkId(pin,d.id),socket:s};
    request=r;r.timer=setTimeout(()=>answer(false,r.id),30000);
    if(r.identity&&trusted?.find(r.identity)&&canApprove()){answer(true,r.id);return;}
    s.once('close',()=>{if(request===r){clearTimeout(r.timer);request=null;}});
    // Do not keep reading unsolicited traffic while waiting for local confirmation.
    s.once('readable',()=>s.destroy());
    return;
   }
   if(typeof d?.token!=='string'||!/^[a-f0-9]{40}$/.test(d.token))return s.destroy();
   const candidate=Buffer.from(d.token,'hex');
   const valid=grant?grant.peer===s.remoteAddress&&crypto.timingSafeEqual(Buffer.from(grant.token,'hex'),candidate):crypto.timingSafeEqual(expected,candidate);
   if(!valid)return s.destroy();
   if(d.role==='control'){
    const proof=typeof d.resume==='string'&&/^[a-f0-9]{40}$/.test(d.resume)?Buffer.from(d.resume,'hex'):null;
    if(control||resumeUntil){
     if(!resumeKey||!proof||originalPeer!==s.remoteAddress||!crypto.timingSafeEqual(resumeKey,proof))return s.destroy();
     // Wi-Fi may discard the phone's TCP state without notifying the PC.
     if(control){
      if(!connected||!onPause(control))return s.destroy();
      connected=false;control.destroy();
      if(pending)pending.finish(null);
     }else if(Date.now()>=resumeUntil)return s.destroy();
     resumeUntil=0;
    }else{resumeKey=proof;originalPeer=s.remoteAddress;}
    control=s;controlToken=d.token;clearTimeout(expiry);stopDiscovery();if(request){clearTimeout(request.timer);request.socket.destroy();request=null;}
    s.once('close',()=>{
     if(closed||control!==s)return;
     if(!connected||!resumeKey||!onPause(s))return dispose('closed');
     connected=false;control=null;
     if(pending)pending.finish(null);
     resumeUntil=Date.now()+resumeMs;
     expiry=setTimeout(()=>dispose('resume-expired'),resumeMs);expiry.unref();
    });
    note('control','CP-REVERSE-AUTH',port);
    const confirmation=onControl(s,port);
    s.write('{"event":"accepted"}\n');s.resume();
    await confirmation;if(!closed&&control===s)connected=true;return;
   }
   if(d.role==='video'&&connected&&controlToken===d.token&&control?.remoteAddress===s.remoteAddress&&pending){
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
 watch=setInterval(()=>{if(!networkInterfaces().some(x=>x.name===iface.name&&x.address===address&&x.netmask===iface.netmask)){note('control','CP-REVERSE-NIC',port);dispose('interface-changed');}},2500);watch.unref();
 if(discover){
  // Broadcast reaches a wildcard UDP listener, but only peers on the selected
  // private subnet receive a response. The listener never returns a token.
  udp=dgram.createSocket('udp4');let budget=0,last=0;
  udp.on('message',(msg,peer)=>{
   if(!available||closed||control||request||grant||!localPeer({remoteAddress:peer.address})||peer.address===address||msg.length>64)return;
   const m=/^CP-DISCOVER-1\|([a-f0-9]{32})$/.exec(msg.toString('ascii'));if(!m)return;
   const now=Date.now();if(now-last>=1000){last=now;budget=0;}if(++budget>20)return;
   const response=Buffer.from(JSON.stringify({type:'CP-OFFER-1',nonce:m[1],name:computer,address,port,pin}));
   udp?.send(response,peer.port,peer.address,()=>{});
  });
  await new Promise(resolve=>{
   const u=udp;
   u.once('error',()=>{stopDiscovery();resolve();});
   u.bind(DISCOVERY_PORT,'0.0.0.0',()=>{if(!closed&&udp===u)available=true;resolve();});
  });
 }
 note('control','CP-REVERSE-WAITING',port);
 return {code:['CP03R',address,port,pin,token].join('|'),expiresAt,
  close:()=>dispose('closed'),
  preferences(){
   const record=grant&&trusted?.find(grant.identity);
   return record?.preferences;
  },
  savePreferences(changes){
   const record=grant&&trusted?.find(grant.identity);
   if(!record)return;
   const preferences={...record.preferences,...changes};
   if(JSON.stringify(preferences)!==JSON.stringify(record.preferences))trusted.remember({...record,preferences});
  },
  discoveryState:()=>({available,computer,approved:!!grant,request:request?{canRemember:!!request.identity,id:request.id,name:request.name,peer:request.peer,check:request.check}:null}),
  answer,
  video(send){
   if(!connected||closed||pending)return Promise.reject(Error('画面连接尚不可用。'));
   return new Promise((resolve,reject)=>{
    const finish=s=>{clearTimeout(timer);pending=null;if(s)resolve(s);else reject(Error('[CP-REVERSE-VIDEO] 手机未建立画面通道。'));};
    const timer=setTimeout(()=>finish(null),6500);
    pending={finish};if(!send())finish(null);
   });
  }};
}
module.exports={interfaces,startReverse,identity,DISCOVERY_PORT,checkId};

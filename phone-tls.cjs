'use strict';
const tls=require('node:tls'),crypto=require('node:crypto');
function ct(a,b){if(typeof a!=='string'||typeof b!=='string')return false;const x=Buffer.from(a),y=Buffer.from(b);return x.length===y.length&&crypto.timingSafeEqual(x,y);}
function privateHost(s){
 if(!/^(?:\d{1,3}\.){3}\d{1,3}$/.test(s))return false;
 const p=s.split('.'),a=p.map(Number);
 return a.every((x,i)=>x<=255&&String(x)===p[i])&&(a[0]===10||(a[0]===172&&a[1]>=16&&a[1]<=31)||(a[0]===192&&a[1]===168));
}
function parseCode(raw){
 if(typeof raw!=='string'||raw.length>230)throw Error('配对码格式不正确。');
 const [v,ip,port,pin,token,...more]=raw.trim().split('|');
 if(v==='CP01')throw Error('这是 0.1 版配对码。请打开手机上的新版「轻投屏」生成新码。');
 if(more.length||v!=='CP02'||!privateHost(ip||'')||!/^\d{4,5}$/.test(port||'')||+port<1024||+port>65535||!/^[a-f0-9]{64}$/i.test(pin||'')||!/^[a-f0-9]{40}$/i.test(token||''))throw Error('请粘贴手机上的「轻投屏」显示的完整配对码。');
 return {ip,port:+port,pin:pin.toLowerCase(),token};
}
const description={
 'CP-TCP-START':'正在联系手机端口。',
 'CP-TCP-OK':'已连上手机端口。',
 'CP-TCP-REFUSED':'手机端口拒绝了连接。',
 'CP-TCP-TIMEOUT':'未能在时限内连上手机端口。',
 'CP-TCP-UNREACHABLE':'无法连上手机端口。',
 'CP-TLS-TIMEOUT':'已连上手机，但安全握手超时。',
 'CP-TLS-CLOSED':'已连上手机，但安全握手完成前连接被关闭。',
 'CP-TLS-HANDSHAKE':'已连上手机，但安全握手未通过。',
 'CP-PIN-MISMATCH':'安全握手已返回证书，但证书指纹不匹配；没有发送配对凭据。',
 'CP-TLS-VERIFIED':'TLS 和手机证书指纹均已通过。',
 'CP-PAIR-TIMEOUT':'安全连接已通过，手机没有在时限内确认配对。',
 'CP-PAIR-DENIED':'安全连接已通过，手机未接受这次配对或关闭了连接。',
 'CP-PAIR-REPLY':'安全连接已通过，但手机的配对回复格式异常。',
 'CP-PAIR-OK':'手机已确认配对。',
};
function stageError(role,stage){
 const e=new Error('['+stage+'] '+(role==='video'?'画面通道：':'控制通道：')+description[stage]);
 e.stage=stage;return e;
}
function connectTLS(p,role,note=()=>{},timeoutMs=6500){
 return new Promise((resolve,reject)=>{
  // Private LAN trust is bound to the on-phone SHA-256 fingerprint, not the OS CA store.
  // Never send an authentication byte on a socket until its proved certificate matches.
  let tcp=false,done=false;
  note(role,'CP-TCP-START',p.port);
  const s=tls.connect({host:p.ip,port:p.port,rejectUnauthorized:false,minVersion:'TLSv1.2'});
  const timer=setTimeout(()=>fail(tcp?'CP-TLS-TIMEOUT':'CP-TCP-TIMEOUT'),timeoutMs);
  function fail(stage){if(done)return;done=true;clearTimeout(timer);note(role,stage,p.port);reject(stageError(role,stage));s.destroy();}
  s.once('connect',()=>{tcp=true;note(role,'CP-TCP-OK',p.port);});
  s.on('error',e=>{
   if(tcp)fail(['ECONNRESET','EPIPE'].includes(e.code)?'CP-TLS-CLOSED':'CP-TLS-HANDSHAKE');
   else fail(e.code==='ECONNREFUSED'?'CP-TCP-REFUSED':e.code==='ETIMEDOUT'?'CP-TCP-TIMEOUT':'CP-TCP-UNREACHABLE');
  });
  s.once('close',()=>fail(tcp?'CP-TLS-CLOSED':'CP-TCP-UNREACHABLE'));
  s.once('secureConnect',()=>{
   if(done)return;
   const cert=s.getPeerCertificate();
   if(!cert?.raw||!ct(crypto.createHash('sha256').update(cert.raw).digest('hex'),p.pin)){fail('CP-PIN-MISMATCH');return;}
   done=true;clearTimeout(timer);note(role,'CP-TLS-VERIFIED',p.port);
   s.setNoDelay(true);s.setKeepAlive(true,8000);
   s.write(JSON.stringify({role,token:p.token})+'\n');resolve(s);
  });
 });
}
module.exports={ct,parseCode,stageError,connectTLS};

'use strict';
function ipv4(s){
 if(typeof s!=='string'||!/^\d{1,3}(?:\.\d{1,3}){3}$/.test(s))return null;
 const p=s.split('.'), n=p.map(Number);
 return n.every((x,i)=>x<256&&String(x)===p[i])?n.reduce((v,x)=>(v*256+x)>>>0,0):null;
}
const privateIp=n=>n!==null&&((n>>>24)===10||(n>>>20)===0xac1||(n>>>16)===0xc0a8);
function stage(name,message){const e=new Error(message);e.stage=name;return e;}
function selectedEndpoint(raw,interfaces){
 const parts=typeof raw==='string'&&raw.length<25?raw.trim().match(/^([\d.]+):([1-9]\d{3,4})$/):null;
 const num=parts?ipv4(parts[1]):null, port=parts?Number(parts[2]):0;
 if(!privateIp(num)||port<1024||port>65535||port===5555)throw stage('endpoint','请输入 Android 无线调试页显示的局域网 IPv4 和端口。');
 let list=[];try{list=Object.values(interfaces()||{}).flat();}catch{}
 const usable=list.some(n=>{
  if(n?.internal||!(n?.family===4||n?.family==='IPv4'))return false;
  const local=ipv4(n.address), mask=ipv4(n.netmask);
  if(local===null||!mask||local===num)return false;
  const host=(~mask)>>>0, suffix=(num&host)>>>0;
  if((host&(host+1))!==0||host===0||suffix===0||suffix===host)return false;
  return (num&mask)===(local&mask);
 });
 if(!usable)throw stage('subnet','电脑和手机必须在同一个局域网网段。');
 return {ip:parts[1],port,endpoint:parts[1]+':'+port};
}
function createWireless({pairCli,connectCli,interfaces,now=Date.now}){
 let paired=null,busy=false,attempts=[];
 const fail=kind=>stage(kind,kind==='pair'?'无线配对失败，请在手机重新打开配对码页面并核对临时端口和 6 位码。':'无线连接失败，请核对手机无线调试主页面显示的连接端口。');
 async function command(type,target,stdin){
  busy=true;
  try{
   let answer;
   try{answer=await (type==='pair'?pairCli(target.endpoint,stdin):connectCli(target.endpoint));}catch{throw fail(type);}
   if(answer?.code!==0||typeof answer.stdout!=='string'||answer.stdout.length>16384)throw fail(type);
   const lines=answer.stdout.split(/\r?\n/).map(l=>l.trim().replace(/^Enter pairing code:\s*/,'') );
   const ok=type==='pair'
       ?lines.some(l=>l===('Successfully paired to '+target.endpoint)||l.startsWith('Successfully paired to '+target.endpoint+' [guid=')&&l.endsWith(']')&&l.length>('Successfully paired to '+target.endpoint+' [guid=]').length)
       :lines.some(l=>l==='connected to '+target.endpoint||l==='already connected to '+target.endpoint);
   if(!ok)throw fail(type);
   return {ok:true,ip:target.ip,port:target.port};
  } finally{busy=false;}
 }
 function begin(){
  if(busy)throw stage('busy','已有无线调试操作正在进行。');
  attempts=attempts.filter(t=>now()-t<60000);
  if(attempts.length>=6)throw stage('rate','尝试次数过多，请等一分钟再试。');
 }
 return {
  async pair({endpoint,code}={}){
   begin();
   const target=selectedEndpoint(endpoint,interfaces);
   if(typeof code!=='string'||!/^\d{6}$/.test(code))throw stage('code','请输入手机显示的 6 位配对码。');
   paired=null;attempts.push(now());
   const result=await command('pair',target,code+'\n');
   paired={ip:target.ip,pairPort:target.port};return result;
  },
  async connect({endpoint}={}){
   begin();
   const target=selectedEndpoint(endpoint,interfaces);
   if(!paired||paired.ip!==target.ip)throw stage('unpaired','请先使用该手机本次显示的配对码进行配对。');
   if(paired.pairPort===target.port)throw stage('port','这里要填无线调试主页面的连接端口，不是刚才的临时配对端口。');
   attempts.push(now());return command('connect',target);
  }
 };
}
module.exports={createWireless};

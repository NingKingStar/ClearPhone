'use strict';
/* Launch the unmodified official scrcpy client through a private loopback ADB
 * server. No custom input injection, raw user arguments, or unpaired network
 * endpoint. Only the dock's three explicitly clicked system nav keys use ADB. */
const fs=require('node:fs'),path=require('node:path'),net=require('node:net'),os=require('node:os');
const {createWireless}=require('./wireless-adb.cjs');
const {spawn,execFile}=require('node:child_process');
const {randomBytes,createHmac}=require('node:crypto');
const RES={native:null,'4k':[3840,2160],'2k':[2560,1440],'1080p':[1920,1080],'720p':[1280,720]};
const NAV={recents:'187',home:'3',back:'4'};
const mdnsName=s=>/^([a-zA-Z0-9-]{5,128})\._adb-tls-connect\._tcp\.?$/i.exec(s)?.[1]||'';
const serialOk=s=>typeof s==='string'&&/^[a-zA-Z0-9][a-zA-Z0-9_.:\-\[\]]{0,181}$/.test(s);
const run=(p,a,opts={})=>new Promise((resolve,reject)=>execFile(p,a,{windowsHide:true,encoding:'utf8',timeout:3200,maxBuffer:1048576,...opts},(e,out)=>e?reject(e):resolve(out)));
function parseDevices(text){
 const rows=[];for(const l of String(text).split(/\r?\n/)){
  const m=l.match(/^([^\s]+)\s+(device|unauthorized|offline|recovery|sideload|bootloader|authorizing|no permissions)(?:\s|$)(.*)$/);if(!m||!serialOk(m[1]))continue;
  const s=m[1],meta=m[3],transportId=(meta.match(/(?:^|\s)transport_id:(\d{1,12})(?:\s|$)/)||[])[1]||'',model=(meta.match(/(?:^|\s)model:([\w.-]{1,80})(?:\s|$)/)||[])[1]||'';
  const mode=s.startsWith('emulator-')?'emulator':/(?:\.(_adb-tls-connect)[._-]|:\d+$)/i.test(s)?'无线（已由 Android 调试授权）':'USB';
  if(!rows.some(row=>row.serial===s))rows.push({serial:s,state:m[2],model:model.replace(/_/g,' '),mode,transportId});
 }return rows;
}
function targetSize(res,text){
 if(!Object.hasOwn(RES,res)||!RES[res])return 0;
 const [long,short]=RES[res];
 const lines=[...String(text).matchAll(/^\s*(?:Physical|Override) size:\s*(\d{2,5})\s*x\s*(\d{2,5})\s*$/gmi)];
 if(!lines.length)return short;
 const [w,h]=lines[lines.length-1].slice(1).map(Number);
 return Math.min(long,Math.floor(short*Math.max(w,h)/Math.min(w,h)));
}
function keyguardOpen(text){
 const s=String(text);if(/(?:^|[ \t])(?:mAwake|mScreenOnFully)[ \t]*=[ \t]*false(?:[ \t]|$)/im.test(s))return false;
 const key=/^([ \t]*)KeyguardServiceDelegate\b[^\r\n]*\r?\n/im.exec(s);
 if(!key)return false;
 const rows=s.slice(key.index+key[0].length).split(/\r?\n/);
 const section=[];for(const l of rows){if(l.trim()&&l.match(/^[ \t]*/)[0].length<=key[1].length)break;section.push(l);}
 const block=section.join('\n');
 return /^[ \t]*showing[ \t]*=[ \t]*false[ \t]*$/im.test(block)&&/^[ \t]*inputRestricted[ \t]*=[ \t]*false[ \t]*$/im.test(block)&&!/^[ \t]*showingAndNotOccluded[ \t]*=[ \t]*true[ \t]*$/im.test(block)&&!/^[ \t]*screenState[ \t]*=[ \t]*SCREEN_STATE_(?:OFF|TURNING_OFF)[ \t]*$/im.test(block);
}
function dimensions(s){const m=s.match(/\bTexture(?:\s+\([A-Za-z0-9 -]{1,32}\))?:\s*(\d{2,5})\s*x\s*(\d{2,5})\b/i);if(!m)return null;const v=m.slice(1).map(Number);return v.every(n=>n>0&&n<=32768)?v:null;}
function endpoint(){return new Promise((yes,no)=>{const s=net.createServer();s.once('error',no);s.listen(0,'127.0.0.1',()=>{const p=s.address().port;s.close(e=>e?no(e):yes(p));});});}
function textLines(stream,fn){if(!stream)return;let buf='';stream.setEncoding('utf8');stream.on('data',s=>{buf=(buf+s).slice(-8192);for(let n;(n=buf.indexOf('\n'))>=0;){const line=buf.slice(0,n);buf=buf.slice(n+1);fn(line);}});}
function createScrcpy(root,opt={}){
 const windows=opt.windows??(process.platform==='win32');
 const directory=path.join(root,'scrcpy'),exe=path.join(directory,'scrcpy.exe'),adb=path.join(directory,'adb.exe'),launcher=path.join(root,'ClearPhone.exe');
 const have=opt.have||((p)=>{try{return fs.statSync(p).isFile();}catch{return false;}}),runner=opt.run||run,spawnProcess=opt.spawn||spawn,getPort=opt.endpoint||endpoint;
 const available=windows&&[exe,adb,launcher,path.join(directory,'scrcpy-server')].every(have);
 let adbInfo=null,adbInfoTask=null,closing=false,active=null,standby=null,recoveryTimer=null,recovering=false,starting=false,hidden=false,generation=0,notice='',error='',cached=[],cacheAt=0,listTask=null;
 const stateTarget=opt.target||(()=>{}),firstFrame=opt.firstFrame||(()=>{}),desktopSettings=opt.settings||(()=>{}),viewEnded=opt.viewEnded||(()=>{}),baseInterfaces=opt.interfaces||os.networkInterfaces;
 const resumeEvery=opt.resumeEvery||850,fastBudget=opt.resumeBudget||120000,slowProbe=opt.slowProbe||3500,now=opt.now||Date.now;
 const book=require('./devices.cjs').deviceBook(opt.profileFile);
 let autoBlocked=false,looking=false;
 const identitySalt=randomBytes(32),fingerprint=s=>s?createHmac('sha256',identitySalt).update(s).digest('base64url'):'';
 const privateDaemon=opt.privateDaemon??(process.platform==='win32'&&!opt.run);
 const safeEnv=()=>{
  const env={...process.env};for(const k of Object.keys(env))if(/^(ADB|ANDROID_ADB_SERVER_ADDRESS|ANDROID_ADB_SERVER_PORT|ADB_SERVER_SOCKET|ADB_MDNS_AUTO_CONNECT|SCRCPY_SERVER_PATH|SDL_VIDEODRIVER)$/i.test(k))delete env[k];return env;
 };
 async function localAdb(){
  if(adbInfo)return adbInfo;
  if(closing)throw Error('轻投屏正在关闭。');
  if(!adbInfoTask)adbInfoTask=(async()=>{
   const p=await getPort();if(closing)throw Error('轻投屏正在关闭。');
   const env={...safeEnv(),ADB:adb,ADB_SERVER_SOCKET:`tcp:127.0.0.1:${p}`,ADB_MDNS_AUTO_CONNECT:'adb-tls-connect',SCRCPY_SERVER_PATH:path.join(directory,'scrcpy-server')};
   // Keep the phone-side RSA/TLS authorization Android already manages. Do not
   // open a remote listen socket, restart other ADB servers, or enable 5555.
   let server=null;
   if(privateDaemon){
    server=spawnProcess(adb,['-L',`tcp:${p}`,'nodaemon','server'],{windowsHide:true,cwd:directory,env,stdio:'ignore'});
    let failed=false;server.once('error',()=>{failed=true;});server.once('exit',()=>{failed=true;if(adbInfo?.server===server){adbInfo=null;cacheAt=0;}});
    async function alive(){return new Promise(resolve=>{const c=net.connect(p,'127.0.0.1');c.on('error',()=>{c.destroy();resolve(false);});c.once('connect',()=>{c.destroy();resolve(true);});c.setTimeout(160,()=>{c.destroy();resolve(false);});});}
    const deadline=Date.now()+4500;
    let up=false;while(!failed&&!closing&&Date.now()<deadline){if(await alive()){up=true;break;}await new Promise(r=>setTimeout(r,80));}
    if(!up||failed||closing){killChild(server);throw Error('无法启动本机无线调试服务。');}
   }
   adbInfo={port:p,env,server};return adbInfo;
  })().finally(()=>{adbInfoTask=null;});
  return adbInfoTask;
 }
 async function adbRun(args,time){const {env}=await localAdb();return runner(adb,args,{cwd:directory,env,timeout:time||3200});}
 async function inputAdb(args,stdin){
  const {env}=await localAdb();
  if(opt.pairCli)return opt.pairCli(args,stdin);
  return new Promise(resolve=>{
   const p=execFile(adb,args,{windowsHide:true,cwd:directory,env,encoding:'utf8',timeout:14000,maxBuffer:16384},(e,out)=>resolve({code:e?1:0,stdout:out||''}));
   p.stdin.on('error',()=>{});p.stdin.end(stdin);
  });
 }
 const wireless=createWireless({interfaces:baseInterfaces,pairCli:(endpoint,stdin)=>inputAdb(['pair',endpoint],stdin),connectCli:async endpoint=>{
  try{return {code:0,stdout:await adbRun(['connect',endpoint],8500)};}catch{return {code:1,stdout:''};}
 }});
 async function wirelessCommand(kind,args){
  if(!available||closing||hidden)throw Error('请先打开可用的无线控制窗口。');
  cacheAt=0;
  return wireless[kind](args);
 }
 async function list(force=false){
  if(!available||closing)return [];
  if(listTask)return listTask;
  if(!force&&Date.now()-cacheAt<1300)return cached;
  listTask=adbRun(['devices','-l'],4500).then(stdout=>{cached=parseDevices(stdout);cacheAt=Date.now();return cached;}).catch(()=>{cached=[];cacheAt=0;throw Error('本机 ADB 暂不可用。请确认 Windows 认到数据线，并重新打开轻投屏。');}).finally(()=>{listTask=null;});
  return listTask;
 }
 async function status(){
  let devices=[];try{devices=await list();}catch(e){return {available,ready:false,devices,running:!!(active||standby),paused:!!standby&&!active,pauseReason:standby?.reason||'',notice,error:e.message};}
  let help=!available?'此便携包没有可用的官方 scrcpy Windows 组件。':devices.some(x=>x.state==='unauthorized')?'请在手机上确认允许此电脑 USB 调试，再刷新。':'先在手机打开 Android 无线调试并完成配对。USB 调试只作备用。';
  if(devices.some(x=>x.state==='device'))help='已检测到调试授权的设备。只有按「打开控制窗口」后才会开始。';
  return {available,profiles:book.list(),autoBlocked,ready:devices.some(x=>x.state==='device'),devices,running:!!(active||standby),paused:!!standby&&!active,pauseReason:standby?.reason||'',canRetry:!!standby&&!active&&standby.manualOnly===true,frameReady:!!active?.texture,notice:notice||help,error,actualFps:active?.actualFps??null};
 }
 async function phoneState(serial){try{return keyguardOpen(await adbRun(['-s',serial,'shell','dumpsys','window','policy'],1500))?'unlocked':'locked';}catch{return 'unavailable';}}
 async function deviceIdentity(serial){
  async function prop(name){try{const x=String(await adbRun(['-s',serial,'shell','getprop',name],1250)).trim();return /^[a-zA-Z0-9_.-]{3,100}$/.test(x)?x:'';}catch{return '';}}
  const [serialProp,guidRaw]=await Promise.all([prop('ro.serialno'),prop('persist.adb.wifi.guid')]);
  const hardware=/^(unknown|null|none|0+)$/i.test(serialProp)?'':serialProp;
  const guid=/^[a-zA-Z0-9-]{6,100}$/.test(guidRaw)?guidRaw:'';
  let androidId='';if(!hardware&&!guid){try{const v=String(await adbRun(['-s',serial,'shell','settings','get','secure','android_id'],1200)).trim();if(/^[0-9a-f]{16}$/i.test(v))androidId=v.toLowerCase();}catch{}}
  const prefix=hardware&&/^[a-zA-Z0-9-]{3,100}$/.test(hardware)?'adb-'+hardware:'';
  return {profile:mode=>book.identify(mode,hardware,guid,androidId),hardware:fingerprint(hardware),guidHash:fingerprint(guid),opaque:fingerprint(androidId),guid,prefix};
 }
 function sameTarget(plan,device,id){
  if(plan.serial!==device.serial&&!mdnsName(device.serial)&&
     (!plan.identity.guidHash||plan.identity.guidHash!==id.guidHash))return false;
  let matched=false;
  for(const key of ['guidHash','hardware','opaque'])if(plan.identity[key]&&id[key]){
   if(plan.identity[key]!==id[key])return false;
   matched=true;
  }
  if(matched)return true;
  return plan.serial===device.serial&&!!plan.transportId&&plan.transportId===device.transportId&&adbInfo?.port===plan.adbPort;
 }
 function selectPreviouslyAuthorized(plan,all){
  const direct=all.find(x=>x.serial===plan.serial);
  if(direct&&['device','unauthorized'].includes(direct.state))return direct;
  if(!plan.options.everWireless)return null;
  const {guid,prefix}=plan.identity;
  const candidates=all.filter(x=>{
   if(x.state!=='device')return false;
   const name=mdnsName(x.serial);
   return !!name&&(!!guid&&(name===guid||name==='adb-'+guid)||!!prefix&&(name===prefix||name.startsWith(prefix+'-')));
  });
  if(candidates.length)return candidates.length===1?candidates[0]:null;
  // Android can rotate the TLS port across sleep. Only examine an existing
  // authorized transport on the same host. retryWaiting verifies identity.
  const host=/^(\d+\.\d+\.\d+\.\d+):\d+$/.exec(plan.serial)?.[1];
  if(!host||!plan.identity.guidHash)return null;
  const rotated=all.filter(x=>x.state==='device'&&x.serial.startsWith(host+':')&&/^\d+$/.test(x.serial.slice(host.length+1)));
  return rotated.length===1?rotated[0]:null;
 }

 function clearStandby(){standby=null;clearInterval(recoveryTimer);recoveryTimer=null;}
 function holdPlan(s,kind){
  if(closing)return;
  const plan={...s.plan,reason:kind,fastUntil:now()+fastBudget,nextProbe:0,manualOnly:false,attempts:0};standby=plan;
  error='';notice=kind==='locked'?'手机锁屏，画面与触控暂停。解锁后恢复原连接。':'手机暂不可达，保留当前会话，等待原设备恢复。';
  if(!recoveryTimer){recoveryTimer=setInterval(()=>void retryWaiting(),resumeEvery);recoveryTimer.unref();}
 }
 async function retryWaiting(manual=false){
  const plan=standby;if(!plan||recovering||active||starting||closing||hidden)return {ok:false};
  if(manual){plan.manualOnly=false;plan.fastUntil=now()+fastBudget;plan.nextProbe=0;plan.attempts=0;}
  if(plan.manualOnly||now()<plan.nextProbe)return {ok:false};
  recovering=true;
  try{
   // Passive after the brief fast window: ask only our local official ADB which
   // already-authorized transports exist. Don't dial arbitrary / stale IPs.
   plan.nextProbe=now()+(plan.reason==='offline'&&now()>plan.fastUntil?slowProbe:resumeEvery);
   const all=await list(true).catch(()=>[]);if(standby!==plan)return {ok:false};
   let device=selectPreviouslyAuthorized(plan,all);
   if(!device&&plan.options.everWireless&&plan.identity.guidHash){
    const matches=[];
    for(const d of all.filter(d=>d.state==='device'&&d.mode.startsWith('无线'))){
     if((await deviceIdentity(d.serial)).guidHash===plan.identity.guidHash)matches.push(d);
    }
    if(standby!==plan)return {ok:false};
    if(matches.length===1)device=matches[0];
   }
   if(device?.state==='unauthorized'){clearStandby();notice='手机已撤销调试授权，请主动重新授权。';return {ok:false};}
   if(!device||device.state!=='device'){plan.attempts=0;plan.reason='offline';notice='会话已保留，等待原设备重新上线。';return {ok:false};}
   const state=await phoneState(device.serial);
   if(standby!==plan||closing||hidden)return {ok:false};
   if(state!=='unlocked'){
    plan.attempts=0;plan.reason=state==='locked'?'locked':'offline';
    notice=state==='locked'?'手机锁屏，已暂停画面和触控。解锁后恢复，不用重新配对。':'会话已保留，暂时无法确认手机状态。';return {ok:false};
   }
   const identity=await deviceIdentity(device.serial);
   if(standby!==plan||hidden||closing)return {ok:false};
   if(!sameTarget(plan,device,identity)){
    const conflict=['hardware','guidHash','opaque'].some(k=>plan.identity[k]&&identity[k]&&plan.identity[k]!==identity[k]);
    plan.manualOnly=conflict;plan.reason='identity';notice=conflict?'设备身份不符，已暂停自动恢复。':'正在等待原设备的身份确认。';return {ok:false};
   }
   // A newly unlocked phone may expose ADB before its encoder is ready.
   // Retry with bounded backoff, retaining the original selection and quality.
   plan.attempts++;plan.nextProbe=now()+Math.min(30000,resumeEvery*2**Math.min(6,plan.attempts-1));
   try{return await start({...plan.options,serial:device.serial},plan);}catch{if(standby===plan){error='';plan.reason='receiver';notice='原设备已经解锁，正在等待新画面。';}return {ok:false};}
  }finally{recovering=false;}
 }
 async function suspend(s,kind){if(active!==s||s.stopping||closing)return;holdPlan(s,kind);await stop(notice,false,true);}

 function explain(s){
  if(/INJECT_EVENTS|injecting input events requires/i.test(s))return '手机系统没有授予 scrcpy 直接操控权限。请用原局域网模式，或检查这台手机正式提供的 USB 调试设置。';
  if(/unauthorized|offline|device not found|no devices/i.test(s))return '手机断开或撤销了调试授权。请重新确认后再打开。';
  if(/MediaCodec|Encoder error|Could not open (the )?encoder/i.test(s))return '手机编码器未能以当前参数开始。先尝试较低的帧率上限；画质不会自动改低。';
  return '';
 }
 async function nav(session,action){
  if(!Object.hasOwn(NAV,action)||session!==active||session.stopping||hidden||!session.unlocked||!session.texture||session.navBusy)return;
  session.navBusy=true;
  try{await adbRun(['-s',session.serial,'shell','input','keyevent',NAV[action]],1400);}
  catch{if(active===session&&!session.stopping)notice='导航键未发出，检查手机调试连接。';}
  finally{session.navBusy=false;}
 }
 function killChild(p){try{if(p&&p.exitCode==null)p.kill();}catch{}}
 function armDock(s){
  if(s.dock||s.stopping||!s.texture||!Number.isInteger(s.child.pid))return;
  try{
   const rect=book.find(s.profileId)?.bounds;
   const bounds=Array.isArray(rect)&&rect.length===4&&rect.every(n=>Number.isInteger(n)&&Math.abs(n)<65536)?rect.map(String):[];
   const h=spawnProcess(path.join(root,'PhoneWindow.exe'),[String(s.child.pid),s.title,...bounds],{windowsHide:true,cwd:root,stdio:['pipe','pipe','ignore']});s.dock=h;
   if(h.stdin)h.stdin.on('error',()=>{});
   h.on('error',()=>{if(active===s&&!s.stopping)error='未能打开底栏，请检查 PhoneWindow.exe。';});textLines(h.stdout,l=>{const a=l.trim();
    if(a.startsWith('bounds ')&&active===s&&!s.stopping){
     const values=a.split(' ').slice(1).map(Number);
     if(values.length===4&&values.every(Number.isInteger))try{book.bounds(s.profileId,values);}catch{error='无法保存窗口位置。';}
     return;
    }
    if(a==='settings'){if(active===s&&!s.stopping&&!hidden)desktopSettings();}else void nav(s,a);});
  }catch{}
 }
 async function connectSaved(id){
  if(looking||closing||hidden||active||starting||standby||(!id&&autoBlocked))return {ok:false};
  const record=id?book.find(id):book.list().find(r=>r.auto===true);
  if(!record)return {ok:false};
  looking=true;
  const version=generation;
  try{
   const matches=[];
   for(const d of await list(true)){
    if(d.state!=='device'||(record.mode==='usb'?d.mode!=='USB':!d.mode.startsWith('无线')))continue;
    if((await deviceIdentity(d.serial)).profile(record.mode)===record.id)matches.push(d);
   }
   if(version!==generation||book.find(record.id)!==record||matches.length!==1)return {ok:false};
   const serial=matches[0].serial;
   if(await phoneState(serial)!=='unlocked'||version!==generation||book.find(record.id)!==record)return {ok:false};
   return await start({...record,serial,remember:true,expected:record.id});
  }finally{looking=false;}
 }
 function preference(id,auto){
  const record=book.find(id);
  if(!record||typeof auto!=='boolean')throw Error('无效设备。');
  book.remember({...record,auto});return {ok:true};
 }
 function forget(id){
  if(active||standby||starting)throw Error('请先结束当前直控。');
  book.forget(id);return {ok:true};
 }
 async function start(d,resuming=null){
  if(!available)throw Error('未找到官方 scrcpy 组件。请完整解压 Windows 便携包。');
  if(closing||starting||active||hidden||standby&&resuming!==standby)throw Error('已有控制窗口、正在连接，或轻投屏处于隐藏状态。');
  if(!d||(d.audio!==undefined&&!['phone','pc'].includes(d.audio))||![30,60,120].includes(d.fps)||!Object.hasOwn(RES,d.res)||d.serial!==undefined&&!serialOk(d.serial))throw Error('无效的设备、画质或帧率。');
  let selection;starting=true;const epoch=++generation;error='';notice='正在检查设备授权。';
  try{
   const mode=d.mode;
   if(mode!==undefined&&!['wireless','usb'].includes(mode))throw Error('请选择连接方式。');
   const devices=(await list(true)).filter(x=>x.state==='device'&&(mode==='wireless'?x.mode.startsWith('无线'):mode==='usb'?x.mode==='USB':true));
   selection=d.serial?devices.find(x=>x.serial===d.serial):devices.length===1?devices[0]:null;
   if(!selection)throw Error(devices.length>1?'请选择一台已授权的设备。':'没有这台已获授权的 Android 设备。');
   const serial=selection.serial;
   const sdk=String(await adbRun(['-s',serial,'shell','getprop','ro.build.version.sdk'],2400)).trim();
   if(!/^\d+$/.test(sdk)||Number(sdk)<31)throw Error('为保留 Android 私密画面保护，直接控制要求 Android 12 或更新；仍可用原局域网投屏。');
   if(await phoneState(serial)!=='unlocked')throw Error('请先在手机上解锁并点亮屏幕。若已解锁，可能是系统不开放锁屏状态检查，请继续使用原局域网模式。');
   const identity=await deviceIdentity(serial);
   const profileId=identity.profile(mode);
   if(d.expected&&(!profileId||profileId!==d.expected))throw Error('设备身份已变化。');
   if(d.remember&&!profileId)throw Error('无法获取稳定设备标识，请关闭记住设备后手动连接。');
   if(resuming&&(!sameTarget(resuming,selection,identity)||standby!==resuming))throw Error('原设备身份已变化，未恢复。');
   const size=d.res==='native'?0:targetSize(d.res,await adbRun(['-s',serial,'shell','wm','size'],2000).catch(()=>''));
   const {env}=await localAdb();if(epoch!==generation||closing||hidden)throw Error('连接已取消。');
   const title='轻投屏 · 直接控制 ['+randomBytes(5).toString('hex')+']';
   const args=['-s',serial,'--mouse=sdk','--keyboard=disabled',...(d.audio==='pc'?['--audio-source=output','--require-audio']:['--no-audio']),'--no-mouse-hover','--no-clipboard-autosync','--no-power-on','--no-downsize-on-error','--window-title='+title,'--shortcut-mod=rctrl','--render-fit=letterbox','--max-fps='+d.fps,'--print-fps','--verbosity=info'];
   if(size)args.push('--max-size='+size);
   const child=spawnProcess(exe,args,{windowsHide:true,cwd:directory,env,stdio:['ignore','pipe','pipe']});
   const s={child,profileId,dock:null,title,serial,unlocked:true,stopping:false,texture:null,quarterTurn:false,actualFps:null,reported:'',navBusy:false,watch:null,checking:false,boot:null,resuming,plan:{serial,identity,transportId:selection.transportId,adbPort:adbInfo?.port,options:{serial,mode:d.mode,res:d.res,fps:d.fps,audio:d.audio,everWireless:selection.mode.startsWith('无线')}}};active=s;
   notice='正在打开独立控制窗口…';if(Number.isInteger(child.pid))stateTarget({pid:child.pid,title});
   const line=str=>{
    if(active!==s||s.stopping)return;
    if(/unauthorized|offline|device not found|no devices|device disconnected|connection (?:reset|closed)/i.test(str))s.transportLost=true;
    const why=explain(str);if(why){s.reported=why;error=why;}
    const fps=str.match(/:\s*(\d{1,4})\s+fps(?:[ 	(]|$)/i);
    if(fps)s.actualFps=Number(fps[1]);
    const rotation=str.match(/Display orientation set to (?:flip)?(0|90|180|270)\b/i);
    if(rotation)s.quarterTurn=rotation[1]==='90'||rotation[1]==='270';
    const dim=dimensions(str);
    if(dim){const opening=!s.texture;s.texture=dim;clearTimeout(s.boot);if(opening){
     if(!s.resuming&&profileId){
      autoBlocked=true;
      try{
       if(d.remember===true)book.remember({id:profileId,mode,res:d.res,fps:d.fps,audio:d.audio||'phone',name:selection.model||'Android',auto:d.auto===true,bounds:book.find(profileId)?.bounds});
       else if(book.find(profileId))book.forget(profileId);
      }catch{error='无法保存设备偏好。请检查用户目录的写入权限。';}
     }
     if(s.resuming&&standby===s.resuming)clearStandby();firstFrame();}notice='scrcpy 已打开。点按、拖动、长按由手机直接识别。';}
    if(s.texture&&(dim||rotation)){
     armDock(s);
     const oriented=s.quarterTurn?[s.texture[1],s.texture[0]]:s.texture;
     if(s.dock?.stdin?.writable)s.dock.stdin.write(oriented.join(' ')+'\n');
    }
   };
   textLines(child.stdout,line);textLines(child.stderr,line);
   function ended(code){
    clearTimeout(s.boot);clearInterval(s.watch);killChild(s.dock);
    if(active!==s)return;active=null;stateTarget(null);
    if(!s.stopping&&s.texture&&(code===2||code===1&&s.transportLost))holdPlan(s,'offline');
    viewEnded(standby?.reason||'');
    if(!s.stopping&&s.texture&&standby)return;
    if(code===0&&!s.stopping&&s.resuming&&standby===s.resuming)clearStandby();
    if(s.resuming&&standby===s.resuming){error='';notice='原设备尚未恢复画面，等待再次尝试。';return;}
    if(code!==0&&!s.stopping)error=s.reported||'scrcpy 没能建立画面或设备已断开。请查看手机上的调试授权并重试。';
    notice=s.stopping?notice:'直控窗口已关闭。';
   }
   child.once('error',()=>ended(-1));child.once('exit',ended);
   s.boot=setTimeout(()=>{if(active===s&&!s.texture){error=s.reported||'scrcpy 启动超时，没收到可用画面。';void stop('未收到画面，直控已停止。',true,!!s.resuming);}},12000);s.boot.unref();
   s.watch=setInterval(async()=>{
    if(active!==s||s.stopping||s.checking)return;s.checking=true;
    const state=await phoneState(s.serial);s.checking=false;
    if(active===s&&!s.stopping&&state!=='unlocked'){s.unlocked=false;void suspend(s,state);}
   },opt.watchEvery||950);s.watch.unref();
   return {ok:true};
  }catch(e){notice='未启动直控窗口。';error=e.message;throw e;}
  finally{starting=false;}
 }
 async function stop(reason='已停止直接控制。',keepError=false,keepWaiting=false){
  ++generation;if(!keepWaiting){autoBlocked=true;clearStandby();}
  const s=active;if(!keepError)error='';notice=reason;
  if(!s||s.stopping)return {ok:true};
  s.stopping=true;s.unlocked=false;clearInterval(s.watch);clearTimeout(s.boot);killChild(s.dock);
  if(Number.isInteger(s.child.pid)){
   try{await runner(launcher,['--scrcpy-close',String(s.child.pid),s.title],{cwd:root,timeout:1300});}catch{}
  }
  if(active===s){await new Promise(r=>setTimeout(r,450));if(active===s)killChild(s.child);}
  return {ok:true};
 }
 async function close(){
  if(closing)return;
  closing=true;await stop();
  const info=adbInfo;if(info?.server)killChild(info.server);
 }
 return {status,start,stop,close,connectSaved,forget,preference,wirelessCommand,sessionState:()=>({running:!!(active||standby),paused:!active&&!!standby,reason:standby?.reason||'',notice:standby?notice:''}),retry:()=>retryWaiting(true),setHidden:on=>{hidden=on===true;if(hidden&&starting)++generation;},isActive:()=>!!active||!!standby||starting||looking};
}
module.exports={createScrcpy,serialOk,parseDevices,targetSize,keyguardOpen,dimensions,mdnsName};

'use strict';
const http=require('node:http'),crypto=require('node:crypto'),fs=require('node:fs'),path=require('node:path'),cp=require('node:child_process');
const {ct,parseCode,stageError,connectTLS}=require('./phone-tls.cjs');
const {interfaces,startReverse}=require('./reverse-lan.cjs');
const {createScrcpy}=require('./scrcpy.cjs');
let boss=null,bossHidden=false,bossStatus='not-available',bossKey='',bossWarning='',bossClosing=false,directTarget=null,heldTouch=null;
let viewerSuspended=false,viewerVersion=0;
let windowSizer=null;
const appVersion=require('./package.json').version;
const displayVersion=appVersion.replace(/-.*$/,'');
const appName='轻投屏 '+displayVersion;
const bossTitle=appName+' · '+crypto.randomBytes(5).toString('hex');
const embeddedApp=process.platform==='win32'&&!process.argv.includes('--no-browser');
function publishBossTarget(value){
 directTarget=value;
 if(boss?.stdin?.writable)boss.stdin.write(value?'DIRECT '+value.pid+' '+Buffer.from(value.title,'utf8').toString('base64url')+'\n':'DIRECT -\n');
}
function commandBoss(command){if(!boss?.stdin?.writable)return false;return boss.stdin.write(command+'\n');}
const scrcpy=createScrcpy(__dirname,{profileFile:process.env.LOCALAPPDATA?path.join(process.env.LOCALAPPDATA,'ClearPhone','devices.json'):null,target:publishBossTarget,firstFrame:()=>{if(!bossHidden)commandBoss('SETUP MINIMIZE');},settings:()=>{if(!bossHidden)commandBoss('SETUP SHOW');},viewEnded:()=>{if(!bossHidden&&!bossClosing)commandBoss('SETUP RESTORE');}});
function cancelHeld(){
 const point=heldTouch;heldTouch=null;
 if(point)emitPhone({type:'touch',kind:'cancel',...point});
}
function bossEvent(event){
 const keys=event.match(/^ready (Alt\+W|Alt\+Shift\+W)$/);
 if(keys){bossKey=keys[1];bossStatus='ready';bossWarning='';}
 const rejected=event.match(/^key-unavailable (Alt\+W|Alt\+Shift\+W)$/);
 if(rejected){bossWarning=rejected[1];bossStatus=bossKey?'ready':'conflict';}
 if(event==='ready'&&!bossKey){bossKey='Alt+W';bossStatus='ready';}
 if(event==='conflict'){bossKey='';bossStatus='conflict';}
 if(event==='waiting-release')bossStatus='waiting-release';
 if(event==='unmatched'){bossStatus='unmatched';return;}
 if(event==='hidden'||event==='shown'){
  bossHidden=event==='hidden';bossStatus=bossKey?'ready':'conflict';scrcpy.setHidden(bossHidden);lastWindow=Date.now();
  if(bossHidden){cancelHeld();viewEpoch=viewSeen=0;}
 }
}
function startBoss(chromium){
 windowSizer=cp.spawn(path.join(__dirname,'PhoneWindow.exe'),['0',bossTitle],{windowsHide:true,stdio:['pipe','pipe','ignore']});
 let status='';
 windowSizer.stdout.setEncoding('utf8').on('data',chunk=>{
  status=(status+chunk).slice(-32);
  if(status.trim()==='CLOSED'&&!bossHidden&&!phone&&!reverse&&!scrcpy.isActive())shutdown(0);
 });
 windowSizer.stdin.on('error',()=>{});
 // Chromium may open minimized. Do not wait for a page animation frame to show it.
 windowSizer.stdin.write('OPEN\n');
 windowSizer.on('error',()=>{windowSizer=null;});
 windowSizer.on('exit',()=>{windowSizer=null;});
 try {
  const handle=cp.spawn(path.join(__dirname,'ClearPhone.exe'),['--boss',bossTitle,chromium],{windowsHide:true,cwd:__dirname,stdio:['pipe','pipe','ignore']});
  boss=handle;bossStatus='starting';
  handle.stdin.on('error',()=>{});
  let carry='';handle.stdout.setEncoding('utf8');handle.stdout.on('data',str=>{
   carry=(carry+str).slice(-256);for(let n;(n=carry.indexOf('\n'))>=0;){bossEvent(carry.slice(0,n).trim());carry=carry.slice(n+1);}
  });
  const finish=()=>{
   if(boss!==handle)return;boss=null;
   if(!bossClosing&&bossHidden){
    cancelHeld();disconnect();scrcpy.setHidden(true);
    void scrcpy.stop('快捷键服务意外退出，已停止直控。').finally(()=>{bossHidden=false;scrcpy.setHidden(false);lastWindow=Date.now();});
    try{const recovery=cp.spawn(path.join(__dirname,'ClearPhone.exe'),['--boss-recover',bossTitle,chromium],{windowsHide:true,cwd:__dirname,stdio:'ignore'});recovery.on('error',()=>{});recovery.unref();}catch{}
   }
   if(bossStatus!=='conflict'&&!bossClosing)bossStatus='not-available';
  };
  handle.once('error',finish);handle.once('exit',finish);
  publishBossTarget(directTarget);
 }catch{bossStatus='not-available';}
 try{
  if(logDir)fs.mkdirSync(logDir,{recursive:true});
  const profile=path.join(logDir||path.join(process.env.TEMP||__dirname,'ClearPhone'),'browser-profile');
  fs.mkdirSync(profile,{recursive:true});
  const child=cp.spawn(chromium,[
   '--kiosk',base,'--user-data-dir='+profile,'--no-first-run','--no-default-browser-check',
   '--disable-session-crashed-bubble','--hide-crash-restore-bubble','--disable-background-mode',
   '--disable-extensions','--disable-features=msEdgeFirstRunExperience,Translate'
  ],{detached:true,stdio:'ignore'});
  child.on('error',()=>shutdown(22));child.unref();
 }catch{shutdown(22);}
}

let reverse=null, reverseState;
const LOCAL='127.0.0.1', localKey=crypto.randomBytes(32).toString('base64url');
const managed=process.argv.includes('--managed'), idleMillis=75000;
const logDir=process.platform==='win32'&&process.env.LOCALAPPDATA?path.join(process.env.LOCALAPPDATA,'ClearPhone'):'';
const trustedLAN=require('./devices.cjs').deviceBook(logDir?path.join(logDir,'nearby.json'):null);
const logFile=logDir?path.join(logDir,'diagnostic.log'):'';
let recentStage='';
function note(role,stage,port){
 if(!logFile||!['control','video'].includes(role)||!/^CP-[A-Z-]+$/.test(stage)||!Number.isInteger(port)||port<1024||port>65535)return;
 const id=role+' '+stage+' '+port;if(recentStage===id)return;recentStage=id;
 try {
  fs.mkdirSync(logDir,{recursive:true});
  if(fs.existsSync(logFile)&&fs.statSync(logFile).size>48*1024)fs.writeFileSync(logFile,'');
  fs.appendFileSync(logFile,new Date().toISOString()+' '+id+'\n','utf8');
 }catch{}
}
const html=fs.readFileSync(path.join(__dirname,'index.html'),'utf8');
const SEC={'Cache-Control':'no-store','X-Content-Type-Options':'nosniff','Referrer-Policy':'no-referrer','Cross-Origin-Resource-Policy':'same-origin','X-Frame-Options':'DENY','Content-Security-Policy':"default-src 'none'; connect-src 'self'; script-src 'nonce-"+localKey+"'; style-src 'unsafe-inline'; base-uri 'none'; frame-ancestors 'none'"};
const qualities=new Set(['native','4k','2k','1080p','720p']);
let base='', host='', pair=null, phone=null, media=null, revision=0, lastWindow=0;
let info={event:'disconnected',touch:false};
let controlSeen=0,mediaSeen=0,viewEpoch=0,viewSeen=0,pauseVersion=0;
function emitPhone(obj){
 if(!phone||phone.destroyed)return false;
 if(phone.writableLength>12288){disconnect();return false;}
 phone.write(JSON.stringify(obj)+'\n');return true;
}
function disconnect(){
 cancelHeld();for(const ws of touchServer.clients)ws.terminate();revision++;viewerSuspended=false;viewerVersion=0;controlSeen=mediaSeen=viewEpoch=viewSeen=0;const a=phone,b=media,r=reverse;phone=null;media=null;pair=null;reverse=null;reverseState=undefined;if(r)r.close();info={event:'disconnected',touch:false};
 if(a)a.destroy();if(b)b.destroy();
}
async function link(code){
 const p=parseCode(code);disconnect();const rev=revision;
 const s=await connectTLS(p,'control',note);return confirm(s,p,rev);
}
async function confirm(s,p,rev){
 let buf='';
 try{await new Promise((resolve,reject)=>{
  let confirmed=false;
  const t=setTimeout(()=>fail('CP-PAIR-TIMEOUT'),5500);
  const fail=stage=>{if(confirmed)return;confirmed=true;clearTimeout(t);note('control',stage,p.port);reject(stageError('control',stage));};
  s.once('error',()=>fail('CP-PAIR-DENIED'));s.once('close',()=>fail('CP-PAIR-DENIED'));
  s.on('data',b=>{
   if(buf.length+b.length>49152){fail('CP-PAIR-REPLY');s.destroy();return;}
   buf+=b.toString('utf8');
   let n;
   while((n=buf.indexOf('\n'))>=0){
    const line=buf.slice(0,n);buf=buf.slice(n+1);
    try{
     const d=JSON.parse(line);
     if(rev!==revision||confirmed&&phone&&phone!==s){s.destroy();return;}
     if(['connected','status','notice','keepalive'].includes(d.event))controlSeen=Date.now();
     const wasPaused=info.locked===true||info.grantRequired===true;
     if(d.event==='connected'&&!confirmed){confirmed=true;clearTimeout(t);note('control','CP-PAIR-OK',p.port);info={...info,...d};resolve();}
     else if(d.event==='status'||d.event==='notice'){info={...info,...d};}
     else if(d.event==='keepalive'){info={...info,drops:d.drops,audioAllowed:d.audioAllowed===true,touch:d.touch===true,tap:d.tap===true,stroke:d.stroke===true,liveDrag:d.liveDrag===true,touchSlopPx:d.touchSlopPx,longPressMs:d.longPressMs,nav:d.nav===true,locked:d.locked,grantRequired:d.grantRequired===true};}
     else if(d.event==='rejected')fail('CP-PAIR-DENIED');
     if(info.locked===true||info.grantRequired===true){
      if(!wasPaused)pauseVersion++;
      cancelHeld();viewEpoch=viewSeen=0;
     }
     // A complete lock/unlock cycle can occur between two UI polls.
     info.pauseVersion=pauseVersion;
    }catch{}
   }
  });
 });}catch(e){s.destroy();throw e;}
 if(rev!==revision||s.destroyed){s.destroy();throw Error('这次连接已取消。');}
 phone=s;pair=p;lastWindow=Date.now();
 s.on('close',()=>{if(phone===s&&!reverse)disconnect();});
 return info;
}
function reply(res,status,obj){res.writeHead(status,{...SEC,'Content-Type':'application/json; charset=utf-8'});res.end(JSON.stringify(obj));}
async function data(req){
 const chunks=[];let count=0;
 for await(const ch of req){count+=ch.length;if(count>4096)throw Error('输入过长。');chunks.push(ch);}
 return JSON.parse(Buffer.concat(chunks).toString('utf8')||'{}');
}
async function serve(req,res){
 if(req.headers.host!==host){reply(res,421,{error:'仅允许本机窗口。'});return;}
 if(req.method==='GET'&&req.url==='/'){
  res.writeHead(200,{...SEC,'Content-Security-Policy':SEC['Content-Security-Policy'].replace("connect-src 'self'","connect-src 'self' ws://"+host),'Content-Type':'text/html; charset=utf-8'});res.end(html.replaceAll('__CP_KEY__',localKey).replaceAll('__CP_BOSS_TITLE__',embeddedApp?bossTitle:appName).replaceAll('__CP_VERSION__',displayVersion).replaceAll('__CP_APP_MODE__',String(embeddedApp)));return;
 }
 if(req.method==='GET'&&req.url==='/qrcode.js'){
  const asset=path.join(__dirname,'qrcode.js');
  if(!fs.existsSync(asset)){reply(res,404,{error:'二维码资源不可用。'});return;}
  res.writeHead(200,{...SEC,'Content-Type':'application/javascript; charset=utf-8'});res.end(fs.readFileSync(asset));return;
 }
 if(!ct(req.headers['x-clear-phone'],localKey)||(req.headers.origin&&req.headers.origin!==base)){reply(res,403,{error:'未授权。'});return;}
 if(req.method==='GET'&&req.url==='/api/scrcpy/status'){lastWindow=Date.now();reply(res,200,{...await scrcpy.status(),lanProfiles:trustedLAN.list()});return;}
 if(req.method==='GET'&&req.url==='/interfaces'){reply(res,200,{interfaces:interfaces()});return;}
  if(req.method==='GET'&&req.url==='/state'){lastWindow=Date.now();reply(res,200,{...info,preferences:reverse?.preferences(),stalled:!!phone&&Date.now()-controlSeen>9500,connected:reverseState==='recovering'||!!phone&&!phone.destroyed,reverse:reverseState,discovery:reverse?.discoveryState(),directSession:scrcpy.sessionState(),bossHidden,bossStatus,bossKey,bossWarning,bossAvailable:!!boss?.stdin?.writable,windowReady:!!windowSizer?.stdin?.writable});return;}
 if(req.method==='GET'&&req.url==='/video'){
  if((!pair&&!reverse)||!phone){reply(res,409,{error:'尚未连接。'});return;}
  const rev=revision,p=pair,s=reverse?await reverse.video(()=>emitPhone({type:'video'})):await connectTLS(p,'video',note);
  if(rev!==revision||!phone||info.locked||info.grantRequired||res.destroyed){s.destroy();return;}
  if(media)media.destroy();media=s;mediaSeen=viewEpoch=viewSeen=0;
  res.writeHead(200,{...SEC,'Content-Type':'application/octet-stream'});res.flushHeaders();
  let timer=null;
  const end=()=>{if(timer)clearTimeout(timer);if(media===s)media=null;s.destroy();};
  res.on('close',end);s.on('close',()=>{end();res.end();});
  s.on('data',b=>{
   if(media===s)mediaSeen=Date.now();
   if(!res.write(b)){s.pause();timer=setTimeout(()=>{s.destroy();res.destroy();},1200);}
  });
  res.on('drain',()=>{if(timer){clearTimeout(timer);timer=null;}s.resume();});
  s.resume();
  return;
 }
 if(req.method!=='POST'){reply(res,404,{error:'不存在的操作。'});return;}
 const d=await data(req);
 lastWindow=Date.now();
 if(bossHidden&&['/api/scrcpy/retry','/api/scrcpy/start','/api/scrcpy/wireless/pair','/api/scrcpy/wireless/connect','/reverse','/reverse/answer','/pair','/nav'].includes(req.url)){reply(res,409,{error:'窗口已隐藏，请先按 Alt+W 恢复。'});return;}
 if(req.url==='/api/scrcpy/wireless/pair'||req.url==='/api/scrcpy/wireless/connect'){
  if(scrcpy.isActive()){reply(res,409,{error:'请先关闭正在运行的直控窗口。'});return;}
  reply(res,200,await scrcpy.wirelessCommand(req.url.endsWith('/pair')?'pair':'connect',d));return;
 }
 if(req.url==='/api/window/hotkey'){
  if(!['AUTO','ALT','ALT_SHIFT'].includes(d.option)||!commandBoss('KEY '+d.option)){reply(res,409,{error:'隐藏快捷键不可设置。'});return;}reply(res,200,{ok:true});return;
 }
 if(req.url==='/api/window/hide'){if(!commandBoss('TOGGLE')){reply(res,409,{error:'未能找到窗口控制。'});return;}reply(res,200,{ok:true});return;}
 if(req.url==='/api/window/direct'){if(bossHidden||!directTarget||!commandBoss('DIRECT SHOW')){reply(res,409,{error:'直控暂未出画或窗口还在隐藏。'});return;}reply(res,200,{ok:true});return;}
  if(req.url==='/api/window/action'){
   const action=d.action==='minimize'?'MINIMIZE':d.action==='drag'&&Number.isFinite(d.x)&&Number.isFinite(d.y)?`DRAG ${Math.trunc(d.x)} ${Math.trunc(d.y)}`:d.action==='drag'?'DRAG':'';
   if(!action){reply(res,400,{error:'无效的窗口操作。'});return;}
   if(!windowSizer?.stdin?.writable||bossHidden){reply(res,409,{error:'当前窗口无法执行此操作。'});return;}
   windowSizer.stdin.write(action+'\n');reply(res,200,{ok:true});return;
  }
  if(req.url==='/api/window/place'){
   if(![d.x,d.y].every(n=>Number.isInteger(n)&&Math.abs(n)<=65536)){reply(res,400,{error:'窗口位置无效。'});return;}
   if(!windowSizer?.stdin?.writable||bossHidden){reply(res,409,{error:'当前窗口无法移动。'});return;}
   windowSizer.stdin.write(`PLACE ${d.x} ${d.y}\n`);reply(res,200,{ok:true});return;
  }
 if(req.url==='/viewer-mode'){
  if(!['viewer','setup'].includes(d.mode)||!Number.isInteger(d.version)||d.version<1||d.version>100000){reply(res,400,{error:'无效的视图。'});return;}
  if(d.version<viewerVersion){reply(res,409,{error:'已切换到更新的视图。'});return;}
  viewerVersion=d.version;viewerSuspended=d.mode==='setup';if(viewerSuspended){cancelHeld();viewEpoch=viewSeen=0;}
  if(windowSizer?.stdin?.writable&&viewerSuspended)windowSizer.stdin.write('SETUP\n');
  else if(!windowSizer&&!bossHidden)commandBoss(viewerSuspended?'WINDOW COMPACT':'WINDOW VIEWER');
  reply(res,200,{ok:true});return;
 }
 if(req.url==='/api/window/size'){
  if(![d.width,d.height].every(n=>Number.isInteger(n)&&n>0&&n<=32768))return reply(res,400,{error:'窗口尺寸无效。'});
  if(windowSizer?.stdin?.writable&&!bossHidden&&!viewerSuspended&&d.version===viewerVersion&&viewerVersion>0)
   windowSizer.stdin.write(`VIEW ${d.width} ${d.height}\n`);
  return reply(res,200,{ok:true});
 }
 if(req.url==='/api/scrcpy/preference'){reply(res,200,scrcpy.preference(d.id,d.auto));return;}
 if(req.url==='/api/lan/forget'){trustedLAN.forget(d.id);reply(res,200,{ok:true});return;}
 if(req.url==='/api/scrcpy/forget'){reply(res,200,scrcpy.forget(d.id));return;}
 if(req.url==='/api/scrcpy/saved'){
  if(phone||reverse||bossHidden){reply(res,409,{error:'已有会话或窗口已隐藏。'});return;}
  reply(res,200,await scrcpy.connectSaved(d.id));return;
 }
 if(req.url==='/api/scrcpy/retry'){reply(res,200,await scrcpy.retry());return;}
 if(req.url==='/api/scrcpy/start'){const result=await scrcpy.start(d);disconnect();reply(res,200,result);return;}
 if(req.url==='/api/scrcpy/stop'){reply(res,200,await scrcpy.stop());return;}
 if((req.url==='/reverse'||req.url==='/pair')&&scrcpy.isActive()){reply(res,409,{error:'请先关闭 scrcpy 窗口，再用局域网配对。'});return;}
 if(req.url==='/reverse'){
  disconnect();const rev=revision;reverseState='waiting';
  let r;
  try{
   r=await startReverse(d.address,{
    note,trusted:trustedLAN,canApprove:()=>!bossHidden&&revision===rev,discover:d.discover===true,onPause:s=>{
     if(rev!==revision||phone!==s||(!info.locked&&!info.grantRequired))return false;
     phone=null;heldTouch=null;media?.destroy();media=null;
     mediaSeen=viewSeen=viewEpoch=controlSeen=0;reverseState='recovering';
     info={...info,locked:true,touch:false,nav:false,pauseVersion:++pauseVersion};
     return true;
    },onControl:async(s,port)=>{
     if(rev!==revision)throw Error('连接已取消。');
     try{await confirm(s,{port},rev);reverseState='connected';}catch(e){if(rev===revision)disconnect();throw e;}
    },
    onClose:(stage)=>{if(rev!==revision)return;disconnect();if(stage==='expired'||stage==='interface-changed'||stage==='resume-expired')reverseState=stage;}
   });
  }catch(e){if(rev===revision)disconnect();throw Error(e.code?'[CP-REVERSE-BIND] 无法监听所选网卡，请确认该地址仍在使用。':e.message);}
  if(rev!==revision||res.destroyed){r.close();throw Error('连接已取消。');}
  reverse=r;const code=r.code;delete r.code;reply(res,200,{code,expiresAt:r.expiresAt,discovery:r.discoveryState()});return;
 }
 if(req.url==='/reverse/answer'){
  if(typeof d.id!=='string'||typeof d.allow!=='boolean'||!reverse?.answer(d.allow,d.id,d.remember===true)){reply(res,409,{error:'请求已失效，请在手机重新选择电脑。'});return;}
  reply(res,200,{ok:true});return;
 }
 if(req.url==='/pair'){reply(res,200,{...await link(d.code),connected:true});return;}
 if(req.url==='/disconnect'){if(reverse&&phone)emitPhone({type:'end-session'});disconnect();reply(res,200,{ok:true});return;}
  if(req.url==='/shutdown'){
   disconnect();
   if(windowSizer?.stdin?.writable)windowSizer.stdin.write('CLOSE\n');
   reply(res,200,{ok:true});setTimeout(()=>shutdown(0),350);return;
  }
 if(!phone){reply(res,409,{error:'请先连接手机。'});return;}
 if(req.url==='/audio'){
  if(typeof d.enabled!=='boolean'||d.enabled&&(bossHidden||info.audioAllowed!==true||info.locked||info.grantRequired)){
   reply(res,409,{error:'请先在手机共享页允许本次共享媒体声音。'});return;
  }
  reply(res,200,{ok:emitPhone({type:'audio',enabled:d.enabled})});return;
 }
 if(req.url==='/config'){
  if(!qualities.has(d.quality)||![30,60,120].includes(d.fps)){reply(res,400,{error:'无效画质或帧率。'});return;}
  if((d.setting==='auto'||qualities.has(d.setting))&&[30,60,120].includes(d.limit))
   reverse?.savePreferences({quality:d.setting,fps:d.limit});
  reply(res,200,{ok:emitPhone({type:'config',quality:d.quality,fps:d.fps})});return;
 }
 if(req.url==='/sync'){reply(res,200,{ok:emitPhone({type:'sync'})});return;}
 if(req.url==='/view-ready'){
  if(!Number.isInteger(d.epoch)||d.epoch<0||d.epoch>0xffffffff){reply(res,400,{error:'无效的画面状态。'});return;}
  viewEpoch=bossHidden||viewerSuspended||info.locked===true||info.grantRequired===true?0:d.epoch;viewSeen=viewEpoch&&media&&!media.destroyed?Date.now():0;
  reply(res,200,{ok:!d.epoch||Boolean(viewSeen)});return;
 }
 if(req.url==='/nav'){
  if(viewerSuspended){reply(res,409,{error:'连接设置打开时不发送操作。'});return;}
  if(!['back','home','recents'].includes(d.action)||!Number.isInteger(d.epoch)||d.epoch<1||d.epoch>0xffffffff){reply(res,400,{error:'无效的导航操作。'});return;}
  if(info.touch!==true||info.nav!==true||info.locked!==false||info.grantRequired===true||!media||media.destroyed||Date.now()-controlSeen>6500||Date.now()-mediaSeen>8500||viewEpoch!==d.epoch||Date.now()-viewSeen>4000){reply(res,409,{error:'手机未开放实时导航。'});return;}
  reply(res,200,{ok:emitPhone({type:'nav',action:d.action,epoch:d.epoch})});return;
 }
 if(req.url==='/touch')return handleTouch(d,result=>reply(res,result.error?409:200,result));
 reply(res,404,{error:'不存在的操作。'});
}
function handleTouch(d,respond){
  if(!phone||!d||typeof d!=='object')return respond({error:'未连接手机。'});
  const valid=p=>p&&Number.isFinite(p.x)&&Number.isFinite(p.y)&&p.x>=0&&p.x<=1&&p.y>=0&&p.y<=1;
  const kinds=['tap','drag-start','hold-start','move','up','keep','cancel'];
  if(!kinds.includes(d.kind)||!Number.isInteger(d.epoch)||d.epoch<1||d.epoch>0x7fffffff||!valid(d)||
     d.kind==='drag-start'&&!valid({x:d.fromX,y:d.fromY})){
   return respond({error:'无效的单指事件。'});
  }
  if((bossHidden||viewerSuspended)&&d.kind!=='cancel'){return respond({error:'不在投屏画面时，触控暂停。'});}
  if(d.kind!=='cancel'&&(info.touch!==true||info.locked===true||info.grantRequired===true||!media||media.destroyed||Date.now()-controlSeen>6500||Date.now()-mediaSeen>8500||
     d.kind==='tap'&&info.tap!==true||d.kind!=='tap'&&info.liveDrag!==true)){
   return respond({error:'手机未开放此实时触控操作。'});
  }
  const origin=d.kind==='drag-start'?{fromX:d.fromX,fromY:d.fromY}:{};
  if(['drag-start','hold-start'].includes(d.kind)||d.kind==='move'&&heldTouch)heldTouch={epoch:d.epoch,x:d.x,y:d.y};
  if(d.kind==='up'||d.kind==='cancel')heldTouch=null;
  return respond({ok:emitPhone({type:'touch',kind:d.kind,epoch:d.epoch,x:d.x,y:d.y,...origin})});
}
const srv=http.createServer((req,res)=>serve(req,res).catch(e=>{if(!res.headersSent&&!res.destroyed)reply(res,400,{error:e.message||'操作失败。'});else if(!res.destroyed)res.destroy();}));
// One ordered local channel per paired session. Never replay an uncertain gesture.
const {WebSocketServer}=require('ws');
const touchServer=new WebSocketServer({noServer:true,maxPayload:1024,perMessageDeflate:false});
srv.on('upgrade',(req,socket,head)=>{
 if(!phone||req.url!=='/input'||req.headers.host!==host||req.headers.origin!==base||
    !ct(req.headers['sec-websocket-protocol'],localKey))return socket.destroy();
 const session=revision;
 touchServer.handleUpgrade(req,socket,head,ws=>{
  ws.on('error',()=>ws.terminate());
  ws.on('close',()=>{if(revision===session)cancelHeld();});
  ws.on('message',(data,binary)=>{
   if(binary||revision!==session||!phone)return ws.close();
   try{handleTouch(JSON.parse(data.toString()),result=>ws.send(JSON.stringify(result)));}
   catch{ws.close();}
  });
 });
});
srv.keepAliveTimeout=5000;srv.headersTimeout=8000;
let exiting=false;
function shutdown(code){
 if(exiting)return;exiting=true;bossClosing=true;windowSizer?.stdin?.end();if(boss?.stdin?.writable)boss.stdin.end();disconnect();srv.close();srv.closeAllConnections();
 const deadline=setTimeout(()=>process.exit(code),3400);
 void scrcpy.close().finally(()=>{clearTimeout(deadline);process.exit(code);});
}
srv.on('error',()=>shutdown(23));
srv.listen(0,LOCAL,()=>{
 host=LOCAL+':'+srv.address().port;base='http://'+host;lastWindow=Date.now();
  if(!managed)console.log(appName+' | '+base);
 if(process.platform==='win32'&&!process.argv.includes('--no-browser')){
  const roots=[process.env['ProgramFiles(x86)'],process.env.ProgramFiles,process.env.LOCALAPPDATA].filter(Boolean);
  const candidates=[
   ...roots.map(d=>path.join(d,'Microsoft','Edge','Application','msedge.exe')),
   ...roots.map(d=>path.join(d,'Google','Chrome','Application','chrome.exe'))
  ];
  const browser=candidates.find(p=>fs.existsSync(p));
  if(!browser){if(!managed)console.error('没有找到已安装的 Edge 或 Chrome。');shutdown(21);return;}
  try{startBoss(browser);}catch{shutdown(22);}
 }
});
setInterval(()=>{
 if(managed&&!bossHidden&&!phone&&!reverse&&!scrcpy.isActive()&&Date.now()-lastWindow>idleMillis){shutdown(0);return;}
 // Keep a live authorized transport independent of Chromium's hidden-tab timers.
 if(phone)emitPhone({type:'ping'});
},3000).unref();
for(const signal of ['SIGINT','SIGTERM'])process.on(signal,()=>shutdown(0));

'use strict';
const fs=require('node:fs'),path=require('node:path');
const {randomBytes,createHmac}=require('node:crypto');
function deviceBook(file){
 let salt=randomBytes(32).toString('hex'),records=[];
 if(file&&fs.existsSync(file)){
  try{
   const data=JSON.parse(fs.readFileSync(file,'utf8'));
   if(/^[0-9a-f]{64}$/.test(data.salt)&&Array.isArray(data.records)){
    salt=data.salt;
    records=data.records.filter(r=>r&&/^[0-9a-f]{64}$/.test(r.id)&&['usb','wireless','lan'].includes(r.mode)&&typeof r.name==='string').slice(0,20);
   }
  }catch{}
 }
 function save(next){
  if(file){
   fs.mkdirSync(path.dirname(file),{recursive:true});
   const temp=file+'.'+randomBytes(6).toString('hex');
   fs.writeFileSync(temp,JSON.stringify({salt,records:next}),{flag:'wx',mode:0o600});
   fs.renameSync(temp,file);
  }
  records=next;
 }
 return {
  identify(mode,hardware,guid,androidId){
   if(!hardware&&!guid&&!androidId)return '';
   return createHmac('sha256',salt).update(JSON.stringify([mode,hardware,guid,androidId])).digest('hex');
  },
  list:()=>records.slice(),
  find:id=>records.find(r=>r.id===id),
  remember(record){
   const others=records.filter(r=>r.id!==record.id);
   save([record,...others.map(r=>record.auto?{...r,auto:false}:r)].slice(0,20));
  },
  bounds(id,bounds){if(records.some(r=>r.id===id))save(records.map(r=>r.id===id?{...r,bounds}:r));},
  forget(id){save(records.filter(r=>r.id!==id));}
 };
}
module.exports={deviceBook};

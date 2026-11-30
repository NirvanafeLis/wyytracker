import { createHash, timingSafeEqual } from 'node:crypto';

const limits = {device_id:64,song_id:32,title:256,artist:256,album:256,cover_url:512,source:32};
const cors = {'access-control-allow-origin':'*','access-control-allow-headers':'Authorization, Content-Type','access-control-allow-methods':'GET, POST, OPTIONS','cache-control':'no-store'};
const reply = (value,status=200) => Response.json(value,{status,headers:cors});
const digest = value => createHash('sha256').update(value).digest('hex');
export const stateKey = device => `wyytracker/state/${digest(device)}.json`;
const lyricKey = id => `wyytracker/lyrics/${digest(id)}.json`;
const track = state => JSON.stringify([state?.song_id,state?.title,state?.artist,state?.status==='stopped']);
const authorized = (request,token) => timingSafeEqual(createHash('sha256').update(request.headers.get('authorization')||'').digest(),createHash('sha256').update(`Bearer ${token}`).digest());

export function validPlayback(value) {
  if(!value||typeof value!=='object'||Array.isArray(value))return false;
  for(const [key,max] of Object.entries(limits))if(value[key]!==undefined&&(typeof value[key]!=='string'||Buffer.byteLength(value[key])>max))return false;
  return ['playing','paused','stopped','unknown'].includes(value.status)&&['position_ms','duration_ms','updated_at'].every(key=>Number.isSafeInteger(value[key])&&value[key]>=0);
}
export function parseLrc(raw) {
  if(typeof raw!=='string')return [];
  const lines=[],regex=/\[(\d{1,3}):(\d{1,2})(?:[.:](\d{1,3}))?\]/g;
  for(const line of raw.split('\n')){
    const text=line.slice(line.lastIndexOf(']')+1).trim();if(!text)continue;
    for(const match of line.matchAll(regex))lines.push({time:Number(match[1])*60000+Number(match[2])*1000+Number((match[3]||'0').padEnd(3,'0')),text});
  }
  return lines.sort((a,b)=>a.time-b.time);
}
async function loadLyrics(id,fetcher) {
  const response=await fetcher(`https://music.163.com/api/song/lyric?id=${encodeURIComponent(id)}&lv=1&kv=1&tv=-1`,{headers:{'User-Agent':'Mozilla/5.0','Referer':'https://music.163.com/'},signal:AbortSignal.timeout(6000)});
  if(!response.ok)throw Error('lyric request failed');
  const length=Number(response.headers.get('content-length'));if(length>1048576)throw Error('lyric too large');
  const raw=await response.text();if(Buffer.byteLength(raw)>1048576)throw Error('lyric too large');
  const data=JSON.parse(raw),translation=new Map(parseLrc(data.tlyric?.lyric).map(line=>[line.time,line.text]));
  return parseLrc(data.lrc?.lyric).map(line=>({t:line.text,tr:translation.get(line.time)||'',time:line.time}));
}
export function createBackend({store,authToken,fetcher=fetch,now=Date.now}) {
  if(typeof authToken!=='string'||authToken.length<24)throw Error('AUTH_TOKEN must contain at least 24 characters');
  const inflight=new Map(),writes=new Map();
  async function lyrics(id) {
    if(inflight.has(id))return inflight.get(id);
    const task=(async()=>{
      const cached=await store.get(lyricKey(id));
      if(cached&&Array.isArray(cached.lines)&&Number.isFinite(cached.cached_at)&&now()-cached.cached_at<86400000)return cached.lines;
      const lines=await loadLyrics(id,fetcher);
      await store.put(lyricKey(id),{lines,cached_at:now()});return lines;
    })();
    inflight.set(id,task);
    try{return await task;}finally{inflight.delete(id);}
  }
  return async function handle(request) {
    try{
      const {pathname,searchParams}=new URL(request.url);
      if(request.method==='OPTIONS')return new Response(null,{status:204,headers:cors});
      if(pathname==='/health'&&request.method==='GET')return reply({ok:true});
      if(pathname==='/update'){
        if(request.method!=='POST')return reply({error:'method_not_allowed'},405);
        if(!authorized(request,authToken))return reply({error:'unauthorized'},401);
        const raw=await request.text();if(Buffer.byteLength(raw)>16384)return reply({error:'too_large'},413);
        let data;try{data=JSON.parse(raw);}catch{return reply({error:'invalid_json'},400);}
        if(!validPlayback(data))return reply({error:'invalid_state'},400);
        const state={};for(const key of [...Object.keys(limits),'status','position_ms','duration_ms','updated_at'])if(data[key]!==undefined)state[key]=data[key];
        state.received_at=now();
        const key=stateKey(state.device_id||'default'),previous=writes.get(key)||Promise.resolve();
        const task=previous.catch(()=>{}).then(()=>store.put(key,state));writes.set(key,task);
        try{await task;}finally{if(writes.get(key)===task)writes.delete(key);}
        return reply({ok:true});
      }
      if(pathname==='/state'){
        if(request.method!=='GET')return reply({error:'method_not_allowed'},405);
        const device=searchParams.get('device')||'default';if(Buffer.byteLength(device)>64)return reply({error:'invalid_device'},400);
        const key=stateKey(device),state=await store.get(key);
        if(!state)return reply({status:'stopped',lyrics:[]});
        if(state.status==='stopped'||!state.song_id)return reply({...state,lyrics:[]});
        let lines=[];try{lines=await lyrics(state.song_id);}catch{}
        const latest=await store.get(key);
        if(!latest)return reply({status:'stopped',lyrics:[]});
        return reply({...latest,lyrics:track(latest)===track(state)?lines:[]});
      }
      return reply({error:'not_found'},404);
    }catch{return reply({error:'storage_unavailable'},503);}
  };
}

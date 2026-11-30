(() => {
  const $ = id => document.getElementById(id);
  const qs = new URLSearchParams(location.search);
  const native = window.chrome?.webview;
  const overlay = !!$('overlay');
  const preview = qs.has('preview');
  const local = ['localhost','127.0.0.1'].includes(location.hostname);
  const worker = (qs.get('worker') || (!native && !local && location.protocol==='https:' ? location.origin : '')).replace(/\/$/,'');
  let savedDevice='';try{savedDevice=localStorage.getItem('wyytracker.remote.device')||'';}catch{}
  const device = qs.get('device') || savedDevice || 'desktop-001';
  let data = {}, lines = [], linesKey = '', trackKey = '', active = -2, received = performance.now();
  let streamConnected = false, lastEventAt = 0, polling = false, stopped = false;
  const fmt = ms => {const s=Math.max(0,Math.floor((ms||0)/1000)); return `${Math.floor(s/60)}:${String(s%60).padStart(2,'0')}`;};
  const text=(id,t)=>{const node=$(id),value=String(t??'');if(node&&node.textContent!==value)node.textContent=value;};
  const hidden=(node,value)=>{if(node&&node.hidden!==value)node.hidden=value;};
  const attr=(node,key,value)=>{if(node&&node.getAttribute(key)!==value)node.setAttribute(key,value);};
  function notice(message){if(!$('notice'))return;text('notice',message);$('notice').hidden=false;clearTimeout(notice.timer);notice.timer=setTimeout(()=>{$('notice').hidden=true;},9000);}
  function lyrics(value){
    const next=Array.isArray(value)?value.filter(x=>x&&typeof x.t==='string'&&Number.isFinite(x.time)).sort((a,b)=>a.time-b.time):[];
    const signature=JSON.stringify(next);
    if(signature===linesKey){const empty=$('lyrics')?.querySelector('.lyrics-empty');if(empty){const value=data.title&&data.status!=='stopped'?'纯音乐或暂无歌词':'等待播放';if(empty.textContent!==value)empty.textContent=value;}return;}
    linesKey=signature;lines=next;active=-2;
    if(!$('lyrics'))return;
    $('lyrics').replaceChildren();
    if(!lines.length){const empty=document.createElement('div');empty.className='lyrics-empty';empty.textContent=data.title&&data.status!=='stopped'?'纯音乐或暂无歌词':'等待播放';$('lyrics').append(empty);return;}
    for(const item of lines){const row=document.createElement('div');row.className='lyric-line';const original=document.createElement('div');original.textContent=item.t;row.append(original);if(item.tr){const tr=document.createElement('div');tr.className='lyric-translation';tr.textContent=item.tr;row.append(tr);}$('lyrics').append(row);}
  }
  function receive(value){
    if(!value||typeof value!=='object')return;
    const key=String(value.song_id||'')+'|'+String(value.title||'')+'|'+String(value.artist||'');
    const changed=key!==trackKey||value.status==='stopped'&&data.status!=='stopped';
    data=value;
    if(changed){trackKey=key;active=-2;lyrics([]);}received=performance.now()-Math.min(30000,Math.max(0,Number(data.received_at)-Number(data.updated_at)||0));
    if('lyrics' in value) lyrics(value.status==='stopped'?[]:value.lyrics);
    if(!Number.isFinite(data.position_ms)) data.position_ms=0;
    const hasSong=!!data.title&&data.status!=='stopped';
    text('title',hasSong?data.title:'暂无播放');
    text('artist',hasSong?data.artist:'');
    text('album',hasSong?data.album:'');
    const cover=$('cover');
    if(cover){const src=hasSong&&/^https?:\/\//i.test(data.cover_url||'')?data.cover_url:'';if(src!==cover.dataset.source){cover.dataset.source=src;cover.hidden=!src;if(src)cover.src=src;else cover.removeAttribute('src');}}
    const sources={fm:'私人 FM',playlist:'歌单',daily:'每日推荐',single:'单曲',album:'专辑',radio:'电台'};text('mode',sources[data.source]||'');
    if($('cloud-text')){
      const cloud=data.cloud; text('cloud-text',native?(cloud==='connected'?'云端已连接':cloud==='disconnected'?'云端连接中断 · 本地同步正常':'本地模式 · 云端未配置'):'远程同步');
      const dot=$('cloud-dot'),cloudKey=cloud||'';if(dot.dataset.cloud!==cloudKey){dot.style.background=cloud==='disconnected'?'#c58b6b':'#62a68d';dot.dataset.cloud=cloudKey;}hidden($('cloud-retry'),!native||cloud!=='disconnected');
      attr($('cloud-text'),'title',data.cloud_error||'');
    }
    tick();
  }
  function tick(){
    const stale=!native&&!preview&&data.received_at&&Date.now()-data.received_at>30000;
    const hasSong=!!data.title&&data.status!=='stopped';
    const playing=hasSong&&data.status==='playing'&&!stale;
    const elapsed=playing?Math.max(0,performance.now()-received):0;
    let pos=Math.max(0,Number(data.position_ms)||0)+elapsed;
    const dur=Math.max(0,Number(data.duration_ms)||0);if(dur)pos=Math.min(pos,dur);
    text('status',!hasSong?'等待播放':stale?'设备离线':playing?'正在播放':data.status==='paused'?'已暂停':'已停止');
    text('pos',fmt(pos));text('dur',fmt(dur));const ratio=dur?Math.min(100,pos/dur*100):0;
    const fill=$('fill'),width=Number(ratio.toFixed(3))+'%';if(fill&&fill.style.width!==width)fill.style.width=width;
    const progress=document.querySelector('[role=progressbar]');attr(progress,'aria-valuenow',String(Math.round(ratio)));
    $('card')?.classList.toggle('playing',playing);
    if(overlay) hidden($('overlay'),!!window.overlayOptions?.hidePaused&&!playing);
    let idx=-1;for(let i=0;i<lines.length;i++){if(lines[i].time<=pos)idx=i;else break;}
    if(!hasSong)idx=-1;
    if(overlay){text('current-lyric',!hasSong?'等待播放':!lines.length?'纯音乐或暂无歌词':idx<0?'前奏':lines[idx].t);text('translation',idx>=0?lines[idx]?.tr:'');}
    else {if(idx===active)return;active=idx;const rows=$('lyrics')?.querySelectorAll('.lyric-line');rows?.forEach((row,i)=>row.classList.toggle('active',i===idx));if(idx>=0&&rows?.[idx]){const box=$('lyrics'),row=rows[idx];const top=box.scrollTop+row.getBoundingClientRect().top-box.getBoundingClientRect().top-box.clientHeight/2+row.clientHeight/2;box.scrollTo({top,behavior:matchMedia('(prefers-reduced-motion:reduce)').matches?'auto':'smooth'});}}
  }
  if($('cover'))$('cover').addEventListener('error',()=>{$('cover').hidden=true;});
  if(overlay){OverlayStyle.apply(OverlayStyle.read());window.addEventListener('storage',e=>{if(e.key===OverlayStyle.key){OverlayStyle.apply(OverlayStyle.read());tick();}});}
  if(preview){
    document.body.classList.add('preview');
    receive({song_id:'preview',title:'曲名在这里显示',artist:'歌手在这里显示',status:'paused',position_ms:67000,duration_ms:240000,lyrics:[{time:0,t:'歌词在这里显示',tr:'译文在这里显示'}]});
    window.addEventListener('message',e=>{if(e.source===parent&&e.origin===location.origin&&e.data?.type==='preview-style'){OverlayStyle.apply(e.data.style);tick();}});
    parent.postMessage({type:'preview-ready'},location.origin);
  }else if(native){
    native.addEventListener('message',e=>{const m=e.data;if(m?.type==='lyrics'){lyrics(m.lines);tick();}else if(m?.type==='error'){notice(m.message);}else if(m?.type==='overlay_style'){if(overlay){OverlayStyle.apply(m.style);tick();}}else if(m?.type==='state'){receive(m);}});
    if(location.protocol!=='file:')native.postMessage({type:'ready'});
  }else if(local||worker){
    const base=local?'':worker;
    const suffix='?device='+encodeURIComponent(device);
    const pull=async()=>{if(polling||stopped)return;polling=true;try{const r=await fetch(base+'/state'+suffix,{cache:'no-store',signal:AbortSignal.timeout(8000)});if(!r.ok)throw Error('HTTP '+r.status);receive(await r.json());}catch{if(!overlay)notice('暂时无法连接服务，正在自动重试。');}finally{polling=false;}};
    pull();const timer=setInterval(()=>{if(local||!streamConnected||performance.now()-lastEventAt>10000)pull();},local?500:3000);
    let es;if(!local){es=new EventSource(base+'/events'+suffix);es.onmessage=e=>{try{receive(JSON.parse(e.data));streamConnected=true;lastEventAt=performance.now();}catch{}};es.onerror=()=>{streamConnected=false;};}
    let styleTimer;if(local&&overlay){let last='';const getStyle=async()=>{try{const r=await fetch('/overlay-style',{cache:'no-store'});if(!r.ok)return;const s=await r.text();if(s!==last){last=s;OverlayStyle.apply(JSON.parse(s));tick();}}catch{}};getStyle();styleTimer=setInterval(getStyle,1000);}
    addEventListener('pagehide',()=>{stopped=true;clearInterval(timer);clearInterval(styleTimer);es?.close();});
  }
  if(!preview)setInterval(tick,100);
  if(!native&&!local){const link=document.querySelector('.connection a');if(link){link.href='remote.html';link.textContent='远程配置 ↗';}}
  const floatingToggle=$('floating-toggle');
  if(floatingToggle&&!native&&!local){floatingToggle.textContent='远程配置';floatingToggle.title='配置远程展示';}
  floatingToggle?.addEventListener('click',()=>{if(native)native.postMessage({type:'toggle_floating'});else location.href='remote.html';});
  if(native&&floatingToggle)native.addEventListener('message',e=>{if(e.data?.type==='floating_config')floatingToggle.setAttribute('aria-pressed',String(!!e.data.floating?.enabled));else if(e.data?.type==='floating_saved'&&!e.data.ok)notice('保存失败，请检查磁盘空间和文件权限。');});
  $('cloud-retry')?.addEventListener('click',()=>native?.postMessage({type:'retry'}));
})();

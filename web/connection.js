(() => {
  const $=id=>document.getElementById(id),native=window.chrome?.webview;
  const hint=(id,message)=>{$(id).textContent=message;};
  let connecting=false,currentVersion=null,configured=false,lastResult='';
  const output=$('connection-console');
  function log(message,kind=''){
    const row=document.createElement('div');row.className=kind;row.textContent=message;output.append(row);
    while(output.children.length>100)output.firstChild.remove();
    output.scrollTop=output.scrollHeight;
  }
  function entry(value){
    if(!configured||!value||typeof value!=='object')return;
    if(currentVersion!==value.version){currentVersion=value.version;lastResult='';output.replaceChildren();}
    const routine=!value.forced&&(value.phase===1?value.status==='connected':value.status==='connected'&&lastResult==='connected');
    connecting=value.phase===1&&!routine;
    const code=value.http_status?' · HTTP '+value.http_status:'';
    const message=connecting?(value.forced?'手动重试 / 配置应用：正在连接并上传…':'自动同步 / 重试：正在连接并上传…'):value.status==='connected'?'上传成功，云端已连接'+code:'连接失败'+code+'：'+(value.error||'未知错误')+'；将继续自动重试';
    if(!routine)log('['+value.time+'] '+message,connecting?'log-pending':value.status==='connected'?'':'log-error');
    if(value.phase!==1)lastResult=value.status;
    $('connection-status').textContent=connecting?'正在连接…':value.status==='connected'?'已连接':'连接失败 · 自动重试中';
    $('connection-retry').disabled=connecting;
  }
  $('connection-retry').addEventListener('click',()=>{if(!native)return;log('> 已请求立即重试','log-pending');native.postMessage({type:'retry'});});
  $('connection-clear').addEventListener('click',()=>output.replaceChildren());
  if(native)native.addEventListener('message',e=>{
    const m=e.data;
    if(m?.type==='connection_event')entry(m.entry);
    else if(m?.type==='connection_history'){output.replaceChildren();currentVersion=null;for(const value of m.entries||[])entry(value);}
    else if(m?.type==='config'){
      configured=!!m.config?.worker_url;
      $('connection-retry').disabled=!configured;
      if(!configured){connecting=false;currentVersion=null;output.replaceChildren();log('> 尚未配置服务地址，保存连接设置后自动启动。');$('connection-status').textContent='未配置';}
    }else if(m?.type==='settings_saved'&&m.ok){connecting=false;currentVersion=null;output.replaceChildren();configured=!!$('worker_url').value.trim();$('connection-status').textContent=configured?'等待连接…':'未配置';$('connection-retry').disabled=!configured;log(configured?'> 连接设置已保存，等待上传结果…':'> 远程连接已取消配置。');}
    else if(m?.type==='state'){
      if(m.cloud==='not_configured'){$('connection-status').textContent='未配置';$('connection-retry').disabled=true;}
      else if(!connecting){$('connection-retry').disabled=false;$('connection-status').textContent=m.cloud==='connected'?'已连接':'连接失败 · 自动重试中';}
    }
  });
  $('import-connection').addEventListener('click',()=>{try{const value=JSON.parse($('connection-import').value);if(!value||typeof value!=='object'||Array.isArray(value))throw Error();for(const key of ['worker_url','device_token','device_id'])if(typeof value[key]!=='string'||/[\r\n]/.test(value[key])||new TextEncoder().encode(value[key]).length>({worker_url:255,device_token:127,device_id:63}[key]))throw Error();const url=new URL(value.worker_url);if(url.protocol!=='https:'||url.username||url.password||url.search||url.hash||url.pathname!=='/'||!value.device_id)throw Error();for(const key of ['worker_url','device_token','device_id'])$(key).value=value[key];$('connection-import').value='';$('cloud-form').requestSubmit();}catch{hint('cloud-hint','连接配置无效，请从远程网站重新复制。');}});
  $('cloud-form').addEventListener('submit',e=>{e.preventDefault();const url=$('worker_url').value.trim().replace(/\/+$/,'');if(url&&!/^https:\/\//i.test(url)){hint('cloud-hint','请使用 https:// 开头的服务地址。');return;}const payload={type:'settings',worker_url:url,device_token:$('device_token').value.trim(),device_id:$('device_id').value.trim()||'desktop-001',device_name:$('device_name').value.trim()||'wyytracker',proxy:$('proxy').value.trim(),startup_mode:$('startup_mode').value};if(Object.values(payload).some(v=>typeof v==='string'&&/[\r\n]/.test(v))){hint('cloud-hint','配置不能含有换行。');return;}if(native){native.postMessage(payload);hint('cloud-hint','正在保存…');}else hint('cloud-hint','请在桌面程序中保存连接设置。');});
  if(native){
    native.addEventListener('message',e=>{const m=e.data;if(m?.type==='config'){for(const key of ['worker_url','device_token','device_id','device_name','proxy','startup_mode'])if(m.config?.[key]!==undefined)$(key).value=m.config[key];}else if(m?.type==='settings_saved'){hint('cloud-hint',m.ok?'已保存，云端转发将随程序持续运行':'保存失败，请检查 config.ini 的写入权限');}else if(m?.type==='error')hint('cloud-hint',m.message);});
    if(location.protocol!=='file:')native.postMessage({type:'ready'});
  }else{$('device_id').value='desktop-001';$('connection-status').textContent='请在桌面软件中查看';$('connection-retry').disabled=true;log('> 连接日志仅在桌面软件中提供。');}
})();

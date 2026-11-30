(() => {
  const $=id=>document.getElementById(id), origin=location.origin;
  const key='wyytracker.remote.device';
  $('endpoint').value=origin;
  try{$('remote-device').value=localStorage.getItem(key)||'desktop-001';}catch{}
  function links(){
    const device=$('remote-device').value.trim()||'desktop-001';
    const suffix='?device='+encodeURIComponent(device);
    $('player-link').value=origin+'/index.html'+suffix;
    $('overlay-link').value=origin+'/overlay.html'+suffix;
    $('view').href=$('player-link').value;
    $('overlay-view').href=$('overlay-link').value;
  }
  $('remote-device').addEventListener('input',links);links();
  $('remote-form').addEventListener('submit',async event=>{
    event.preventDefault();
    const device=$('remote-device').value.trim(), token=$('remote-token').value.trim();
    if(location.protocol!=='https:'||!device||/[\r\n]/.test(device+token)||new TextEncoder().encode(device).length>63||new TextEncoder().encode(token).length>127){$('remote-hint').textContent='请使用 HTTPS 网站，并检查设备标识和令牌的长度。';return;}
    try{localStorage.setItem(key,device);}catch{}
    const config=JSON.stringify({worker_url:origin,device_id:device,device_token:token});
    const output=$('connection-output');
    try{await navigator.clipboard.writeText(config);output.value='';output.hidden=true;$('remote-hint').textContent='已复制。在桌面软件的云端转发区域粘贴，再点“导入并保存”。';}
    catch{output.hidden=false;output.value=config;output.select();$('remote-hint').textContent='请按 Ctrl+C 复制，再到软件导入并保存。';}
  });
})();

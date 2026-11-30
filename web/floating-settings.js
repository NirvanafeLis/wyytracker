(() => {
  const $=id=>document.getElementById(id),native=window.chrome?.webview;
  const defaults={enabled:false,topmost:true,locked:false,translation:true,showInfo:true,fontFamily:'Microsoft YaHei',fontSize:40,fontWeight:700,outline:2,align:'center',color:'#ffffff',translationColor:'#c4b5fd',mode:'lyrics',translationSize:24,lyricOpacity:100,translationOpacity:100};
  const keys=Object.keys(defaults);
  let saved={...defaults},pending=null,dirty=false,timer;
  const hint=message=>{$('floating-hint').textContent=message;};
  function modeFields(){const lyrics=$('floating-mode').value==='lyrics';for(const key of ['translation','translationColor','translationSize','translationOpacity'])$('floating-'+key).disabled=!lyrics;}
  function outputs(){for(const [key,suffix] of [['fontSize',' px'],['translationSize',' px'],['lyricOpacity','%'],['translationOpacity','%']])$('floating-'+key+'-value').value=$('floating-'+key).value+suffix;}
  function fill(value){for(const key of keys){const field=$('floating-'+key);if(field.type==='checkbox')field.checked=!!value[key];else field.value=value[key];}outputs();modeFields();}
  function collect(){const value={};for(const key of keys){const field=$('floating-'+key);value[key]=field.type==='checkbox'?field.checked:typeof defaults[key]==='number'?Number(field.value):field.value.trim();}return value;}
  function send(){
    clearTimeout(timer);
    if(pending||!dirty)return;
    const value=collect();
    $('floating-fontFamily').setAttribute('aria-invalid',String(!value.fontFamily));
    if(!value.fontFamily){hint('');return;}
    if(!native)return;
    pending=value;hint('正在保存…');native.postMessage({type:'floating_settings',floating:value});
  }
  for(const key of keys){const field=$('floating-'+key);field.addEventListener('input',()=>{dirty=true;modeFields();outputs();clearTimeout(timer);timer=setTimeout(send,180);});field.addEventListener('change',send);}
  fill(defaults);
  if(native){native.addEventListener('message',e=>{
    const m=e.data;
    if(m?.type==='floating_config'){
      saved={...defaults,...m.floating};
      if(!pending&&!dirty)fill(saved);
    }else if(m?.type==='floating_saved'){
      const sent=pending;pending=null;
      if(m.ok){dirty=sent?JSON.stringify(collect())!==JSON.stringify(sent):false;hint('');if(dirty)send();}
      else{dirty=false;fill(saved);hint('保存失败，请检查磁盘空间和文件权限。');}
    }
  });if(location.protocol!=='file:')native.postMessage({type:'ready'});}else{for(const key of keys)$('floating-'+key).disabled=true;}
  addEventListener('pagehide',()=>{clearTimeout(timer);send();});
})();

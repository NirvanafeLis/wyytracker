(() => {
  const $=id=>document.getElementById(id), native=window.chrome?.webview, O=OverlayStyle;
  const styleKeys=Object.keys(O.defaults);
  let saved=O.read(), dirty=false, pendingStyle=null, imageData=saved.backgroundImage.startsWith('data:')?saved.backgroundImage:'';
  const hint=(id,message)=>{$(id).textContent=message;};
  function fill(s){for(const key of styleKeys){const field=$(key);if(field.type==='checkbox')field.checked=s[key];else field.value=key==='backgroundImage'&&s[key].startsWith('data:')?'':s[key];}imageData=s.backgroundImage.startsWith('data:')?s.backgroundImage:'';$('backgroundImage').placeholder=imageData?'已选择本地图片（输入网址可替换）':'https://… 或选择本地图片';preview();}
  function collect(){const s={};for(const key of styleKeys){const field=$(key);s[key]=field.type==='checkbox'?field.checked:field.value;}s.backgroundImage=$('backgroundImage').value.trim()||imageData;return O.normalize(s);}
  function preview(){const s=collect();for(const key of ['titleSize','lyricSize','translationSize'])$(key+'Value').value=s[key]+' px';for(const key of ['opacity','lyricOpacity','translationOpacity'])$(key+'Value').value=s[key]+'%';$('preview').contentWindow?.postMessage({type:'preview-style',style:s},location.origin);}
  function edited(){dirty=true;hint('style-hint','有未保存的外观修改');preview();}
  for(const key of styleKeys)$(key).addEventListener('input',edited);
  $('preview').addEventListener('load',preview);
  window.addEventListener('message',e=>{if(e.source===$('preview').contentWindow&&e.origin===location.origin&&e.data?.type==='preview-ready')preview();});
  fill(saved);
  $('reset-style').addEventListener('click',()=>{fill(O.defaults);edited();});
  $('save-style').addEventListener('click',()=>{const style=collect();try{if(native){if(pendingStyle)return;pendingStyle=style;$('save-style').disabled=true;native.postMessage({type:'overlay_style',json:JSON.stringify(style)});hint('style-hint','正在保存…');}else{O.save(style);saved=style;dirty=false;hint('style-hint','已保存到此浏览器');}}catch(e){pendingStyle=null;$('save-style').disabled=false;hint('style-hint','保存失败：'+e.message);}});
  $('pick-image').addEventListener('click',()=>$('image-file').click());
  $('clear-image').addEventListener('click',()=>{imageData='';$('backgroundImage').value='';$('backgroundImage').placeholder='https://… 或选择本地图片';edited();});
  $('image-file').addEventListener('change',async e=>{const file=e.target.files[0];if(!file)return;if(file.size>1024*1024||!/^image\/(png|jpeg|gif|webp)$/.test(file.type)){hint('style-hint','请选择 1 MB 以内的 PNG、JPG、WebP 或 GIF。');return;}const reader=new FileReader();reader.onload=()=>{imageData=String(reader.result);$('backgroundImage').value='';$('backgroundImage').placeholder='已选择：'+file.name;edited();};reader.onerror=()=>hint('style-hint','无法读取图片');reader.readAsDataURL(file);});
  $('popout').addEventListener('click',()=>native?native.postMessage({type:'open_overlay'}):window.open('overlay.html','wyytrackerOBS','width=960,height=360'));
  $('copy-obs').addEventListener('click',async()=>{if(!$('obs-url').value.startsWith('http'))return;try{await navigator.clipboard.writeText($('obs-url').value);hint('local-hint','已复制。请粘贴到 OBS「浏览器」来源的网址中。');}catch{$('obs-url').select();hint('local-hint','请按 Ctrl+C 复制地址。');}});
  if(native){native.addEventListener('message',e=>{const m=e.data;if(m?.type==='config'){for(const [key,value] of Object.entries(m.config||{})){if(!$(key))continue;if($(key).type==='checkbox')$(key).checked=!!value;else $(key).value=value;}if(!dirty&&!pendingStyle&&m.style){saved=O.normalize(m.style);fill(saved);}if(m.local_url){$('obs-url').value=m.local_url;}else{$('obs-url').value='本地服务未启动';hint('local-hint','本地端口 18765 可能被占用；独立窗口仍可正常捕获。');} }else if(m?.type==='style_saved'){const sent=pendingStyle;pendingStyle=null;$('save-style').disabled=false;if(m.ok&&sent){saved=sent;try{O.save(saved);}catch{}dirty=JSON.stringify(collect())!==JSON.stringify(saved);hint('style-hint',dirty?'有未保存的外观修改':'已保存');}else if(!m.ok)hint('style-hint','保存失败，请检查磁盘空间和文件权限。');}else if(m?.type==='error')hint('style-hint',m.message);});if(location.protocol!=='file:')native.postMessage({type:'ready'});}else{$('obs-url').value='请在桌面程序内查看本地地址';}
})();

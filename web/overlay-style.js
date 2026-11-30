(() => {
  const defaults = {layout:'card',fontFamily:'Segoe UI, Microsoft YaHei, sans-serif',titleSize:24,lyricSize:34,translationSize:16,lyricOpacity:100,translationOpacity:65,background:'#181825',opacity:80,color:'#ffffff',accent:'#c4b5fd',backgroundImage:'',showCover:true,showProgress:true,showTranslation:true,hidePaused:false,customCSS:''};
  const key = 'wyytracker.overlay.v1';
  const clamp = (v,min,max,fallback) => Number.isFinite(Number(v)) ? Math.min(max,Math.max(min,Number(v))) : fallback;
  function normalize(value) {
    const v = value && typeof value === 'object' ? value : {};
    const s = {...defaults,...v};
    s.layout = ['card','minimal','banner'].includes(s.layout) ? s.layout : 'card';
    s.titleSize = clamp(s.titleSize,12,80,24); s.lyricSize = clamp(s.lyricSize,14,100,34); s.opacity = clamp(s.opacity,0,100,80);
    s.translationSize = clamp(s.translationSize,10,100,16); s.lyricOpacity = clamp(s.lyricOpacity,0,100,100); s.translationOpacity = clamp(s.translationOpacity,0,100,65);
    for (const k of ['background','color','accent']) if (!/^#[a-f0-9]{6}$/i.test(s[k])) s[k] = defaults[k];
    s.fontFamily = String(s.fontFamily || defaults.fontFamily).slice(0,512);
    s.customCSS = String(s.customCSS || '').slice(0,65536);
    s.backgroundImage = String(s.backgroundImage || '').slice(0,2000000);
    if (s.backgroundImage && !/^(https?:\/\/|data:image\/(png|jpeg|webp|gif);base64,)/i.test(s.backgroundImage)) s.backgroundImage = '';
    for (const k of ['showCover','showProgress','showTranslation','hidePaused']) s[k] = typeof s[k] === 'boolean' ? s[k] : defaults[k];
    return s;
  }
  function read(){try{return normalize(JSON.parse(localStorage.getItem(key) || '{}'));}catch{return {...defaults};}}
  function save(s){localStorage.setItem(key,JSON.stringify(normalize(s)));}
  function apply(value){
    const s = normalize(value), root = document.documentElement, box = document.getElementById('overlay');
    if (!box) return;
    for (const [k,v] of Object.entries({'--overlay-bg':s.background,'--overlay-opacity':s.opacity/100,'--overlay-color':s.color,'--overlay-accent':s.accent,'--title-size':s.titleSize+'px','--lyric-size':s.lyricSize+'px','--overlay-font':s.fontFamily,'--overlay-image':s.backgroundImage ? 'url('+JSON.stringify(s.backgroundImage)+')' : 'none'})) root.style.setProperty(k,v);
    box.dataset.layout=s.layout;
    root.style.setProperty('--translation-size',s.translationSize+'px');root.style.setProperty('--lyric-opacity',s.lyricOpacity/100);root.style.setProperty('--translation-opacity',s.translationOpacity/100);
    box.classList.toggle('no-cover',!s.showCover); box.classList.toggle('no-progress',!s.showProgress); box.classList.toggle('no-translation',!s.showTranslation);
    let css=document.getElementById('user-css'); if(!css){css=document.createElement('style');css.id='user-css';document.head.append(css);} css.textContent=s.customCSS;
    window.overlayOptions=s;
  }
  window.OverlayStyle={defaults,normalize,read,save,apply,key};
})();

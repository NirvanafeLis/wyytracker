(() => {
  const key = 'wyytracker.app-theme.v1';
  const defaults = {mode:'system', accent:'#6556D9'};
  const system = matchMedia('(prefers-color-scheme: dark)');
  const normalize = value => {
    const raw = String(value?.accent ?? '').trim().replace(/^#/, '');
    const hex = /^[0-9a-f]{3}$/i.test(raw) ? raw.split('').map(c => c + c).join('') : raw;
    return {mode:['system','light','dark'].includes(value?.mode) ? value.mode : defaults.mode,
      accent:/^[0-9a-f]{6}$/i.test(hex) ? '#' + hex.toUpperCase() : defaults.accent};
  };
  function read() {
    try { return normalize(JSON.parse(localStorage.getItem(key))); }
    catch { return {...defaults}; }
  }
  const rgb = hex => hex.slice(1).match(/../g).map(c => parseInt(c,16));
  const hex = color => '#' + color.map(c => Math.round(c).toString(16).padStart(2,'0')).join('');
  const mix = (a,b,ratio) => a.map((c,i) => c*(1-ratio)+b[i]*ratio);
  const luminance = color => color.map(c => {
    const v=c/255; return v<=0.04045 ? v/12.92 : ((v+0.055)/1.055)**2.4;
  }).reduce((sum,c,i) => sum+c*[0.2126,0.7152,0.0722][i],0);
  const contrast = (a,b) => (Math.max(luminance(a),luminance(b))+0.05)/(Math.min(luminance(a),luminance(b))+0.05);
  let current = read();
  let nativeDark;
  function apply(value) {
    current=normalize(value);
    const dark=current.mode==='dark'||current.mode==='system'&&system.matches;
    const surface=dark?[32,33,38]:[255,255,255], accent=rgb(current.accent);
    const white=[255,255,255], black=[0,0,0], target=dark?white:black;
    const soft=mix(surface,accent,dark?0.22:0.12);
    let ink=accent;
    for(let i=1;i<=100&&Math.min(contrast(ink,surface),contrast(ink,soft))<4.5;i++) ink=mix(accent,target,i/100);
    const onAccent=contrast(white,accent)>=contrast(black,accent)?white:black;
    const root=document.documentElement;
    root.dataset.theme=dark?'dark':'light';
    root.style.setProperty('--accent',current.accent);
    root.style.setProperty('--accent-text',hex(ink));
    root.style.setProperty('--on-accent',hex(onAccent));
    root.style.setProperty('--accent-hover',hex(mix(accent,onAccent===white?black:white,0.08)));
    root.style.setProperty('--soft',hex(soft));
    if(nativeDark!==dark){window.chrome?.webview?.postMessage({type:'app_theme',dark});nativeDark=dark;}
    window.dispatchEvent(new CustomEvent('app-theme-change',{detail:{...current}}));
    return {...current};
  }
  function save(value) {
    const next=normalize(value);
    localStorage.setItem(key,JSON.stringify(next));
    return apply(next);
  }
  window.AppTheme={defaults,normalize,read,save,apply,get current(){return {...current};}};
  system.addEventListener('change',()=>{if(current.mode==='system')apply(current);});
  window.addEventListener('storage',event=>{if(event.key===key||event.key===null)apply(read());});
  apply(current);
})();

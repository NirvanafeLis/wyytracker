(() => {
  const mode=document.getElementById('theme-mode');
  const color=document.getElementById('theme-color');
  const input=document.getElementById('theme-hex');
  const hint=document.getElementById('theme-hint');
  function fill(value) {
    mode.value=value.mode;
    color.value=value.accent;
    input.value=value.accent;
    input.removeAttribute('aria-invalid');
  }
  function save(accent) {
    try { AppTheme.save({mode:mode.value,accent});hint.textContent=''; }
    catch { hint.textContent='保存失败，请检查磁盘空间和文件权限。'; }
  }
  mode.addEventListener('change',()=>save(AppTheme.current.accent));
  color.addEventListener('input',()=>save(color.value));
  input.addEventListener('input',()=>{
    const valid=/^#?(?:[0-9a-f]{3}|[0-9a-f]{6})$/i.test(input.value.trim());
    if(!valid){input.setAttribute('aria-invalid','true');return;}
    const raw=input.value;
    save(input.value);
    input.value=raw;
    input.removeAttribute('aria-invalid');
  });
  input.addEventListener('blur',()=>fill(AppTheme.current));
  input.addEventListener('keydown',event=>{if(event.key==='Enter'){event.preventDefault();input.blur();}});
  window.addEventListener('app-theme-change',event=>fill(event.detail));
  fill(AppTheme.current);
})();

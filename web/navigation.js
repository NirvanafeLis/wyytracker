(() => {
  const sidebar = document.querySelector('.sidebar');
  if (!sidebar) return;
  const remote = !window.chrome?.webview && location.protocol==='https:' && location.hostname!=='app.wyytracker.local';
  const file=location.pathname.split('/').pop();
  const current=remote?(file==='index.html'?'music':'remote'):({'settings.html':'theme','floating.html':'floating','obs.html':'obs','connection.html':'connection','about.html':'about'}[file]||'music');
  const items=remote?[
    {id:'music',href:'index.html',label:'正在播放'},
    {id:'remote',href:'remote.html',label:'远程配置'}
  ]:[
    {id:'music',href:'index.html',label:'正在播放'},
    {id:'theme',href:'settings.html',label:'软件主题'},
    {id:'floating',href:'floating.html',label:'悬浮歌词'},
    {id:'obs',href:'obs.html',label:'OBS 抓取'},
    {id:'connection',href:'connection.html',label:'远程连接'},
    {id:'about',href:'about.html',label:'关于'}
  ];
  sidebar.setAttribute('aria-label','主导航');
  const nav = document.createElement('nav');
  nav.className = 'primary-nav';
  for (const item of items) {
    const link = document.createElement('a');
    link.className = 'nav-item' + (item.id === current ? ' selected' : '');
    link.href = item.href;
    if (item.id === current) link.setAttribute('aria-current','page');
    const label = document.createElement('span');
    label.className = 'nav-label'; label.textContent = item.label;
    link.append(label); nav.append(link);
  }
  sidebar.replaceChildren(nav);
})();

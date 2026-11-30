(() => {
  const native = window.chrome?.webview;
  if (!native) return;
  const dialog = document.createElement('dialog');
  dialog.className = 'close-dialog';
  dialog.setAttribute('aria-labelledby', 'close-title');
  const title = document.createElement('h2');
  title.id = 'close-title';
  title.textContent = '要关闭 wyytracker 吗？';
  const actions = document.createElement('div');
  actions.className = 'close-dialog-actions';
  const finish = action => {
    if (!dialog.open) return;
    dialog.close();
    native.postMessage({type:'close_action', action});
  };
  for (const [action, label] of [['exit','彻底退出'], ['tray','最小化到托盘']]) {
    const button = document.createElement('button');
    button.type = 'button';
    button.className = 'button' + (action === 'tray' ? ' primary' : '');
    button.textContent = label;
    if (action === 'tray') button.autofocus = true;
    button.addEventListener('click', () => finish(action));
    actions.append(button);
  }
  dialog.append(title, actions);
  document.body.append(dialog);
  dialog.addEventListener('cancel', event => {
    event.preventDefault();
    finish('cancel');
  });
  native.addEventListener('message', event => {
    if (event.data?.type === 'close_requested' && !dialog.open) dialog.showModal();
  });
})();

(() => {
  const native=window.chrome?.webview;
  if(native){
    for(const link of document.querySelectorAll('[data-author-link]'))link.addEventListener('click',event=>{event.preventDefault();native.postMessage({type:'author_link',link:link.dataset.authorLink});});
    if(location.protocol!=='file:')native.postMessage({type:'ready'});
  }
  const avatar=document.querySelector('.author-avatar');
  const speed=rate=>{for(const animation of avatar.getAnimations())animation.updatePlaybackRate(rate);};
  avatar.addEventListener('pointerenter',()=>speed(2));
  avatar.addEventListener('pointerleave',()=>speed(1));
  document.getElementById('author-avatar').addEventListener('error',event=>{event.currentTarget.hidden=true;});
  const canvas=document.getElementById('author-fireworks'),context=canvas.getContext('2d');
  const motion=matchMedia('(prefers-reduced-motion: reduce)');
  if(!context||motion.matches)return;
  let width=0,height=0,frame=0,previous=0,start=0,launched=0,particles=[];
  const colors=['#60a5fa','#a78bfa','#f472b6','#fbbf24','#34d399'];
  function resize(){const bounds=canvas.getBoundingClientRect(),ratio=Math.min(devicePixelRatio||1,2);width=bounds.width;height=bounds.height;canvas.width=Math.round(width*ratio);canvas.height=Math.round(height*ratio);context.setTransform(ratio,0,0,ratio,0,0);}
  function burst(side){
    const origin=side?width-12:12;
    for(let i=0;i<65;i++){
      const angle=(side?-Math.PI*.77:-Math.PI*.23)+(Math.random()-.5)*1.25,speed=140+Math.random()*360;
      particles.push({x:origin,y:height-8,vx:Math.cos(angle)*speed,vy:Math.sin(angle)*speed,life:0,duration:1.4+Math.random()*1.1,color:colors[Math.floor(Math.random()*colors.length)],size:1.5+Math.random()*2});
    }
  }
  function stop(){cancelAnimationFrame(frame);particles=[];context.clearRect(0,0,width,height);window.removeEventListener('resize',resize);}
  function draw(now){
    if(!start)start=now;
    const age=now-start,dt=Math.min((now-(previous||now))/1000,.04);previous=now;
    while(launched<3&&age>=launched*650){burst(0);burst(1);launched++;}
    context.clearRect(0,0,width,height);
    particles=particles.filter(p=>p.life<p.duration);
    for(const p of particles){p.life+=dt;p.vy+=210*dt;p.x+=p.vx*dt;p.y+=p.vy*dt;context.globalAlpha=Math.max(0,1-p.life/p.duration);context.fillStyle=p.color;context.beginPath();context.arc(p.x,p.y,p.size,0,Math.PI*2);context.fill();}
    context.globalAlpha=1;
    if(age<4500)frame=requestAnimationFrame(draw);else stop();
  }
  resize();window.addEventListener('resize',resize);window.addEventListener('pagehide',stop,{once:true});
  document.addEventListener('visibilitychange',()=>{if(document.hidden)stop();});
  motion.addEventListener('change',event=>{if(event.matches)stop();});
  frame=requestAnimationFrame(draw);
})();

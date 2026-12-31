(() => {
  'use strict';
  const $=id=>document.getElementById(id), screen=$('pet-screen'), picker=$('avatar-style');
  const names=['neutral','talk-small','talk-open','happy','curious','sad','blink','eyes-half'];
  const patches={eyes:{nodes:[$('eyes-a'),$('eyes-b')],slot:0,name:null},mouth:{nodes:[$('mouth-a'),$('mouth-b')],slot:0,name:null}};
  let state='idle',emotion='neutral',mouthTimer=null,blinkTimer=null,blinkSteps=[],petTimer=null,manualEyes=null,manualMouth=null,paused=document.hidden;
  let blinkActive=false,lastBlinkStartedAt=0;
  const randomBetween=(min,max)=>min+Math.random()*(max-min);
  const preloads=[];
  for(const style of ['pixel-person','portrait'])for(const name of names){const img=new Image();img.src='assets/'+style+'/'+name+'.png';preloads.push(img);}
  function path(name){return 'assets/'+picker.value+'/'+name+'.png';}
  function layer(kind,name){
    if(picker.value==='original'){
      if(kind==='eyes'){screen.dataset.eyesFrame=name;screen.dataset.eyePose=name;}
      return;
    }
    const p=patches[kind],safe=names.includes(name)?name:'neutral';
    if(p.name===safe)return;
    p.name=safe;p.slot=1-p.slot;
    const next=p.nodes[p.slot],old=p.nodes[1-p.slot];
    next.setAttribute('href',path(safe));next.style.opacity='1';old.style.opacity='0';
    screen.dataset[kind+'Frame']=safe;
    const attr=kind==='eyes'?'data-eyes':'data-mouth';
    document.querySelectorAll('['+attr+']').forEach(b=>b.setAttribute('aria-pressed',String(b.getAttribute(attr)===safe)));
  }
  function eyesRest(){if(manualEyes)return manualEyes;if(state==='thinking'||(state==='speaking'&&emotion==='curious'))return 'curious';if(state==='offline'||state==='error'||(state==='speaking'&&emotion==='sad'))return 'sad';return 'neutral';}
  function mouthRest(){if(manualMouth)return manualMouth;if(state==='offline'||state==='error'||(state==='speaking'&&['sad','angry'].includes(emotion)))return 'sad';if(state==='speaking'&&emotion==='happy')return 'happy';return 'neutral';}
  function stopMouth(){clearTimeout(mouthTimer);mouthTimer=null;}
  function blinkRange(){
    const clamp=value=>Math.min(60,Math.max(.5,value));
    let min=Number($('blink-min').value),max=Number($('blink-max').value);
    min=clamp(Number.isFinite(min)&&min>0?min:3);
    max=clamp(Number.isFinite(max)&&max>0?max:7);
    return min<=max?[min,max]:[max,min];
  }
  function cancelBlink(){
    clearTimeout(blinkTimer);blinkSteps.forEach(clearTimeout);
    blinkSteps=[];blinkTimer=null;blinkActive=false;lastBlinkStartedAt=0;
    screen.dataset.blinkPhase='rest';delete screen.dataset.blinkIntervalMs;
  }
  function blink(){
    if(paused)return;
    cancelBlink();blinkActive=true;lastBlinkStartedAt=performance.now();
    // Separate eyelid poses, with slightly different durations on every blink.
    const closing=randomBetween(60,85),closed=randomBetween(80,125),opening=randomBetween(80,115);
    screen.dataset.blinkPhase='closing';layer('eyes','eyes-half');
    blinkSteps.push(setTimeout(()=>{screen.dataset.blinkPhase='closed';layer('eyes','blink');},closing));
    blinkSteps.push(setTimeout(()=>{screen.dataset.blinkPhase='opening';layer('eyes','eyes-half');},closing+closed));
    blinkSteps.push(setTimeout(()=>{
      blinkActive=false;blinkSteps=[];screen.dataset.blinkPhase='rest';
      layer('eyes',eyesRest());scheduleBlink();
    },closing+closed+opening));
  }
  function scheduleBlink(){
    if(blinkTimer!==null||blinkActive||paused||manualEyes||!$('auto-blink').checked)return;
    const [min,max]=blinkRange(),interval=randomBetween(min,max)*1000;
    const nextStart=(lastBlinkStartedAt||performance.now())+interval;
    screen.dataset.blinkIntervalMs=String(Math.round(interval));
    blinkTimer=setTimeout(()=>{blinkTimer=null;blink();},Math.max(0,nextStart-performance.now()));
  }
  function changeBlinkRange(){
    const [min,max]=blinkRange();$('blink-min').value=min;$('blink-max').value=max;
    try{localStorage.setItem('voice-pet-blink-range',JSON.stringify([min,max]));}catch(_){}
    cancelBlink();layer('eyes',eyesRest());scheduleBlink();
  }
  function speakStep(step=0){if(paused||state!=='speaking'||picker.value==='original'||manualMouth)return;const frames=['closed','talk-small','talk-open','talk-small','closed','talk-small','closed'];layer('mouth',frames[step%frames.length]==='closed'?mouthRest():frames[step%frames.length]);const times=[170,100,135,95,220,110,150];mouthTimer=setTimeout(()=>speakStep(step+1),times[step%times.length]);}
  function update(){stopMouth();if(!blinkActive)layer('eyes',eyesRest());scheduleBlink();if(picker.value==='original')return;layer('mouth',mouthRest());if(state==='speaking'&&!manualMouth)speakStep();}
  function style(){stopMouth();cancelBlink();screen.dataset.avatar=picker.value;$('face-editor').hidden=picker.value==='original';$('wave-button').textContent=picker.value==='original'?'挥挥手':'点点头';document.querySelector('.pet-svg').setAttribute('aria-label',picker.value==='pixel-person'?'像素人物桌宠':picker.value==='portrait'?'真人照片桌宠':'圆形洪起桌宠');if(picker.value!=='original'){$('portrait-base').setAttribute('href',path('neutral'));for(const p of Object.values(patches)){p.name=null;p.nodes.forEach(n=>{n.style.opacity='0';n.removeAttribute('href');});}}try{localStorage.setItem('voice-pet-avatar',picker.value);}catch(_){}update();}
  picker.addEventListener('change',()=>{manualEyes=manualMouth=null;style();});
  screen.addEventListener('pet-render',e=>{state=e.detail.state;emotion=e.detail.emotion;manualEyes=manualMouth=null;update();});
  screen.addEventListener('pet-expression',e=>{emotion=e.detail.emotion;manualEyes=manualMouth=null;update();});
  document.querySelectorAll('[data-eyes]').forEach(b=>b.addEventListener('click',()=>{manualEyes=b.dataset.eyes;cancelBlink();layer('eyes',manualEyes);}));
  document.querySelectorAll('[data-mouth]').forEach(b=>b.addEventListener('click',()=>{manualMouth=b.dataset.mouth;stopMouth();layer('mouth',manualMouth);}));
  $('blink-button').addEventListener('click',()=>{manualEyes=null;blink();});
  $('auto-blink').addEventListener('change',()=>{manualEyes=null;cancelBlink();layer('eyes',eyesRest());scheduleBlink();});
  $('blink-min').addEventListener('change',changeBlinkRange);
  $('blink-max').addEventListener('change',changeBlinkRange);
  $('pet-touch').addEventListener('click',()=>{if(picker.value==='original')return;clearTimeout(petTimer);manualMouth=null;stopMouth();layer('mouth','happy');petTimer=setTimeout(()=>{petTimer=null;update();},1750);});
  document.addEventListener('visibilitychange',()=>{paused=document.hidden;if(paused){stopMouth();cancelBlink();}else update();});
  // Real audio integration can send a normalized 0..1 level after PCM decoding.
  // Until then the UI uses the visibly labelled simulated mouth sequence.
  window.addEventListener('pet-audio-level',e=>{const v=e.detail?.level;if(!Number.isFinite(v)||state!=='speaking'||picker.value==='original')return;stopMouth();manualMouth=null;layer('mouth',v<.08?mouthRest():v<.45?'talk-small':'talk-open');});
  try{const saved=localStorage.getItem('voice-pet-avatar');if(['pixel-person','portrait','original'].includes(saved))picker.value=saved;}catch(_){}
  try{const range=JSON.parse(localStorage.getItem('voice-pet-blink-range'));if(Array.isArray(range)&&range.length===2&&range.every(v=>typeof v==='number'&&Number.isFinite(v)&&v>=.5&&v<=60)){$('blink-min').value=range[0];$('blink-max').value=range[1];}}catch(_){}
  style();
})();

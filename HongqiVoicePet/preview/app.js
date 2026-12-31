(() => {
  'use strict';
  const $ = id => document.getElementById(id);
  const screen = $('pet-screen');
  const stateButtons = [...document.querySelectorAll('[data-state][type="button"]')];
  const states = {
    idle: { name:'待机', status:'在这里等你', heading:'今天想聊点什么？', message:'按住下方按钮，演示一次提问', hint:'轻点洪起 · 摸摸头', detail:'本地呼吸、眨眼动画' },
    listening: { name:'聆听', status:'我在认真听', heading:'你说，我听着呢', message:'松开按钮，演示识别与回答', hint:'录音状态模拟 · 不采集声音', detail:'模拟音量条与聆听动作' },
    thinking: { name:'思考', status:'让我想一想', heading:'正在想怎么回答你', message:'我想把答案说得简单一点', hint:'问答状态模拟 · 未调用 API', detail:'等待回答时，界面继续响应' },
    speaking: { name:'回答', status:'有话想对你说', heading:'洪起的回答', message:'', hint:'字幕与嘴部动画 · 无实际语音', detail:'演示字幕、表情与说话动画' },
    offline: { name:'离线', status:'还没有连接', heading:'我在这里等你回来', message:'真实版本需要连接手机和电脑', hint:'离线状态模拟', detail:'离线时保留本地摸头互动' },
    error: { name:'失败', status:'遇到一点小问题', heading:'这次没有听清楚', message:'可以重新提问，我会认真听', hint:'失败状态模拟 · 点击重试恢复', detail:'提示原因，并提供可恢复的操作' }
  };
  let current = 'idle', busyTimers = [], demoOn = false, holding = false, holdStart = 0, petTimer, waveTimer;
  const storageKey = 'huangshan-voice-pet-preview';
  const defaultAnswer = $('answer-text').value;
  function save() { try { localStorage.setItem(storageKey, JSON.stringify({ state:current, answer:$('answer-text').value, emotion:$('emotion').value })); } catch (_) {} }
  function clearFlow() { busyTimers.forEach(clearTimeout); busyTimers=[]; demoOn=false; $('demo-button').textContent='自动演示一轮'; }
  function later(fn, ms) { busyTimers.push(setTimeout(fn, ms)); }
  function messageLines(text) {
    const normalized = text.replace(/\s+/g,' ').trim();
    const chars = [...normalized], max = 21, lines = [];
    for (let i=0; i<chars.length && lines.length<2; i+=max) lines.push(chars.slice(i,i+max).join(''));
    if (chars.length>max*2) lines[1] = lines[1].slice(0,-1)+'…';
    const el=$('screen-message'); el.replaceChildren();
    (lines.length?lines:['']).forEach((line,i) => { const t=document.createElementNS('http://www.w3.org/2000/svg','tspan');t.setAttribute('x','195');t.setAttribute('dy',i?'23':'0');t.textContent=line;el.appendChild(t); });
  }
  function render(state, persist=true) {
    if (!states[state]) return;
    current=state; const data=states[state]; screen.dataset.state=state;screen.dataset.mood=$('emotion').value;
    $('screen-status').textContent=data.status; $('screen-heading').textContent=data.heading; $('screen-hint').textContent=data.hint;
    messageLines(state==='speaking'?($('answer-text').value.trim()||defaultAnswer):data.message);
    $('state-title').textContent=data.name; $('state-detail').textContent=data.detail;
    $('retry-button').hidden=!(state==='error'||state==='offline');
    $('retry-button').textContent=state==='offline'?'模拟连接':'重试';
    stateButtons.forEach(b=>b.setAttribute('aria-pressed',String(b.dataset.state===state)));
    screen.classList.remove('emotion-happy','emotion-neutral','emotion-curious','emotion-sad','emotion-angry');
    if(state==='speaking') screen.classList.add('emotion-'+$('emotion').value);
    let mouth='M184 224 Q195 235 206 224';
    if(state==='offline') mouth='M186 231 Q195 228 204 231';
    if(state==='error'||(state==='speaking'&&['sad','angry'].includes($('emotion').value))) mouth='M184 232 Q195 222 206 232';
    $('pet-mouth').setAttribute('d',mouth);
    screen.dispatchEvent(new CustomEvent('pet-render',{detail:{state,emotion:$('emotion').value}}));
    if(persist) save();
  }
  function stopHolding() { holding=false; $('record-button').classList.remove('is-recording'); $('record-button').querySelector('span').textContent='按住说话'; }
  function choose(state) { clearFlow(); stopHolding(); render(state); }
  stateButtons.forEach(b=>b.addEventListener('click',()=>choose(b.dataset.state)));
  $('answer-text').addEventListener('input',()=> { $('text-count').textContent=[...$('answer-text').value].length+' / 100';if(current==='speaking')render('speaking');else save(); });
  $('emotion').addEventListener('change',()=> {screen.dataset.mood=$('emotion').value;if(current==='speaking')render('speaking');else {save();screen.dispatchEvent(new CustomEvent('pet-expression',{detail:{emotion:$('emotion').value}}));} });
  $('cancel-button').addEventListener('click',()=>choose('idle'));
  $('retry-button').addEventListener('click',()=>choose('idle'));
  function pet() { clearTimeout(petTimer);screen.classList.remove('petting');void screen.getBoundingClientRect();screen.classList.add('petting');petTimer=setTimeout(()=>screen.classList.remove('petting'),1750); }
  $('pet-touch').addEventListener('click',pet);
  $('wave-button').addEventListener('click',()=> {clearTimeout(waveTimer);screen.classList.remove('waving');void screen.getBoundingClientRect();screen.classList.add('waving');waveTimer=setTimeout(()=>screen.classList.remove('waving'),1750);});
  function begin() { if(holding) return;clearFlow();if(current==='offline'){ $('state-detail').textContent='离线模拟中，请先点击“模拟连接”';return; }holding=true;holdStart=performance.now();$('record-button').classList.add('is-recording');$('record-button').querySelector('span').textContent='松开，演示回答';render('listening'); }
  function finish() { if(!holding)return;stopHolding();render('thinking');later(()=>render('speaking'),1400);later(()=>render('idle'),7500); }
  $('record-button').addEventListener('pointerdown',e=> {if(e.button!==0)return;e.preventDefault();$('record-button').setPointerCapture(e.pointerId);begin();});
  $('record-button').addEventListener('pointerup',finish);
  $('record-button').addEventListener('pointercancel',()=> {clearFlow();stopHolding();render('idle');});
  $('record-button').addEventListener('keydown',e=> {if((e.key===' '||e.key==='Enter')&&!e.repeat){e.preventDefault();begin();}});
  $('record-button').addEventListener('keyup',e=> {if(e.key===' '||e.key==='Enter'){e.preventDefault();finish();}});
  window.addEventListener('blur',()=> {if(holding){clearFlow();stopHolding();render('idle');}});
  $('demo-button').addEventListener('click',()=> {if(demoOn){choose('idle');return;}clearFlow();stopHolding();demoOn=true;$('demo-button').textContent='停止演示';render('idle');later(()=>render('listening'),900);later(()=>render('thinking'),3400);later(()=>render('speaking'),5400);later(pet,7800);later(()=>{render('idle');clearFlow();},11500);});
  try {const saved=JSON.parse(localStorage.getItem(storageKey)||'null');if(saved){if(typeof saved.answer==='string'){const previousExamples=['你好，我是小团！你可以问我简单的问题，也可以摸摸我的头。','小团已经准备好了，今天也一起学习吧！'];$('answer-text').value=(previousExamples.includes(saved.answer)?saved.answer.replace('小团','洪起'):saved.answer).slice(0,100);}if(['happy','neutral','curious','sad','angry'].includes(saved.emotion))$('emotion').value=saved.emotion;if(states[saved.state])current=saved.state;}}catch(_){}
  $('text-count').textContent=[...$('answer-text').value].length+' / 100';render(current,false);
  function clock(){const d=new Date();$('screen-clock').textContent=d.toLocaleTimeString('zh-CN',{hour:'2-digit',minute:'2-digit',hour12:false});if(holding)$('screen-status').textContent='正在听 · '+Math.floor((performance.now()-holdStart)/1000)+' 秒';}
  clock();setInterval(clock,1000);
  if(location.protocol==='http:'||location.protocol==='https:'){
    let version=null;setInterval(async()=>{try{const r=await fetch('/__preview__/version',{cache:'no-store'});if(!r.ok)return;const data=await r.json();$('reload-status').textContent='实时预览 · 修改后自动更新';if(version!==null&&version!==data.version){save();location.reload();}version=data.version;}catch(_) {$('reload-status').textContent='预览服务已停止 · 当前动画仍可查看';}},1800);
  }
  // A future local voice service can dispatch this event after protocol validation.
  // This preview is not currently wired to a microphone, model, or development board.
  window.addEventListener('pet-preview-event',event=>{const d=event.detail;if(!d||typeof d!=='object'||!states[d.state])return;clearFlow();stopHolding();if(typeof d.reply==='string')$('answer-text').value=d.reply.slice(0,100);if(['happy','neutral','curious','sad','angry'].includes(d.emotion))$('emotion').value=d.emotion;$('text-count').textContent=[...$('answer-text').value].length+' / 100';render(d.state);});
})();

// Contract test against the object methods exported by the installed firmware.
// This exercises app construction/lifecycle but does not replace a hardware test.
import fs from 'node:fs/promises';
import vm from 'node:vm';
import assert from 'node:assert/strict';

let nextId=10, tick=0, gesture=true, exits=0;
const native=new Map([[1,{kind:'root',flags:16,style:{},size:[390,450]}]]);
const saved=new Map();
class Obj {
    constructor() { this.ptr=0; }
    create(parent) {
        assert(native.has(parent),'valid native parent');
        this.ptr=nextId++; native.set(this.ptr,{parent,kind:'obj',flags:16,style:{}});return this.ptr;
    }
    set_obj(ptr) { assert(native.has(ptr),'set_obj must not receive null');this.ptr=ptr; }
    node() { const n=native.get(this.ptr);assert(n,'object must be created before styling');return n; }
    set_size(w,h){this.node().size=[w,h]}
    set_pos(x,y){this.node().pos=[x,y]}
    clear_flag(flags){this.node().flags&=~flags}
    add_flag(flags){this.node().flags|=flags}
    set_event_cb(cb){this.node().event=cb;this.node().wrapper=this}
    set_local_font(size,color){this.node().font=[size,color]}
    align(align,x,y){this.node().alignment=[align,x,y]}
    delete(){
        const destroy=id=>{
            for(const [child,n] of [...native])if(n.parent===id)destroy(child);
            const n=native.get(id);
            assert.equal(typeof n.event,'function','every native object needs DELETE notification');
            // The firmware handles DELETE itself and invalidates the wrapper.
            n.wrapper.ptr=0; native.delete(id);
        };
        destroy(this.ptr);this.ptr=0;
    }
}
for (const name of ['pad_all','border_width','radius','bg_color','bg_opa']) {
    Obj.prototype['set_style_'+name]=function(value,selector){assert.equal(selector,0);this.node().style[name]=value};
}
class App {
    root(){return 1}
    path(){return '/dynamic_app/qjs_app/JA_2048/'}
    task(cb,interval){this.timer=cb?{cb,interval}:null}
}
const lv={obj:Obj,get_current_locale:()=> 'English_US',tick_get:()=>tick,tick_elaps:start=>(tick-start)>>>0,
          color_hex:rgb=>((rgb>>>19)<<11)|(((rgb>>>10)&63)<<5)|((rgb>>>3)&31),
          gesture_disable:()=>{gesture=false},gesture_enable:()=>{gesture=true},gui_app_self_exit:()=>{exits++}};
const lvext={label_create:parent=>{assert(native.has(parent));const id=nextId++;native.set(id,{parent,kind:'label',flags:16,style:{}});return id},
             label_set_text:(id,value)=>{native.get(id).text=value}};
const nvm={read:path=>saved.get(path),write:(path,value)=>{saved.set(path,value);return true}};
const context=vm.createContext({print:()=>{}});
const modules=new Map();
async function source(name){
    if(modules.has(name))return modules.get(name);
    const m=new vm.SourceTextModule(await fs.readFile(new URL('../src/'+name,import.meta.url),'utf8'),{context,identifier:name});
    modules.set(name,m);await m.link(link);return m;
}
async function link(name){
    const values={lv,lvext,nvm,lvapp:{app:App}}[name];
    if(values){const m=new vm.SyntheticModule(Object.keys(values),function(){for(const [k,v] of Object.entries(values))this.setExport(k,v)},{context});return m}
    return source(name.replace('./',''));
}
const main=await source('JA_2048_main.js');await main.evaluate();
const gameApp=new context.JA_2048.root();gameApp.start();gameApp.resume();
assert.equal(gameApp.tiles.length,16);assert.equal(gameApp.hits.length,16);
assert.equal(gesture,false);assert(gameApp.timer);
assert.equal(native.get(1).flags&16,0);
assert.equal(native.get(gameApp.board.nativeobj).size[0],288);
assert.deepEqual(native.get(gameApp.board.nativeobj).pos,[51,94]);
assert.equal(native.get(gameApp.background.nativeobj).style.bg_color,lv.color_hex(0x121b2a),'24-bit colors must pass through the native converter');
for(const hit of gameApp.hits){assert.equal(native.get(hit.nativeobj).flags&8192,0)}
gameApp.game.board=[2,2,0,0,...Array(12).fill(0)];
gameApp.game.random=()=>0;
gameApp.touchEvent(2,1);gameApp.touchEvent(1,1);gameApp.touchEvent(0,1);gameApp.touchEvent(0,8);
tick=60;gameApp.timer.cb.call(gameApp);
assert.equal(gameApp.game.board[0],4);assert.equal(gameApp.game.score,4);

// A blocked board must show a foreground result panel and reject moves.
const beforeLoss=gameApp.game.snapshot();
gameApp.game.restore({board:[2,4,2,4,4,2,4,2,2,4,2,4,4,2,4,2],score:123,best:456});
gameApp.paint();
assert.equal(gameApp.endVisible,true);
assert.equal(native.get(gameApp.endScreen.nativeobj).flags&1,0,'loss panel must be visible');
assert.equal(native.get(gameApp.endScore.nativeobj).text,'本局得分  123');
const lostBoard=gameApp.game.board.slice();gameApp.step('left');
assert.deepEqual(gameApp.game.board,lostBoard,'loss state must block further moves');
gameApp.touchEvent(0,1);assert.equal(gameApp.touch,null);
const restartNode=native.get(gameApp.endRestart.obj.nativeobj);
restartNode.event.call(gameApp.endRestart.obj,4);
assert.equal(gameApp.game.over,false);assert.equal(gameApp.game.score,0);
assert.equal(gameApp.game.best,456,'restarting must retain the best score');
assert.equal(native.get(gameApp.endScreen.nativeobj).flags&1,1,'restart must dismiss the result panel');
assert.equal(gameApp.game.board.filter(Boolean).length,2);
gameApp.game.restore(beforeLoss);gameApp.paint();gameApp.save();
assert.equal(gameApp.touch,null);assert(saved.has(gameApp.savePath));
gameApp.touchEvent(0,1);tick=1200;gameApp.timer.cb.call(gameApp);assert.equal(gameApp.touch,null);

// A finger crossing cells may release the previous cell before pressing another.
gameApp.game.board=[2,2,0,0,...Array(12).fill(0)];gameApp.game.score=0;
gameApp.touchEvent(2,1);gameApp.touchEvent(2,8);
tick+=10;gameApp.touchEvent(1,1);gameApp.touchEvent(1,3);
tick+=10;gameApp.touchEvent(0,1);gameApp.touchEvent(0,8);
assert.equal(gameApp.game.score,0,'cell transitions must not finish a swipe');
tick+=60;gameApp.timer.cb.call(gameApp);
assert.equal(gameApp.game.board[0],4);assert.equal(gameApp.game.score,4);

gameApp.requestExit();assert.equal(exits,0,'exit must wait until touch callback returns');
gameApp.timer.cb.call(gameApp);assert.equal(exits,1);
gameApp.timer.cb.call(gameApp);assert.equal(exits,1,'exit is requested once');
gameApp.pause();assert.equal(gesture,true);assert.equal(gameApp.timer,null);
gameApp.touchEvent(5,1);assert.equal(gameApp.touch,null);
gameApp.resume();assert.equal(gesture,false);gameApp.stop();assert.equal(gesture,true);assert.equal(gameApp.timer,null);
assert.equal([...native.values()].filter(n=>n.kind!=='root').length,0,'stop must destroy owned UI before context teardown');
const restarted=new context.JA_2048.root();restarted.start();assert.equal(restarted.game.score,4);
assert.equal(native.get(restarted.tiles[0].number.nativeobj).text,'4');
console.log('PASS watch layout, native colors, game-over panel/restart, cross-cell swipe, scoring, persistence and lifecycle');

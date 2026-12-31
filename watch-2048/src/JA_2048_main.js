import * as lv from 'lv';
import * as lvext from 'lvext';
import * as nvm from 'nvm';
import { app } from 'lvapp';
import { Game2048, tileStyle } from './JA_2048_engine.js';
import { app_get_str } from './JA_2048_language.js';

// These bindings are present in the installed Solution v2.4.0.34 ELF.
const PRESSED = 1, PRESSING = 2, PRESS_LOST = 3, SHORT_CLICKED = 4, RELEASED = 8;
const HIDDEN = 1, CLICKABLE = 2, SCROLLABLE = 16, PRESS_LOCK = 8192;
const GESTURE_BUBBLE = 32768, CENTER = 9;

// Keep every wrapper alive until its native DELETE event clears its pointer.
// The firmware's QuickJS classes do not trace native-held callback references.
const viewObjects = [];
function objectEvent(event) {
    if (this.onEvent) return this.onEvent(event);
    return 0;
}
function track(obj) {
    viewObjects.push(obj);
    obj.set_event_cb(objectEvent);
    return obj;
}
function color(rgb) { return lv.color_hex(rgb); }

class Text extends lv.obj {
    constructor(parent) {
        const native = lvext.label_create(parent);
        super(parent, native); this.nativeobj = native; this.set_obj(native);
    }
    text(value) { lvext.label_set_text(this.nativeobj, String(value)); }
}
function box(parent, x, y, w, h, color, radius = 10) {
    const obj = new lv.obj();
    obj.nativeobj = obj.create(parent);
    track(obj);
    obj.set_size(w, h); obj.set_pos(x, y);
    obj.clear_flag(SCROLLABLE | GESTURE_BUBBLE);
    obj.set_style_pad_all(0, 0); obj.set_style_border_width(0, 0);
    obj.set_style_radius(radius, 0); obj.set_style_bg_color(lv.color_hex(color), 0);
    obj.set_style_bg_opa(255, 0);
    return obj;
}
function text(parent, value, x, y, size, color = 0xffffff) {
    const obj = track(new Text(parent));
    obj.text(value); obj.set_local_font(size, lv.color_hex(color)); obj.set_pos(x, y);
    obj.clear_flag(CLICKABLE | SCROLLABLE | GESTURE_BUBBLE);
    return obj;
}
function button(parent, title, x, y, w, h, action) {
    const obj = box(parent, x, y, w, h, 0x30425b);
    obj.add_flag(CLICKABLE | PRESS_LOCK);
    const caption = text(obj.nativeobj, title, 0, 0, 20);
    caption.align(CENTER, 0, 0);
    obj.onEvent = function(event) { if (event === SHORT_CLICKED) action(); return 0; };
    return { obj, caption };
}

class JA_2048 extends app {
    constructor() {
        super();
        this.game = new Game2048();
        this.touch = null;
        this.active = false;
        this.timerActive = false;
        this.exitRequested = false;
        this.savePath = this.path() + 'save.json';
        this.tiles = []; this.hits = []; this.buttons = [];
        this.endVisible = false;
    }
    save() {
        try { nvm.write(this.savePath, JSON.stringify(this.game.snapshot())); }
        catch (e) { print('2048 save failed', String(e)); }
    }
    step(direction) {
        this.touch = null;
        if (this.game.over || this.exitRequested) return;
        this.game.move(direction); this.paint(); this.save();
        print('2048 move', direction, this.game.score);
    }
    finishTouch() {
        const drag = this.touch;
        this.touch = null;
        if (!drag) return;
        const dx = drag.last % 4 - drag.first % 4;
        const dy = Math.floor(drag.last / 4) - Math.floor(drag.first / 4);
        if (dx || dy) this.step(Math.abs(dx) >= Math.abs(dy) ?
            (dx > 0 ? 'right' : 'left') : (dy > 0 ? 'down' : 'up'));
    }
    requestExit() {
        this.save(); this.touch = null; this.active = false;
        this.exitRequested = true;
        print('2048 exit requested');
    }
    restartGame() {
        this.game.reset(); this.touch = null; this.paint(); this.save();
        print('2048 restarted');
    }
    touchEvent(index, event) {
        if (!this.active || this.game.over) return 0;
        const now = lv.tick_get();
        if (event === PRESSED || event === PRESS_LOST || event === RELEASED)
            print('2048 touch', index, event);
        if (event === PRESSED || event === PRESSING) {
            if (!this.touch) this.touch = { first: index, last: index, tick: now, released: false };
            this.touch.last = index; this.touch.tick = now;
            this.touch.released = false;
        } else if ((event === RELEASED || event === PRESS_LOST) && this.touch) {
            // LVGL may release the old hit cell before pressing the next one.
            // Wait for that transition before treating this as finger-up.
            this.touch.tick = now; this.touch.released = true;
        }
        return 0;
    }
    start() {
        try { this.game.restore(JSON.parse(nvm.read(this.savePath))); }
        catch (e) { print('2048 new save'); }
        const root = this.root();
        this.rootObj = new lv.obj();
        this.rootObj.set_obj(root);
        this.rootObj.set_style_pad_all(0, 0);
        this.rootObj.set_style_border_width(0, 0);
        this.rootObj.clear_flag(SCROLLABLE);
        track(this.rootObj);
        // Full-screen cover keeps layout independent of the theme's root padding.
        this.background = box(root, 0, 0, 390, 450, 0x121b2a, 0);
        this.background.align(1, 0, 0);
        const p = this.background.nativeobj;
        text(p, '2048', 48, 24, 28, 0xf2cf69);
        text(p, '4 x 4', 132, 34, 14, 0xaab9ca);
        this.buttons.push(button(p, '重开', 212, 24, 62, 36, () => this.restartGame()));
        this.buttons.push(button(p, '退出', 282, 24, 62, 36, () => {
            this.requestExit();
        }));
        const scoreCard = box(p, 51, 64, 140, 26, 0x1e2939, 7);
        const bestCard = box(p, 199, 64, 140, 26, 0x1e2939, 7);
        scoreCard.clear_flag(CLICKABLE); bestCard.clear_flag(CLICKABLE);
        this.scoreLabel = text(scoreCard.nativeobj, '', 8, 3, 16);
        this.bestLabel = text(bestCard.nativeobj, '', 8, 3, 16, 0xf2cf69);
        this.board = box(p, 51, 94, 288, 288, 0x1e2939, 12);
        this.board.clear_flag(CLICKABLE);
        for (let i = 0; i < 16; i++) {
            const x = i % 4 * 72, y = Math.floor(i / 4) * 72;
            const tile = box(this.board.nativeobj, x + 4, y + 4, 64, 64, 0x293444, 8);
            tile.clear_flag(CLICKABLE);
            const number = text(tile.nativeobj, '', 0, 0, 28);
            number.align(CENTER, 0, 0);
            this.tiles.push({ obj: tile, number });
        }
        // Contiguous transparent hit cells track a swipe without a native pointer API.
        for (let i = 0; i < 16; i++) {
            const hit = box(this.board.nativeobj, i % 4 * 72, Math.floor(i / 4) * 72, 72, 72, 0, 0);
            hit.set_style_bg_opa(0, 0); hit.add_flag(CLICKABLE);
            hit.clear_flag(PRESS_LOCK);
            hit.onEvent = event => this.touchEvent(i, event);
            this.hits.push(hit);
        }
        this.status = button(p, '', 51, 382, 288, 18, () => {
            if (this.game.won && !this.game.continued && !this.game.over) {
                this.game.continueGame(); this.paint(); this.save();
            }
        });
        this.status.obj.set_style_bg_opa(0, 0);
        this.status.caption.set_local_font(14, color(0xaab9ca));
        const dirs = ['left', 'up', 'down', 'right'];
        const names = ['<', '^', 'v', '>'];
        dirs.forEach((dir, i) => this.buttons.push(button(p, names[i], 57 + i * 72, 401, 62, 36, () => this.step(dir))));
        this.endScreen = box(p, 0, 0, 390, 450, 0x050a12, 0);
        this.endScreen.set_style_bg_opa(210, 0);
        this.endScreen.add_flag(CLICKABLE | PRESS_LOCK | HIDDEN);
        const panel = box(this.endScreen.nativeobj, 45, 118, 300, 218, 0x1e2939, 20);
        panel.add_flag(CLICKABLE | PRESS_LOCK);
        const title = text(panel.nativeobj, '游戏结束', 0, 0, 32, 0xf2cf69);
        title.align(CENTER, 0, -76);
        const note = text(panel.nativeobj, '棋盘已满，无法继续', 0, 0, 16, 0xaab9ca);
        note.align(CENTER, 0, -36);
        this.endScore = text(panel.nativeobj, '', 0, 0, 22);
        this.endScore.align(CENTER, 0, 2);
        this.endRestart = button(panel.nativeobj, '再来一局', 22, 154, 122, 44, () => this.restartGame());
        this.endRestart.obj.set_style_bg_color(color(0xedc22e), 0);
        this.endRestart.caption.set_local_font(20, color(0x483d24));
        this.endExit = button(panel.nativeobj, '退出', 156, 154, 122, 44, () => this.requestExit());
        this.paint(); print('2048 ready');
    }
    paint() {
        this.scoreLabel.text('得分 ' + this.game.score);
        this.bestLabel.text('最高 ' + this.game.best);
        for (let i = 0; i < 16; i++) {
            const value = this.game.board[i], tile = this.tiles[i], colors = tileStyle(value);
            tile.obj.set_style_bg_color(color(colors[0]), 0);
            tile.number.text(value || '');
            tile.number.set_local_font(value >= 16384 ? 16 : value >= 1024 ? 20 : value >= 128 ? 24 : 28, color(colors[1]));
            tile.number.align(CENTER, 0, 0);
        }
        const message = this.game.over ? '无路可走 · 点击重开' :
            this.game.won && !this.game.continued ? '达成 2048！点此继续' : '滑动棋盘，或点击方向键';
        this.status.caption.text(message); this.status.caption.align(CENTER, 0, 0);
        if (this.game.over) {
            this.touch = null;
            this.endScore.text('本局得分  ' + this.game.score);
            this.endScore.align(CENTER, 0, 2);
            this.endScreen.clear_flag(HIDDEN);
            if (!this.endVisible) print('2048 game over', this.game.score);
        } else this.endScreen.add_flag(HIDDEN);
        this.endVisible = this.game.over;
    }
    resume() {
        this.active = true; this.touch = null; lv.gesture_disable();
        this.exitRequested = false;
        if (!this.timerActive) {
        this.task(function() {
            if (this.exitRequested) {
                this.exitRequested = false;
                lv.gesture_enable(); lv.gui_app_self_exit();
                return 0;
            }
            if (this.touch && this.touch.released && lv.tick_elaps(this.touch.tick) >= 60)
                this.finishTouch();
            // Clear an interrupted drag when the finger leaves the board.
            if (this.touch && lv.tick_elaps(this.touch.tick) > 1000) this.touch = null;
            return 0;
        }, 30);
        this.timerActive = true;
        }
        print('2048 resumed');
        return 0;
    }
    pause() {
        this.active = false; this.touch = null;
        if (this.timerActive) { this.task(); this.timerActive = false; }
        this.save(); lv.gesture_enable(); print('2048 paused');
        return 0;
    }
    stop() {
        this.active = false; this.touch = null; this.exitRequested = false;
        if (this.timerActive) { this.task(); this.timerActive = false; }
        this.save();
        // Release callbacks while the JS context and retained wrappers are alive.
        // Leaving this to context teardown can free callback objects twice.
        if (this.background) {
            this.background.delete(); this.background = null;
        }
        for (const obj of viewObjects) obj.onEvent = null;
        lv.gesture_enable(); print('2048 stopped');
        return 0;
    }
}
globalThis.JA_2048 = { root: JA_2048 };
app_get_str('key_qjs_name', '2048');

import assert from 'node:assert/strict';
import { Game2048 } from '../src/JA_2048_engine.js';
let checks = 0;
function test(name, fn) { fn(); checks++; console.log('PASS ' + name); }
function game(board) {
    const g = new Game2048(() => 0);
    g.board = board.slice(); g.score = 0; g.over = false; g.won = false; return g;
}
const zero = () => Array(16).fill(0);
test('two initial tiles', () => assert.equal(new Game2048(() => 0).board.filter(Boolean).length, 2));
for (const [before, after, score] of [
    [[2,2,2,2], [4,4,0,0], 8], [[2,2,4,0], [4,4,0,0], 4],
    [[4,0,4,4], [8,4,0,0], 8], [[2,0,2,4], [4,4,0,0], 4],
    [[0,0,0,0], [0,0,0,0], 0], [[2,4,8,16], [2,4,8,16], 0],
    [[1024,1024,2048,2048], [2048,4096,0,0], 6144]
]) test('merge ' + before, () => assert.deepEqual(Game2048.line(before), { values: after, gained: score }));
for (const direction of ['left','right','up','down']) {
    test(direction + ' merges toward correct edge', () => {
        const b = zero(), ids = Game2048.indices(direction, 0);
        b[ids[1]] = 2; b[ids[2]] = 2;
        const g = game(b); assert(g.move(direction));
        assert.equal(g.board[ids[0]],4); assert.equal(g.score,4);
        assert.equal(g.board.reduce((a,v)=>a+v,0),6);
    });
}
test('no-op neither spawns nor scores', () => {
    let draws=0;const g=game([2,0,0,0,...Array(12).fill(0)]);
    g.random=()=>{ draws++; return 0; };
    const before=g.board.slice();assert.equal(g.move('left'),false);
    assert.deepEqual(g.board,before);assert.equal(draws,0);assert.equal(g.score,0);
});
test('90 percent boundary spawns 4', () => {
    const g=game(zero()); const values=[0,0.9];g.random=()=>values.shift();g.spawn();assert.equal(g.board[0],4);
});
const blocked=[2,4,2,4,4,2,4,2,2,4,2,4,4,2,4,2];
test('blocked board loses',()=>{const g=game(blocked);assert.equal(g.canMove(),false);g.move('up');assert(g.over);});
test('full board with adjacent pair can move',()=>{const b=blocked.slice();b[1]=2;assert(game(b).canMove());});
test('2048 pauses until continue',()=>{
    const b=zero();b[0]=b[1]=1024;const g=game(b);g.move('left');assert(g.won);
    assert.equal(g.move('right'),false);g.continueGame();assert(g.move('right'));
});
test('restart keeps best and clears game state',()=>{
    const b=zero();b[0]=b[1]=2;const g=game(b);g.move('left');g.reset();
    assert.equal(g.best,4);assert.equal(g.score,0);assert.equal(g.board.filter(Boolean).length,2);assert(!g.over&&!g.won);
});
test('snapshot owns its board and restore recomputes loss',()=>{
    const g=game(blocked); const data=g.snapshot();data.board[0]=64;assert.equal(g.board[0],2);
    assert(g.restore({...g.snapshot(),over:false}));assert(g.over);
});
test('invalid saves are rejected',()=>{
    const g=new Game2048();const before=g.snapshot();
    for(const board of [zero(),[2],Array(16).fill(3),Array(16).fill(-2)]) assert.equal(g.restore({board,score:0}),false);
    assert.equal(g.restore({board:before.board,score:-1}),false);assert.deepEqual(g.snapshot(),before);
});
test('seeded play conserves tile mass, adds one tile per valid move',()=>{
    let seed=31234;
    const random=()=>{seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296;};
    for(let round=0;round<100;round++) {
        const g=new Game2048(random);g.continued=true;
        for(let turn=0;turn<300&&!g.over;turn++) {
            const before=g.board.reduce((a,v)=>a+v,0),score=g.score;
            const moved=g.move(['left','right','up','down'][Math.floor(random()*4)]);
            const delta=g.board.reduce((a,v)=>a+v,0)-before;
            assert(moved ? delta===2||delta===4 : delta===0);
            assert(g.score>=score);assert(g.board.every(v=>!v||Number.isInteger(Math.log2(v))));
            if(g.won)g.continueGame();
        }
    }
});
console.log(`${checks} checks passed`);

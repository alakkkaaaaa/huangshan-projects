// Pure game rules, shared by the watch app and the desktop preview.
export class Game2048 {
    constructor(random = Math.random) {
        this.random = random;
        this.best = 0;
        this.reset();
    }
    reset() {
        this.board = Array(16).fill(0);
        this.score = 0;
        this.won = false;
        this.continued = false;
        this.over = false;
        this.spawn(); this.spawn();
    }
    spawn() {
        const empty = [];
        for (let i = 0; i < 16; i++) if (!this.board[i]) empty.push(i);
        if (!empty.length) return false;
        const index = empty[Math.floor(this.random() * empty.length)];
        this.board[index] = this.random() < 0.9 ? 2 : 4;
        return true;
    }
    static line(values) {
        const compact = values.filter(v => v !== 0);
        const result = [];
        let gained = 0;
        for (let i = 0; i < compact.length; i++) {
            if (i + 1 < compact.length && compact[i] === compact[i + 1]) {
                const merged = compact[i] * 2;
                result.push(merged); gained += merged; i++;
            } else result.push(compact[i]);
        }
        while (result.length < 4) result.push(0);
        return { values: result, gained };
    }
    static indices(direction, line) {
        if (direction === 'left') return [0, 1, 2, 3].map(c => line * 4 + c);
        if (direction === 'right') return [3, 2, 1, 0].map(c => line * 4 + c);
        if (direction === 'up') return [0, 1, 2, 3].map(r => r * 4 + line);
        if (direction === 'down') return [3, 2, 1, 0].map(r => r * 4 + line);
        throw new Error('Invalid direction');
    }
    canMove() {
        for (let i = 0; i < 16; i++) {
            if (!this.board[i]) return true;
            if (i % 4 < 3 && this.board[i] === this.board[i + 1]) return true;
            if (i < 12 && this.board[i] === this.board[i + 4]) return true;
        }
        return false;
    }
    move(direction) {
        if (this.over || (this.won && !this.continued)) return false;
        const next = this.board.slice();
        let gained = 0;
        for (let line = 0; line < 4; line++) {
            const ids = Game2048.indices(direction, line);
            const merged = Game2048.line(ids.map(i => this.board[i]));
            gained += merged.gained;
            ids.forEach((i, j) => { next[i] = merged.values[j]; });
        }
        const changed = next.some((v, i) => v !== this.board[i]);
        if (!changed) { this.over = !this.canMove(); return false; }
        this.board = next;
        this.score += gained;
        this.best = Math.max(this.best, this.score);
        this.spawn();
        this.won = this.won || this.board.some(v => v >= 2048);
        this.over = !this.canMove();
        return true;
    }
    continueGame() { this.continued = true; }
    snapshot() {
        return { board: this.board.slice(), score: this.score, best: this.best,
                 won: this.won, continued: this.continued, over: this.over };
    }
    restore(data) {
        const validTile = v => Number.isSafeInteger(v) && v >= 0 &&
            (v === 0 || (v >= 2 && Number.isInteger(Math.log2(v))));
        if (!data || !Array.isArray(data.board) || data.board.length !== 16 ||
            !data.board.every(validTile) || !data.board.some(Boolean) ||
            !Number.isSafeInteger(data.score) || data.score < 0) return false;
        this.board = data.board.slice(); this.score = data.score;
        this.best = Math.max(this.score, Number.isSafeInteger(data.best) && data.best >= 0 ? data.best : 0);
        this.won = this.board.some(v => v >= 2048);
        this.continued = this.won && data.continued === true;
        this.over = !this.canMove();
        return true;
    }
}

export function tileStyle(value) {
    const colors = {
        0: [0x293444, 0xaab9ca], 2: [0xeee4da, 0x61574e],
        4: [0xede0c8, 0x61574e], 8: [0xf2b179, 0xffffff],
        16: [0xf59563, 0xffffff], 32: [0xf67c5f, 0xffffff],
        64: [0xf65e3b, 0xffffff], 128: [0xedcf72, 0x483d24],
        256: [0xedcc61, 0x483d24], 512: [0xedc850, 0x483d24],
        1024: [0xedc53f, 0x483d24], 2048: [0xedc22e, 0x483d24]
    };
    return colors[value] || [0x8155c6, 0xffffff];
}

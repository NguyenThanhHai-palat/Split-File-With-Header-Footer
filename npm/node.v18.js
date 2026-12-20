#!/usr/bin/env node
const fs = require('fs');
const path = require('path');
const rl = require('readline');

const DEF_HEAD = Buffer.from([0x7A, 0xE4]); // default
const DEF_TAIL = Buffer.from([0xA7, 0x4E]); // default
const BUF_SIZE = 1024 * 1024;

const arg = (i) => {
    const s = (process.argv[i] || '').replace(/^[\s"']+|[\s"']+$/g, '');
    return s === '-' ? '' : s;
};

const ask = (q) => new Promise((res) => {
    const r = rl.createInterface({ input: process.stdin, output: process.stdout });
    r.question(`${q}: `, (a) => (r.close(), res(a.trim())));
});

const loadKey = (p, def) => {
    if (!p) return def;
    const { size } = fs.statSync(p);
    if (size === 0 || size > BUF_SIZE) throw new Error(`Key must be 1B - 1MB: ${p}`);
    return fs.readFileSync(p);
};

const baseFromPart = (p) => {
    const m = path.basename(p).match(/^(.*)-(\d+)\.path$/);
    return m ? path.join(path.dirname(p), m[1]) : null;
};

const resolveOut = (src, out, def) =>
    !out ? def : (out.includes('/') || out.includes('\\') ? out : path.join(path.dirname(src), out));

function split(src, outBase, chunkBytes, head, tail) {
    const size = fs.statSync(src).size;
    if (!size) throw new Error('Source file is empty');

    const inFd = fs.openSync(src, 'r');
    const buf = Buffer.allocUnsafe(BUF_SIZE);
    let offset = 0, parts = 0;

    try {
        while (offset < size) {
            const outFd = fs.openSync(`${outBase}-${++parts}.path`, 'w');
            fs.writeSync(outFd, head);
            for (let rem = chunkBytes; rem > 0 && offset < size;) {
                const n = fs.readSync(inFd, buf, 0, Math.min(rem, buf.length), offset);
                if (n <= 0) break;
                fs.writeSync(outFd, buf, 0, n);
                offset += n; rem -= n;
            }
            fs.writeSync(outFd, tail);
            fs.closeSync(outFd);
        }
    } finally { fs.closeSync(inFd); }
    return parts;
}

function merge(base, outPath, head, tail) {
    const outFd = fs.openSync(outPath, 'w');
    const buf = Buffer.allocUnsafe(BUF_SIZE);
    const hs = head.length, ts = tail.length;
    let parts = 0;

    try {
        while (fs.existsSync(`${base}-${parts + 1}.path`)) {
            const p = `${base}-${parts + 1}.path`;
            const size = fs.statSync(p).size;
            if (size < hs + ts) throw new Error(`Part ${parts + 1} corrupted`);

            const inFd = fs.openSync(p, 'r');
            try {
                const h = Buffer.allocUnsafe(hs), t = Buffer.allocUnsafe(ts);
                fs.readSync(inFd, h, 0, hs, 0);
                fs.readSync(inFd, t, 0, ts, size - ts);
                if (!h.equals(head) || !t.equals(tail)) throw new Error(`Part ${parts + 1} wrong head/tail`);

                for (let pos = hs, rem = size - hs - ts; rem > 0;) {
                    const n = fs.readSync(inFd, buf, 0, Math.min(rem, buf.length), pos);
                    if (n <= 0) throw new Error(`Read error in part ${parts + 1}`);
                    fs.writeSync(outFd, buf, 0, n);
                    pos += n; rem -= n;
                }
            } finally { fs.closeSync(inFd); }
            parts++;
        }
        if (!parts) throw new Error(`Part not found: ${base}-1.path`);
    } catch (e) {
        fs.closeSync(outFd);
        fs.rmSync(outPath, { force: true });
        throw e;
    }
    fs.closeSync(outFd);
    return parts;
}

(async () => {
    const mode = Number(process.argv[2]);
    const file = arg(3);
    if ((mode !== 0 && mode !== 1) || !file) {
        console.log('Error: invalid mode or missing file');
        process.exit(1);
    }

    try {
        const head = loadKey(arg(4), DEF_HEAD);
        const tail = loadKey(arg(5), DEF_TAIL);

        if (mode === 0) {
            const mb = parseInt(arg(6) || '12', 10);
            if (!mb || mb <= 0) throw new Error('size_mb must be > 0');
            const outBase = resolveOut(file, arg(7), file);
            const parts = split(file, outBase, mb * BUF_SIZE, head, tail);
            console.log(`Done: split into ${parts} parts (${outBase}-1.path ... ${outBase}-${parts}.path)`);
        } else {
            const fromPart = baseFromPart(file);
            const base = fromPart || file;
            const outPath = resolveOut(base, arg(7), fromPart ? base : `${base}.merged`);

            if (fs.existsSync(outPath)) {
                const ans = await ask(`File exists: ${outPath}. Overwrite? (y/N)`);
                if (ans.toLowerCase() !== 'y') return console.log('Cancelled.');
            }
            const parts = merge(base, outPath, head, tail);
            console.log(`Done: merged ${parts} parts -> ${outPath}`);
        }
    } catch (e) {
        console.log(`Error: ${e.message}`);
        process.exit(1);
    }
})();

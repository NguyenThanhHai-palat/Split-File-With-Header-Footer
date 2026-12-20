const fs = require('fs');
const path = require('path');

const DEF_HEAD = Buffer.from([0x7A, 0xE4, 0x0F]); //default
const DEF_TAIL = Buffer.from([0xA7, 0x4E, 0xF0]); //default
const BUF_SIZE = 1024 * 1024;

const loadKey = (key, def) => {
    if (!key) return def;
    if (Buffer.isBuffer(key)) return key;
    const { size } = fs.statSync(key);
    if (size === 0 || size > BUF_SIZE) throw new Error(`Key must be 1B - 1MB: ${key}`);
    return fs.readFileSync(key);
};

const baseFromPart = (p) => {
    const m = path.basename(p).match(/^(.*)-(\d+)\.path$/);
    return m ? path.join(path.dirname(p), m[1]) : null;
};

const resolveOut = (src, out, def) =>
    !out ? def : (out.includes('/') || out.includes('\\') ? out : path.join(path.dirname(src), out));

function split(file, opts = {}) {
    const size = fs.statSync(file).size;
    if (!size) throw new Error('Source file is empty');

    const head = loadKey(opts.head, DEF_HEAD);
    const tail = loadKey(opts.tail, DEF_TAIL);
    const mb = opts.sizeMb || 12;
    if (mb <= 0) throw new Error('sizeMb must be > 0');

    const chunkBytes = mb * BUF_SIZE;
    const outBase = resolveOut(file, opts.out, file);
    const inFd = fs.openSync(file, 'r');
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

    return { parts, outBase };
}

function merge(file, opts = {}) {
    const head = loadKey(opts.head, DEF_HEAD);
    const tail = loadKey(opts.tail, DEF_TAIL);
    const fromPart = baseFromPart(file);
    const base = fromPart || file;
    const outPath = resolveOut(base, opts.out, fromPart ? base : `${base}.merged`);

    if (!opts.overwrite && fs.existsSync(outPath)) {
        throw new Error(`File exists: ${outPath}`);
    }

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
    return { parts, outPath };
}

module.exports = { split, merge, DEF_HEAD, DEF_TAIL };

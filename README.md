# Spilt-File-With-Header-Footer
# @palat26/split-file-with-hf (npm)

A lightweight utility for splitting large files into smaller parts and merging them back together. Each split part is wrapped with customizable **head** and **tail** marker bytes to validate integrity and prevent corrupted merges.

Available for **Node.js (npm)**, **C++ CLI**, and **Windows GUI**.

## Features

- **Custom Chunk Size**: Split any file into sequential parts (`<name>-1.path`, `<name>-2.path`, ...) with a configurable size in MB (default: `12 MB`).
- **Head & Tail Verification**: Automatically attaches custom or default marker bytes to the beginning and end of each part. Merging verifies both markers and removes incomplete output on error.
- **Flexible Keys**: Provide any 1 byte – 1 MB file (or `Buffer` in Node.js) as head/tail markers, or omit them to use the built-in default bytes.
- **Auto-Detection**: Passing a part file (e.g., `archive.zip-1.path`) automatically resolves the original output filename.
- **Zero Dependencies**: Uses only built-in standard libraries.

---

## Installation (Node.js / npm)

```bash
npm install @palat26/split-file-with-hf

``` 
## How 2 use on npm ?
```text
const { split, merge, DEF_HEAD, DEF_TAIL } = require('@palat26/split-file-with-hf');

// 1. Split a file using default 12 MB size and default head/tail markers
const resSplit = split('done.bin');
console.log(resSplit); // { parts: 3, outBase: 'done.bin' }

// 2. Split with custom options (file paths or Buffers for head/tail)
split('done.bin', {
  sizeMb: 10,
  head: 'k1.bin',       // or Buffer.from([...])
  tail: 'k2.bin',       // or Buffer.from([...])
  out: 'custom-name',   // optional
});

// 3. Merge parts back (passing either "done.bin-1.path" or "done.bin")
const resMerge = merge('done.bin-1.path', {
  head: 'k1.bin',
  tail: 'k2.bin',
  overwrite: true,      // default: false (throws error if output exists)
});
console.log(resMerge); // { parts: 3, outPath: 'done.bin' }

```
you can use this for stream video :)

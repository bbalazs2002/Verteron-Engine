#!/usr/bin/env node
// Renders the animated logo (an SVG with CSS keyframes) into the two animated WebP files of the editor's loading
// screen: the intro (played once) and the idle loop (repeated). Animated images keep playing while the page's
// main thread is busy (the engine's start-up), an SVG animation does not.
//
// The animation is stepped frame by frame in headless Chrome (every CSS animation paused at the frame's time),
// each frame is captured with a transparent background, and img2webp (libwebp) encodes the frames. The loop
// must be seamless: every endless animation of the SVG repeats within `--loop` seconds and has started by
// `--intro`; the script checks that the frame after the loop equals its first frame.
//
// Usage: node tools/logo/render_loader_webp.mjs --chrome <path> --svg <file> --out <dir>
//            [--name verteron-logo-dark] [--width 360] [--scale 2] [--fps 30] [--intro 7.2] [--loop 6.4]
//            [--quality 80] [--background transparent | <CSS colour>] [--encoder "<extra img2webp options>"]
// An opaque background (the loading screen's colour) compresses far better than an alpha channel.
// Writes <out>/<name>-intro.webp and <out>/<name>-loop.webp. Needs img2webp on the PATH (Debian: webp).

import { spawn, spawnSync } from 'node:child_process';
import { mkdirSync, mkdtempSync, readFileSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

function parseArgs(argv) {
  const args = { name: 'verteron-logo-dark', width: '360', scale: '2', fps: '30', intro: '7.2', loop: '6.4', quality: '80',
  background: 'transparent', encoder: '' };
  for (let i = 2; i < argv.length; i += 2) args[argv[i].replace(/^--/, '')] = argv[i + 1];
  if (!args.chrome || !args.svg || !args.out) {
    console.error('usage: render_loader_webp.mjs --chrome <path> --svg <file> --out <dir>');
    process.exit(2);
  }
  return args;
}

const args = parseArgs(process.argv);
const fps = Number(args.fps);
const introFrames = Math.round(Number(args.intro) * fps);
const loopFrames = Math.round(Number(args.loop) * fps);
const frameMs = (i) => (i * 1000) / fps;
// Whole milliseconds per frame that add up exactly (33, 33, 34, ... at 30 fps): the loader times the switch
// from the intro to the loop by the intro's length.
const durationMs = (i) => Math.round(frameMs(i + 1)) - Math.round(frameMs(i));

const work = mkdtempSync(join(tmpdir(), 'vt-logo-'));
const profile = join(work, 'profile');
const chrome = spawn(args.chrome, ['--no-sandbox', '--headless', '--remote-debugging-port=0', `--user-data-dir=${profile}`,
  '--hide-scrollbars', '--force-color-profile=srgb', 'about:blank'], { stdio: ['ignore', 'ignore', 'pipe'] });
const fail = (message) => { console.error(`render_loader_webp: ${message}`); chrome.kill('SIGKILL'); process.exit(1); };
setTimeout(() => fail('timeout'), 10 * 60 * 1000).unref();

const endpoint = await new Promise((resolve, reject) => {
  let buffer = '';
  chrome.stderr.on('data', (chunk) => {
    buffer += chunk;
    const match = buffer.match(/DevTools listening on (ws:\/\/\S+)/);
    if (match) resolve(match[1]);
  });
  chrome.on('exit', (code) => reject(new Error(`chrome exited (${code})`)));
});
const browser = new WebSocket(endpoint);
await new Promise((resolve) => browser.addEventListener('open', resolve));
let nextId = 1;
const pending = new Map();
browser.addEventListener('message', (event) => {
  const message = JSON.parse(event.data);
  if (message.id && pending.has(message.id)) {
    pending.get(message.id)(message);
    pending.delete(message.id);
  }
});
async function send(method, params = {}, sessionId) {
  const id = nextId++;
  browser.send(JSON.stringify({ id, method, params, sessionId }));
  const reply = await new Promise((resolve) => pending.set(id, resolve));
  if (reply.error) fail(`${method}: ${reply.error.message}`);
  return reply.result;
}

const width = Number(args.width);
const scale = Number(args.scale);
const { targetId } = await send('Target.createTarget', { url: 'about:blank' });
const { sessionId } = await send('Target.attachToTarget', { targetId, flatten: true });
await send('Page.enable', {}, sessionId);
await send('Emulation.setDeviceMetricsOverride', { width: width + 40, height: 600, deviceScaleFactor: scale, mobile: false }, sessionId);
await send('Emulation.setDefaultBackgroundColorOverride', { color: { r: 0, g: 0, b: 0, a: 0 } }, sessionId);

// The SVG inline (its CSS animations are then visible to document.getAnimations()), clipped to its own box as
// an <img> would show it.
const svg = readFileSync(args.svg, 'utf8').replace(/^<\?xml[^>]*>\s*/, '');
const html = `<!doctype html><html><head><style>html,body{margin:0;background:transparent}
#box{width:${width}px;overflow:hidden;background:${args.background}}#box>svg{display:block;width:100%;height:auto;overflow:hidden!important}</style></head>
<body><div id="box">${svg}</div></body></html>`;
const { frameTree } = await send('Page.getFrameTree', {}, sessionId);
await send('Page.setDocumentContent', { frameId: frameTree.frame.id, html }, sessionId);

async function evaluate(expression) {
  const { result, exceptionDetails } = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true }, sessionId);
  if (exceptionDetails) fail(exceptionDetails.exception?.description ?? exceptionDetails.text);
  return result.value;
}
const box = await evaluate(`(() => { const r = document.getElementById('box').getBoundingClientRect();
  return { x: r.x, y: r.y, width: r.width, height: r.height, animations: document.getAnimations().length,
    smil: document.querySelectorAll('#box animate, #box animateTransform, #box animateMotion, #box set').length }; })()`);
if (box.animations === 0) fail('the SVG has no CSS animations');
console.log(`render_loader_webp: ${box.animations} CSS + ${box.smil} SMIL animations, ${Math.round(box.width * scale)}x${Math.round(box.height * scale)} px, ` +
  `${introFrames} intro + ${loopFrames} loop frames at ${fps} fps`);

async function capture(ms) {
  // CSS animations follow document.getAnimations(); the SMIL <animate> elements (the grid bending under the
  // falling particle) run on the SVG's own clock, which has to be paused and set as well.
  await evaluate(`new Promise((resolve) => { for (const a of document.getAnimations()) { a.pause(); a.currentTime = ${ms}; }
    const svg = document.querySelector('#box > svg'); svg.pauseAnimations(); svg.setCurrentTime(${ms} / 1000);
    requestAnimationFrame(() => requestAnimationFrame(resolve)); })`);
  const { data } = await send('Page.captureScreenshot', { format: 'png', clip: { ...box, scale: 1 }, fromSurface: true }, sessionId);
  return Buffer.from(data, 'base64');
}

async function renderPart(part, first, count) {
  const dir = join(work, part);
  mkdirSync(dir);
  const files = [];
  for (let i = 0; i < count; ++i) {
    const file = join(dir, `${String(i).padStart(4, '0')}.png`);
    writeFileSync(file, await capture(frameMs(first + i)));
    files.push(file);
  }
  return files;
}

const introFiles = await renderPart('intro', 0, introFrames);
const loopFiles = await renderPart('loop', introFrames, loopFrames);
// Seamless: one loop later everything is where the loop started.
const wrapped = await capture(frameMs(introFrames + loopFrames));
// Compared in the page (decoded pixels, a small tolerance for anti-aliasing).
const difference = await evaluate(`(async () => {
  const load = (b64) => new Promise((resolve, reject) => { const i = new Image(); i.onload = () => resolve(i); i.onerror = reject; i.src = 'data:image/png;base64,' + b64; });
  const [a, b] = await Promise.all([load('${readFileSync(loopFiles[0]).toString('base64')}'), load('${wrapped.toString('base64')}')]);
  const pixels = (img) => { const c = document.createElement('canvas'); c.width = img.width; c.height = img.height;
    const g = c.getContext('2d'); g.drawImage(img, 0, 0); return g.getImageData(0, 0, c.width, c.height).data; };
  const pa = pixels(a), pb = pixels(b);
  let max = 0, count = 0;
  for (let i = 0; i < pa.length; i += 4) {
    const d = Math.max(Math.abs(pa[i] - pb[i]), Math.abs(pa[i + 1] - pb[i + 1]), Math.abs(pa[i + 2] - pb[i + 2]), Math.abs(pa[i + 3] - pb[i + 3]));
    if (d > 8) ++count;
    max = Math.max(max, d);
  }
  return { max, share: count / (pa.length / 4) };
})()`);
console.log(`render_loader_webp: loop seam: max channel difference ${difference.max}, ${(difference.share * 100).toFixed(3)} % of pixels over 8`);
if (difference.share > 0.001) {
  fail(`the loop is not seamless: the frame at ${(introFrames + loopFrames) / fps} s differs from the one at ${introFrames / fps} s ` +
    '(an endless animation does not repeat within --loop, or has not started by --intro)');
}
chrome.kill('SIGKILL');

mkdirSync(args.out, { recursive: true });
function encode(files, loopCount, output) {
  // --encoder replaces -lossy (e.g. "-mixed", "-near_lossless 60", "-lossy -sharp_yuv").
  const mode = args.encoder.trim() ? args.encoder.trim().split(/\s+/) : ['-lossy'];
  const command = ['-loop', String(loopCount), ...mode, '-q', args.quality, '-m', '6'];
  files.forEach((file, i) => command.push('-d', String(durationMs(i)), file));
  command.push('-o', output);
  const result = spawnSync('img2webp', command, { stdio: ['ignore', 'inherit', 'inherit'] });
  if (result.status !== 0) fail(`img2webp failed for ${output}`);
  console.log(`render_loader_webp: ${output} (${Math.round(statSync(output).size / 1024)} KB, ${files.length} frames)`);
}
encode(introFiles, 1, join(args.out, `${args.name}-intro.webp`));
encode(loopFiles, 0, join(args.out, `${args.name}-loop.webp`));
rmSync(work, { recursive: true, force: true });
process.exit(0);

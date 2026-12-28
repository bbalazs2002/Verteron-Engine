#!/usr/bin/env node
// Loads a page in headless Chrome (software WebGPU via SwiftShader), collects console output and
// exceptions, waits for a console line, and saves a screenshot. Used to verify the web build without a
// GPU or a display (CI, servers).
//
// Usage: node tools/webcheck.mjs --chrome <path> --url <url> [--wait-for <text>[||<text>...]] [--timeout 20000]
//                                [--screenshot out.png] [--settle 1500] [--size 800x500] [--cookie name=value]
// Exit code: 0 if the wait-for text appeared and no uncaught exception or console error (console.error or
// an engine "[error]" log line) occurred, 1 otherwise.

import { spawn } from 'node:child_process';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

function parseArgs(argv) {
  const args = { timeout: 20000, settle: 1500, size: '800x500' };
  for (let i = 2; i < argv.length; i += 2) args[argv[i].replace(/^--/, '').replace(/-(.)/g, (_, c) => c.toUpperCase())] = argv[i + 1];
  if (!args.chrome || !args.url) {
    console.error('usage: webcheck.mjs --chrome <path> --url <url> [--wait-for text] [--screenshot file]');
    process.exit(2);
  }
  return args;
}

const args = parseArgs(process.argv);
const [width, height] = args.size.split('x').map(Number);
const profile = mkdtempSync(join(tmpdir(), 'vt-webcheck-'));
const chrome = spawn(args.chrome, [
  '--no-sandbox', '--headless', '--remote-debugging-port=0', `--user-data-dir=${profile}`,
  '--enable-unsafe-webgpu', '--enable-features=Vulkan', '--use-vulkan=swiftshader',
  '--use-webgpu-adapter=swiftshader', '--use-angle=swiftshader', `--window-size=${width},${height}`,
  'about:blank',
], { stdio: ['ignore', 'ignore', 'pipe'] });

let finished = false;
function finish(code) {
  if (finished) return;
  finished = true;
  chrome.kill('SIGKILL');
  try { rmSync(profile, { recursive: true, force: true }); } catch {}
  process.exit(code);
}
setTimeout(() => { console.error('webcheck: timeout'); finish(1); }, Number(args.timeout) + 10000);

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
const listeners = [];
browser.addEventListener('message', (event) => {
  const message = JSON.parse(event.data);
  if (message.id && pending.has(message.id)) {
    pending.get(message.id)(message);
    pending.delete(message.id);
  } else {
    for (const listener of listeners) listener(message);
  }
});
function send(method, params = {}, sessionId) {
  const id = nextId++;
  browser.send(JSON.stringify({ id, method, params, sessionId }));
  return new Promise((resolve) => pending.set(id, resolve));
}

const { result: { targetId } } = await send('Target.createTarget', { url: 'about:blank' });
const { result: { sessionId } } = await send('Target.attachToTarget', { targetId, flatten: true });
await send('Runtime.enable', {}, sessionId);
await send('Page.enable', {}, sessionId);
await send('Emulation.setDeviceMetricsOverride', { width, height, deviceScaleFactor: 1, mobile: false }, sessionId);
if (args.cookie) {
  // A signed-in session for pages behind a login (the app service's editor page).
  const split = args.cookie.indexOf('=');
  await send('Network.setCookie', { name: args.cookie.slice(0, split), value: args.cookie.slice(split + 1), url: args.url }, sessionId);
}

// Every `||`-separated text must appear (in any order).
const pendingTexts = new Set(args.waitFor ? args.waitFor.split('||') : []);
let found = pendingTexts.size === 0;
let exceptions = 0;
let errors = 0;
let resolveFound;
const foundPromise = new Promise((resolve) => { resolveFound = resolve; if (found) resolve(); });
listeners.push((message) => {
  if (message.method === 'Runtime.consoleAPICalled') {
    const text = message.params.args.map((a) => a.value ?? a.description ?? '').join(' ');
    console.log(`[console.${message.params.type}] ${text}`);
    if (message.params.type === 'error' || text.includes('[error]')) errors++;
    for (const wanted of [...pendingTexts]) {
      if (text.includes(wanted)) pendingTexts.delete(wanted);
    }
    if (!found && pendingTexts.size === 0) { found = true; resolveFound(); }
  } else if (message.method === 'Runtime.exceptionThrown') {
    exceptions++;
    const details = message.params.exceptionDetails;
    console.log(`[exception] ${details.exception?.description ?? details.text}`);
  }
});

await send('Page.navigate', { url: args.url }, sessionId);
await Promise.race([foundPromise, new Promise((resolve) => setTimeout(resolve, Number(args.timeout)))]);
await new Promise((resolve) => setTimeout(resolve, Number(args.settle)));

if (args.screenshot) {
  const shot = await send('Page.captureScreenshot', { format: 'png' }, sessionId);
  writeFileSync(args.screenshot, Buffer.from(shot.result.data, 'base64'));
  console.log(`webcheck: screenshot saved to ${args.screenshot}`);
}
if (!found) console.error(`webcheck: did not appear: ${[...pendingTexts].map((t) => `'${t}'`).join(', ')}`);
if (errors > 0) console.error(`webcheck: ${errors} console error(s)`);
finish(found && exceptions === 0 && errors === 0 ? 0 : 1);

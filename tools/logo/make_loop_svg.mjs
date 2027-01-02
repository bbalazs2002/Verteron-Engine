#!/usr/bin/env node
// Makes the idle version of the animated logo: the finished logo from its first frame on, with only the endless
// animations (glow, floating crystal, sparks, the bar's light). For pages where the intro would look like a loading
// screen (the sign-in pages). Prints the SVG; a server test keeps the stored file in step with the animated logo.
//
// Usage: node tools/logo/make_loop_svg.mjs docs/design/logos/verteron-logo-dark-animated.svg \
//            > docs/design/logos/verteron-logo-dark-loop.svg

import { readFileSync } from 'node:fs';

const START = 7.2; // seconds: the intro is over and every endless animation runs (as in render_loader_webp.mjs)

const source = readFileSync(process.argv[2], 'utf8');
const [, before, css, after] = /^([^]*?<style>\n)([^]*?)(<\/style>[^]*)$/.exec(source);
const earlier = (seconds) => `${+(Number(seconds) - START).toFixed(2)}s`;

const endless = new Set();
const keyframes = new Set();
const rules = [];
for (const line of css.split('\n')) {
  const [, name, body] = /^\.(vx-[\w]+)\{(.*)\}$/.exec(line) ?? [];
  if (!body?.includes(' infinite')) continue;
  endless.add(name);
  keyframes.add(/animation:(vx-\w+)/.exec(body)[1]);
  const [, declarations, animation] = /^(.*?)animation:(.*)$/.exec(body);
  const times = animation.match(/(?<= )[\d.]+s/g);
  rules.push(`.${name}{${declarations}animation:${times.length > 1 ? animation.replace(` ${times[1]}`, ` ${earlier(parseFloat(times[1]))}`) : animation}}`);
}
rules.push('.vx-still{display:none}');
for (const line of css.split('\n')) {
  if (keyframes.has(/^@keyframes (vx-\w+)/.exec(line)?.[1]) || line.startsWith('@media')) rules.push(line);
}

// The intro's own shapes (trail, flash) go; what it moved into place stays as drawn.
let body = after
  .replace(/<metadata>[^]*?<\/metadata>\s*/, '') // the signature of the original file does not fit this one
  .replace(/<path class="vx-trail"[^>]*\/>/, '')
  .replace(/<g [^>]*><circle class="vx-flash"[^>]*\/><\/g>\n/, '')
  .replace(/ class="(vx-[^"]+)"( style="animation-delay:([\d.]+)s")?/g, (all, name, style, delay) => {
    if (name === 'vx-still' || name === 'vx-live') return all;
    if (!endless.has(name)) return '';
    return ` class="${name}"${style ? ` style="animation-delay:${earlier(delay)}"` : ''}`;
  });
for (const [definition, id] of body.matchAll(/<(?:radial|linear)Gradient id="([^"]+)"[^]*?<\/(?:radial|linear)Gradient>\n?/g)) {
  if (!body.includes(`url(#${id})`)) body = body.replace(definition, '');
}
process.stdout.write(`${before.replace(/ xmlns:c2pa="[^"]*"/, '')}${rules.join('\n')}\n${body}`);

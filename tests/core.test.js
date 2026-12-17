// Checks the page's pure part of src/ui.html (between its "core" and "page" marker lines).
// Run: node tests/core.test.js
'use strict';
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const assert = require('assert/strict');

const html = fs.readFileSync(path.join(__dirname, '..', 'src', 'ui.html'), 'utf8');
const from = html.indexOf('// ---------- core (pure: no DOM) ----------');
const to = html.indexOf('// ---------- page ----------');
assert.ok(from > 0 && to > from, 'marker lines not found in src/ui.html');
const ctx = vm.createContext({});
vm.runInContext(html.slice(from, to), ctx);
const g = name => vm.runInContext(name, ctx);

let failed = 0, passed = 0;
function test(name, fn) {
  try { fn(); passed++; } catch (e) { failed++; console.log(`FAIL ${name}\n  ${e.message.split('\n').join('\n  ')}`); }
}

test('both languages have the same words', () => {
  const W = g('WORDS');
  assert.deepEqual(Object.keys(W['zh-TW']).sort(), Object.keys(W.en).sort());
  for (const k of [...html.matchAll(/data-t="([^"]+)"/g)].map(m => m[1])) assert.ok(W.en[k] !== undefined, k);
  for (const m of g('MODES')) assert.ok(W.en['m_' + m] && W.en['d_' + m], m);
});

test('the modes are ruler.h\'s, and every setting is one core.h keeps', () => {
  const ruler = fs.readFileSync(path.join(__dirname, '..', 'src', 'ruler.h'), 'utf8');
  const core = fs.readFileSync(path.join(__dirname, '..', 'src', 'core.h'), 'utf8');
  assert.ok(ruler.includes('const char* const kModes[] = {"bounds", "cross", "horizontal", "vertical"};'));
  assert.deepEqual(JSON.parse(JSON.stringify(g('MODES'))), ['bounds', 'cross', 'horizontal', 'vertical']);
  for (const k of ['mode', 'tolerance', 'loupe']) {
    assert.ok(html.includes(`set('${k}'`), 'page sends ' + k);
    assert.ok(core.includes(`k == "${k}"`), 'core.h takes ' + k);
  }
});

console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);

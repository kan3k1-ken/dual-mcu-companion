/* Execute the JavaScript shipped as C string literals, including its real save handler. */
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const test = require('node:test');
const vm = require('node:vm');

const source = fs.readFileSync(path.join(__dirname, '../app/pwa_assets.c'), 'utf8');
const start = source.indexOf('static const char APP_JS[] =');
const end = source.indexOf('static const char MANIFEST[]', start);
assert.ok(start >= 0 && end > start, 'production APP_JS declaration must exist');
const script = source.slice(start, end).match(/"(?:[^"\\]|\\.)*"/g).map(JSON.parse).join('');

function browser(response = {state: 'QUEUED', reason: 'OK'}) {
  const nodes = new Map();
  const requests = [];
  function node(id) {
    if (!nodes.has(id)) {
      nodes.set(id, {id, value: '', textContent: '', disabled: false, hidden: false,
        dataset: {}, handlers: {}, addEventListener(event, handler) { this.handlers[event] = handler; }});
    }
    return nodes.get(id);
  }
  const context = {
    document: {getElementById: node, querySelectorAll: () => []},
    sessionStorage: {getItem: () => null, setItem() {}},
    setInterval() {}, setTimeout() {}, location: {reload() {}},
    fetch: async (url, options = {}) => {
      requests.push({url, options});
      if (url === '/api/v1/wifi/config' && response instanceof Error) throw response;
      return {json: async () => url === '/api/v1/wifi/config' ? response : {state: 'NOT_AVAILABLE'}};
    },
  };
  new vm.Script(script, {filename: 'device-app.js'}).runInNewContext(context);
  node('bootstrap-key').value = 'setup-fixture-key';
  node('wifi-ssid').value = 'fixture-hotspot';
  node('wifi-password').value = 'fixture-password';
  return {node, requests};
}

test('complete production script parses and binds the Wi-Fi save action', () => {
  const page = browser();
  assert.equal(typeof page.node('wifi-save').handlers.click, 'function');
});

test('Wi-Fi-only save sends the exact authenticated request with all Xiaozhi fields empty', async () => {
  const page = browser();
  await page.node('wifi-save').handlers.click();
  const writes = page.requests.filter(r => r.options.method === 'POST');
  assert.equal(writes.length, 1);
  assert.equal(writes[0].url, '/api/v1/wifi/config');
  assert.equal(writes[0].options.headers['X-Companion-Bootstrap-Key'], 'setup-fixture-key');
  assert.deepEqual(JSON.parse(writes[0].options.body), {ssid: 'fixture-hotspot', password: 'fixture-password'});
  assert.equal(page.node('bootstrap-state').textContent, 'OK');
  assert.equal(page.node('wifi-save').disabled, false);
});

test('authentication refusal is visible and re-enables save', async () => {
  const page = browser({state: 'REJECTED', reason: 'AUTH_REQUIRED'});
  await page.node('wifi-save').handlers.click();
  assert.equal(page.node('bootstrap-state').textContent, 'AUTH_REQUIRED');
  assert.equal(page.node('wifi-save').disabled, false);
});

test('network failure is visible and re-enables save', async () => {
  const page = browser(new Error('fixture network failure'));
  await page.node('wifi-save').handlers.click();
  assert.equal(page.node('bootstrap-state').textContent, 'OFFLINE');
  assert.equal(page.node('wifi-save').disabled, false);
});

test('partially filled optional Xiaozhi configuration cannot submit a partial setup', async () => {
  const page = browser();
  page.node('xiaozhi-endpoint').value = 'wss://fixture.invalid';
  await page.node('wifi-save').handlers.click();
  assert.equal(page.requests.filter(r => r.options.method === 'POST').length, 0);
  assert.equal(page.node('bootstrap-state').textContent, 'XIAOZHI_FIELDS_REQUIRED');
  assert.equal(page.node('wifi-save').disabled, false);
});

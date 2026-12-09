#!/usr/bin/env node
'use strict';

const fs = require('fs');
const http = require('http');
const net = require('net');
const path = require('path');
const { spawn } = require('child_process');
const h = require('../lib/harness.cjs');

const MOD_ID = 'ogre_permanent_suspend';
const QUERY =
  'OGRE_NO_AUDIO=1&OGRE_SAVE=assets/escort_suspend.bin&OGRE_SCENE=title' +
  '&OGRE_SCENE_LOG=1&OGRE_TAP_MS=2000&OGRE_TAP_SCENE_BUTTON=title:start:6,0x12:a:6';
const SLICE_START = 0x30b0;
const SLICE_END = 0x30bc;
const EXPECTED_VANILLA_PREFIX = '00 00 00 00';
const EXPECTED_PATCHED_SLICE = '98 da 84 20 51 75 65 73 74 4f 47 33';

const toHex = (buf) =>
  Array.from(buf, (b) => b.toString(16).padStart(2, '0')).join(' ');

const diffCount = (a, b) => {
  const len = Math.max(a.length, b.length);
  let diffs = 0;
  for (let i = 0; i < len; i++) {
    if (a[i] !== b[i]) diffs++;
  }
  return diffs;
};

const normScene = (id) => {
  if (typeof id === 'number') {
    return '0x' + id.toString(16).toUpperCase().padStart(4, '0');
  }
  const s = String(id || '').trim();
  const n = /^0x/i.test(s) ? parseInt(s, 16) : parseInt(s, 10);
  return Number.isFinite(n)
    ? '0x' + n.toString(16).toUpperCase().padStart(4, '0')
    : s.toUpperCase();
};

const canReach = (url) =>
  new Promise((resolve) => {
    const req = http.get(url, (res) => {
      res.resume();
      resolve(res.statusCode >= 200 && res.statusCode < 500);
    });
    req.on('error', () => resolve(false));
    req.setTimeout(1500, () => {
      req.destroy();
      resolve(false);
    });
  });

const findFreePort = () =>
  new Promise((resolve, reject) => {
    const srv = net.createServer();
    srv.listen(0, '127.0.0.1', () => {
      const addr = srv.address();
      srv.close(() => resolve(addr.port));
    });
    srv.on('error', reject);
  });

const startServer = async () => {
  const port = await findFreePort();
  const serverScript = path.join(h.REPO_ROOT, 'debug', 'server.py');
  const child = spawn('python3', [serverScript, '--port', String(port)], {
    cwd: h.REPO_ROOT,
    stdio: 'ignore',
  });
  const baseUrl = `http://127.0.0.1:${port}/app/web/index.html`;
  const deadline = Date.now() + 10000;
  while (Date.now() < deadline) {
    if (child.exitCode !== null) {
      throw new Error(`debug/server.py exited early with code ${child.exitCode}`);
    }
    if (await canReach(baseUrl)) {
      return { baseUrl, stop: () => child.kill('SIGTERM') };
    }
    await h.sleep(200);
  }
  child.kill('SIGTERM');
  throw new Error('TIMEOUT waiting for debug/server.py');
};

const buildUrl = (baseUrl) => {
  const sep = baseUrl.includes('?') ? '&' : '?';
  return baseUrl.includes('OGRE_SAVE=') ? baseUrl : `${baseUrl}${sep}${QUERY}`;
};

const readActiveScene = async (page) => {
  const id = await page
    .evaluate(() =>
      typeof Module !== 'undefined' &&
      typeof Module._ogre_web_active_scene === 'function'
        ? Module._ogre_web_active_scene()
        : -1
    )
    .catch(() => -1);
  if (id >= 0 && id !== 0xffff) return normScene(id);
  const lines = await page
    .evaluate(() => (window.ogreLog ? window.ogreLog.find(/\[scene\]/) : []))
    .catch(() => []);
  const last = lines.length ? lines[lines.length - 1] : '';
  const m = /id=0x([0-9a-fA-F]+)/.exec(last);
  return m ? normScene('0x' + m[1]) : '';
};

const waitForScene = async (page, targetScene, timeoutMs, fallbackKey) => {
  const want = normScene(targetScene);
  const start = Date.now();
  const deadline = start + timeoutMs;
  let nextTap = start + 15000;
  while (Date.now() < deadline) {
    const active = await readActiveScene(page);
    if (active === want) return true;
    const seen = await page
      .evaluate(
        (s) =>
          Boolean(
            window.ogreLog &&
              window.ogreLog.find(/\[scene\]/).some((l) => l.toUpperCase().includes(s))
          ),
        want
      )
      .catch(() => false);
    if (seen) return true;
    if (fallbackKey && Date.now() >= nextTap) {
      await page.keyboard.down(fallbackKey).catch(() => {});
      await h.sleep(600);
      await page.keyboard.up(fallbackKey).catch(() => {});
      nextTap = Date.now() + 2500;
    }
    await h.sleep(400);
  }
  return false;
};

const runCase = async (cfg, opts) => {
  const { label, enableMod, expectedBytes, timeoutMs, settleMs } = opts;
  const browser = await h.launch(cfg);
  const context = await browser.newContext();
  const page = await context.newPage();
  const errors = h.attachDiagnostics(page);
  const t0 = Date.now();

  try {
    await h.gotoPage(page, cfg);
    await page.waitForFunction(
      () =>
        Boolean(
          window.ogreLog &&
            window.ogreLog.contains('[web:save] imported') &&
            typeof Module !== 'undefined' &&
            typeof Module._ogre_web_mods_scan === 'function'
        ),
      null,
      { timeout: 30000 }
    );
    const count = await h.withTimeout(
      page.evaluate(() => Module._ogre_web_mods_scan()),
      30000,
      `${label}:scan`
    );
    const modState = await h.withTimeout(
      page.evaluate(
        ({ modId, enable, n }) => {
          Module.ccall(
            'ogre_web_mod_set_enabled',
            'void',
            ['string', 'number'],
            [modId, enable ? 1 : 0]
          );
          const mods = [];
          for (let i = 0; i < n; i++) {
            mods.push({
              id: Module.UTF8ToString(Module._ogre_web_mods_id(i)),
              enabled: Module._ogre_web_mods_enabled(i) !== 0,
            });
          }
          return { count: n, mods };
        },
        { modId: MOD_ID, enable: enableMod, n: count }
      ),
      20000,
      `${label}:set_enabled`
    );

    await h.loadRom(page, cfg);

    const reached0012 = await waitForScene(page, '0x0012', timeoutMs, 'Enter');
    const reached0003 = reached0012
      ? await waitForScene(page, '0x0003', timeoutMs, 'KeyX')
      : false;

    if (reached0003) {
      await page
        .waitForFunction(
          () =>
            Boolean(
              window.ogreLog &&
                window.ogreLog.contains('[save] game writes the battery (SRAM) save')
            ),
          null,
          { timeout: 10000 }
        )
        .catch(() => {});
    }

    await h.sleep(settleMs);

    const saveBytesArr = await page.evaluate(() => {
      if (!window.ogreSave || !Module.FS || !Module.FS.analyzePath) return null;
      if (!Module.FS.analyzePath(window.ogreSave.path).exists) return null;
      return Array.from(Module.FS.readFile(window.ogreSave.path));
    });

    const fullLog = await page
      .evaluate(() => (window.ogreLog ? window.ogreLog.text() : ''))
      .catch(() => '');

    const saveBuf = saveBytesArr ? Buffer.from(saveBytesArr) : Buffer.alloc(0);
    const sliceHex =
      saveBuf.length >= SLICE_END
        ? toHex(saveBuf.subarray(SLICE_START, SLICE_END))
        : '';
    const prefixHex =
      saveBuf.length >= SLICE_START + 4
        ? toHex(saveBuf.subarray(SLICE_START, SLICE_START + 4))
        : '';
    const diffs = saveBuf.length ? diffCount(saveBuf, expectedBytes) : -1;
    const modLoaded = fullLog.includes(`Loading mod ${MOD_ID}`);
    const sramWriteLogged = fullLog.includes(
      '[save] game writes the battery (SRAM) save'
    );
    const sceneLines = fullLog
      .split('\n')
      .filter((l) => l.includes('[scene]'))
      .map((l) => l.trim());

    return {
      label,
      enableMod,
      elapsedMs: Date.now() - t0,
      modState,
      reached0012,
      reached0003,
      modLoaded,
      sramWriteLogged,
      saveSize: saveBuf.length,
      sliceHex,
      prefixHex,
      diffCount: diffs,
      sceneLines,
      errors,
      fullLog,
    };
  } finally {
    await context.close().catch(() => {});
    await browser.close().catch(() => {});
  }
};

(async () => {
  const { opts } = h.parseArgs();
  const cfg = h.resolveConfig(opts);
  const source = path.resolve(
    opts.save || path.join(h.REPO_ROOT, 'assets', 'escort_suspend.bin')
  );
  const prefix = h.outPrefix(cfg, opts.out || 'permanent-suspend');
  const timeoutMs = h.num(opts.timeout, 120) * 1000;
  const settleMs = h.num(opts.settle, 2000);
  const expectedBytes = fs.readFileSync(source);

  let server = null;
  let baseUrl = opts.url || cfg.url;
  if (!opts.url && !(await canReach(baseUrl))) {
    server = await startServer();
    baseUrl = server.baseUrl;
  }

  const runCfg = { ...cfg, url: buildUrl(baseUrl) };

  try {
    const runA = await runCase(runCfg, {
      label: 'A-vanilla',
      enableMod: false,
      expectedBytes,
      timeoutMs,
      settleMs,
    });
    h.writeOut(prefix, 'A-log.txt', runA.fullLog);

    const runB = await runCase(runCfg, {
      label: 'B-patched',
      enableMod: true,
      expectedBytes,
      timeoutMs,
      settleMs,
    });
    h.writeOut(prefix, 'B-log.txt', runB.fullLog);

    const passA =
      runA.reached0012 &&
      runA.reached0003 &&
      !runA.modLoaded &&
      runA.saveSize === 32768 &&
      runA.prefixHex === EXPECTED_VANILLA_PREFIX &&
      runA.errors.length === 0;

    const passB =
      runB.reached0012 &&
      runB.reached0003 &&
      runB.modLoaded &&
      runB.saveSize === 32768 &&
      runB.sliceHex === EXPECTED_PATCHED_SLICE &&
      runB.diffCount === 0 &&
      runB.errors.length === 0;

    const ok = passA && passB;

    h.writeErrors(prefix, [...runA.errors, ...runB.errors]);
    h.writeJson(prefix, 'result.json', {
      url: runCfg.url,
      source,
      ok,
      passA,
      passB,
      runA: { ...runA, fullLog: undefined },
      runB: { ...runB, fullLog: undefined },
    });

    console.log(
      `Run A (vanilla): 0x0012=${runA.reached0012} 0x0003=${runA.reached0003} ` +
        `modLoaded=${runA.modLoaded} sramWrite=${runA.sramWriteLogged} ` +
        `0x30B0..0x30BB=[${runA.sliceHex}] diffs=${runA.diffCount} pass=${passA}`
    );
    console.log(
      `Run B (patched): 0x0012=${runB.reached0012} 0x0003=${runB.reached0003} ` +
        `modLoaded=${runB.modLoaded} sramWrite=${runB.sramWriteLogged} ` +
        `0x30B0..0x30BB=[${runB.sliceHex}] diffs=${runB.diffCount} pass=${passB}`
    );
    console.log(ok ? 'PERMANENT SUSPEND OK' : 'PERMANENT SUSPEND FAILED');
    process.exitCode = ok ? 0 : 2;
  } finally {
    if (server) server.stop();
  }
})().catch((e) => {
  console.error('FATAL', e.stack || e.message);
  process.exit(1);
});

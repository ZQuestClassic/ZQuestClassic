import fs from 'fs';
import path from 'path';
import puppeteer from 'puppeteer';
import statikk from 'statikk';
import { blockNonLocalRequests, setupConsoleListener } from './utils.js';

const buildFolder = process.argv[2];
const target = process.argv[3];
const args = process.argv.slice(4);

const server = await statikk({
  coi: true,
  root: `${buildFolder}/packages/web`,
});
await new Promise(resolve => server.server.once('listening', resolve));

const openUrl = new URL(target, server.url);
openUrl.searchParams.append('storage', 'idb');

const camelize = s => s.replace(/-./g, x=>x[1].toUpperCase());

const processedArgs = {};
let previousArg;

for (let arg of args) {
  if (!arg.startsWith('-') && !previousArg) {
    if (processedArgs.open) throw new Error('unexpected arg ' + arg);
    processedArgs.open = arg;
    continue;
  }

  if (!arg.startsWith('-') && previousArg) {
    if (!Array.isArray(processedArgs[previousArg])) {
      processedArgs[previousArg] = [];
    }
    processedArgs[previousArg].push(arg);
    continue;
  }

  arg = camelize(arg);
  arg = arg[0].toLowerCase() + arg.slice(1);
  processedArgs[arg] = true;

  previousArg = arg;
}

if (processedArgs.test) {
  processedArgs.dmap = processedArgs.test[1];
  processedArgs.screen = processedArgs.test[2];
  processedArgs.test = processedArgs.test[0];
}

for (const [key, value] of Object.entries(processedArgs)) {
  if (value === true) {
    openUrl.searchParams.set(key, '');
  } else {
    openUrl.searchParams.set(key, value);
  }
}

// ZC_WEB_PRELOAD_FILES="hostsrc:pagedest,..." copies host files (or directories,
// recursively) into the page's filesystem before the program starts.
// ZC_WEB_OUTPUT_FILES="pagesrc:hostdest,..." copies files out after it exits (if they
// exist).
// Page paths have no ':', so split on the one nearest the page path: a Windows host
// path (C:\...) can have one.
function parsePairs(value, hostFirst) {
  if (!value) return [];
  return value.split(',').filter(Boolean).map(pair => {
    const i = hostFirst ? pair.lastIndexOf(':') : pair.indexOf(':');
    return [pair.slice(0, i), pair.slice(i + 1)];
  });
}

function readPreloadFiles() {
  const files = [];
  const add = (src, dest) => {
    if (fs.statSync(src).isDirectory()) {
      for (const name of fs.readdirSync(src)) add(path.join(src, name), `${dest.replace(/\/$/, '')}/${name}`);
    } else {
      files.push({ dest, b64: fs.readFileSync(src).toString('base64') });
    }
  };
  for (const [src, dest] of parsePairs(process.env.ZC_WEB_PRELOAD_FILES, true)) add(src, dest);
  return files;
}

async function run() {
  console.log(openUrl.href);
  const browser = await puppeteer.launch({
    headless: openUrl.searchParams.has('headless') ? 'new' : false,
  });
  const page = await browser.newPage();
  await blockNonLocalRequests(page);
  if (process.env.ZC_WEB_PRELOAD_FILES) {
    await page.exposeFunction('zcTestReadPreloadFiles', readPreloadFiles);
    await page.evaluateOnNewDocument(() => {
      window.zcTestBeforeMain = async () => {
        for (const { dest, b64 } of await window.zcTestReadPreloadFiles()) {
          const bytes = Uint8Array.from(atob(b64), c => c.charCodeAt(0));
          FS.mkdirTree(dest.substring(0, dest.lastIndexOf('/')) || '/');
          FS.writeFile(dest, bytes);
        }
      };
    });
  }
  let hasExited = false;
  let exitCode = -1;
  const onClose = async () => {
    await browser.close();
    await server.server.close();
  };

  const consoleListener = setupConsoleListener(page);
  page.on('pageerror', e => {
    process.stderr.write(e.toString());
    process.stderr.write(e.stack);
    process.stderr.write('\n');
    hasExited = true;
  });

  page.on('console', (e) => {
    const type = e.type();
    const text = e.text();

    if (type === 'error' || type === 'warning') {
      process.stderr.write(text);
      process.stderr.write('\n');
    } else {
      process.stdout.write(text);
      process.stdout.write('\n');
    }

    const bad = [
      'worker sent an error',
      'ERR_BLOCKED_BY_RESPONSE',
      'ERR_CONNECTION_RESET',
      // shutdown_timers
      // failed: _al_vector_size(&active_timers) == 0, at: /Users/connorclark/code/ZeldaClassic-secondary/build_emscripten/_deps/allegro5-src/src/timernu.c,146,shutdown_timers
      'Uncaught RuntimeError',
      'Aborted(native code called abort())',
      'Assert failed',
    ];
    if (bad.some(t => text.includes(t))) {
      onClose();
      process.exit(1);
    }
  });

  await page.goto(openUrl, {
    waitUntil: 'networkidle2',
  });

  consoleListener.waitFor(/exit with code:/).then(text => {
    hasExited = true;
    exitCode = Number(text.replace('exit with code:', ''));
  });

  await consoleListener.waitFor(/Initializing Allegro|exit with code/);

  while (!hasExited && !page.isClosed()) {
    await new Promise(resolve => setTimeout(resolve, 1000));
  }

  if (!page.isClosed()) {
    const allegroLog = await page.evaluate(() => {
      return new TextDecoder().decode(FS.readFile('allegro.log'));
    });
    console.log(allegroLog);

    for (const [src, dest] of parsePairs(process.env.ZC_WEB_OUTPUT_FILES, false)) {
      const b64 = await page.evaluate((src) => {
        if (!FS.analyzePath(src).exists) return null;
        const bytes = FS.readFile(src);
        let binary = '';
        for (let i = 0; i < bytes.length; i += 0x8000) {
          binary += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
        }
        return btoa(binary);
      }, src);
      if (b64 === null) continue;
      fs.mkdirSync(path.dirname(dest), { recursive: true });
      fs.writeFileSync(dest, Buffer.from(b64, 'base64'));
    }
  }

  await onClose();

  return exitCode;
}

process.exit(await run());

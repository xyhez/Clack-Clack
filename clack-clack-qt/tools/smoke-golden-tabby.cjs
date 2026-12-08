// 美短金虎斑（zijun）专项验收：跑真实 Qt 页面与 Canvas，不修改用户设置。
// 用法：node tools/smoke-golden-tabby.cjs <portable-exe> <output-directory>
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const { spawn } = require('node:child_process');

const executable = path.resolve(process.argv[2]);
const output = path.resolve(process.argv[3]);
fs.mkdirSync(output, { recursive: true });
const config = path.join(output, 'config');
fs.mkdirSync(config, { recursive: true });
const port = 9412;
const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
const errors = [];

const NAMES = {
  "zh": "美短金虎斑",
  "en": "Golden American Shorthair",
  "de": "Goldene Amerikanisch Kurzhaar",
  "es": "American Shorthair dorado",
  "fr": "American Shorthair doré",
  "ja": "アメリカンショートヘア ゴールデン",
  "ko": "아메리칸 숏헤어 골든",
  "ru": "Золотая американская короткошёрстная",
  "uk": "Золотая американська короткошерста"
};

async function connect(target) {
  const ws = new WebSocket(target.webSocketDebuggerUrl);
  await new Promise((resolve, reject) => {
    ws.addEventListener('open', resolve, { once: true });
    ws.addEventListener('error', reject, { once: true });
  });
  let id = 0;
  const pending = new Map();
  ws.addEventListener('message', event => {
    const result = JSON.parse(event.data);
    if (result.method === 'Runtime.exceptionThrown') errors.push(result.params.exceptionDetails);
    if (result.method === 'Runtime.consoleAPICalled' && result.params.type === 'error') errors.push(result.params);
    const request = pending.get(result.id);
    if (request) {
      pending.delete(result.id);
      clearTimeout(request.timeout);
      result.error ? request.reject(result.error) : request.resolve(result.result);
    }
  });
  const send = (method, params = {}) => new Promise((resolve, reject) => {
    const requestId = ++id;
    const timeout = setTimeout(() => { pending.delete(requestId); reject(new Error(method + ' timed out')); }, 10000);
    pending.set(requestId, { resolve, reject, timeout });
    ws.send(JSON.stringify({ id: requestId, method, params }));
  });
  const evaluate = async expression => {
    const result = await send('Runtime.evaluate', { expression, awaitPromise: true, returnByValue: true });
    if (result.exceptionDetails) throw new Error(JSON.stringify(result.exceptionDetails));
    return result.result.value;
  };
  await send('Runtime.enable');
  return { evaluate, send, close: () => ws.close() };
}

async function launch() {
  const child = spawn(executable, [], { windowsHide: true, stdio: 'ignore', env: {
    ...process.env, CLACK_CONFIG_DIR: config, CLACK_DEBUG_INSTANCE_KEY: 'clack-golden-tabby-smoke',
    CLACK_DEBUG_OPEN_SETTINGS: '1', CLACK_DEBUG_QUIT_MS: '60000',
    QTWEBENGINE_REMOTE_DEBUGGING: `127.0.0.1:${port}`, CLACK_LOG_FILE: path.join(output, 'app.log')
  }});
  let main, settings;
  try {
    for (let attempt = 0; attempt < 50; attempt++) {
      await sleep(200);
      try {
        const targets = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
        main = targets.find(t => t.url.endsWith('/index.html'));
        settings = targets.find(t => t.url.endsWith('/settings.html'));
        if (main && settings) break;
      } catch {}
    }
    assert(main && settings, 'Qt 页面未加载');
    const app = await connect(main), prefs = await connect(settings);
    for (let attempt = 0; attempt < 40; attempt++) {
      if (await prefs.evaluate('!!document.querySelector("#breed")')) return { child, app, prefs };
      await sleep(100);
    }
    throw new Error('设置页未就绪');
  } catch (error) { child.kill(); throw error; }
}

const patch = (app, settings) => app.evaluate(`window.__TAURI_INTERNALS__.invoke('update_settings',{patch:${JSON.stringify(settings)}})`);
async function capture(app, name) {
  const image = await app.send('Page.captureScreenshot', { format: 'png' });
  fs.writeFileSync(path.join(output, name + '.png'), Buffer.from(image.data, 'base64'));
}
async function stop(session) {
  await session.app.evaluate('window.__TAURI_INTERNALS__.invoke("quit_app")').catch(() => {});
  session.app.close(); session.prefs.close();
  if (session.child.exitCode === null) await Promise.race([
    new Promise(resolve => session.child.once('exit', resolve)), sleep(2000)
  ]);
  if (session.child.exitCode === null) session.child.kill();
}

(async () => {
  fs.writeFileSync(path.join(config, 'settings.json'), JSON.stringify({
    language: 'zh', breed: 'black', duelVoice: false,
    breedNames: { __goldenSmoke: 'isolated-test' }
  }));
  let session = await launch();
  const report = {};
  try {
    const initialState = await session.app.evaluate('window.__TAURI_INTERNALS__.invoke("get_state")');
    assert.equal(initialState.settings.breedNames.__goldenSmoke, 'isolated-test',
      '可执行文件不支持独立测试配置，已停止验收');
    const options = await session.prefs.evaluate('Array.from(document.querySelector("#breed").options,o=>({value:o.value,text:o.text}))');
    assert.deepEqual(options.find(o => o.value === 'zijun'), { value: 'zijun', text: NAMES.zh });
    assert.equal(options.length, 9);
    assert.equal(options.some(o => o.value === "dango"), false);
    report.settingsOption = true;

    await session.prefs.evaluate('document.querySelector("#breed").value="zijun";document.querySelector("#breed").dispatchEvent(new Event("change",{bubbles:true}))');
    await sleep(3300); await capture(session.app, 'handover-in');
    await sleep(7800); await capture(session.app, 'zijun');
    report.nativeSelection = true;

    const state = await session.app.evaluate('window.__TAURI_INTERNALS__.invoke("get_state")');
    assert.equal(state.settings.breed, 'zijun');
    assert.equal(JSON.parse(fs.readFileSync(path.join(config, 'settings.json'))).breed, 'zijun');

    await capture(session.prefs, 'settings');
    report.canvas = await session.app.evaluate(`(() => {
      const c=document.querySelector('canvas'),p=c.getContext('2d').getImageData(0,0,c.width,c.height).data;
      let golden=0, brown=0, green=0, silver=0;
      for(let i=0;i<p.length;i+=4){
        const r=p[i],g=p[i+1],b=p[i+2],a=p[i+3];
        if(a<200||Math.floor(i/4/c.width)>330) continue;
        if(r>=185&&r<=225&&g>=140&&g<=185&&b>=80&&b<=130&&r>g&&g>b) golden++;
        if(r>=45&&r<=120&&g>=25&&g<=90&&b>=10&&b<=65&&r>g&&g>b) brown++;
        if(r>=140&&r<=185&&g>=155&&g<=200&&b>=65&&b<=120&&g>r) green++;
        if(r>=180&&r<=225&&g>=185&&g<=230&&b>=190&&b<=235&&b>=r) silver++;
      }
      return { width:c.width, height:c.height, golden, brown, green, silver };
    })()`);
    assert(report.canvas.golden > 4000, '金棕底毛未渲染');
    assert(report.canvas.brown > 500, '深棕虎斑未渲染');
    assert(report.canvas.green > 50, '橄榄绿眼睛未渲染');
    assert(report.canvas.silver < 50, '仍在使用银色配色');

    report.patterns = await session.app.evaluate(`(async () => {
      const m=await import('/assets/golden-tabby.js'),c=document.createElement('canvas');c.width=564;c.height=480;
      const ctx=c.getContext('2d'),pal=m.goldenTabbyPalette;
      const painted=()=>{const p=ctx.getImageData(0,0,564,480).data;let n=0;for(let i=3;i<p.length;i+=4)if(p[i]>0)n++;return n};
      const counts={};
      for(const profile of [0,0.25,0.5,0.75,1]) {
        ctx.clearRect(0,0,564,480);m.goldenTabbyBody(ctx,profile,(x,y)=>[x+231,y+330],pal);
        counts['body'+profile]=painted();
      }
      ctx.clearRect(0,0,564,480);m.goldenTabbyHead(ctx,(x,y)=>[x+231,y+126],pal);counts.head=painted();
      ctx.clearRect(0,0,564,480);m.goldenTabbyHead(ctx,(x,y,z)=>[231+x*0.8+z*0.4,126+y*0.95-z*0.2],pal);counts.turnedHead=painted();
      const bands=m.goldenTabbyTailBands(pal);if(bands.length!==4||bands[3][2]!==pal.ringTip)throw Error('尾环/尾尖不完整');
      counts.tailBands=bands.length;
      ctx.clearRect(0,0,564,480);ctx.fillStyle=m.goldenTabbyLimbGradient(ctx,[100,100],[130,220],pal);ctx.fillRect(100,100,30,120);counts.limb=painted();
      return counts;
    })()`);
    for (const [part, pixels] of Object.entries(report.patterns)) {
      assert(pixels > (part === 'tailBands' ? 3 : 500), part + ' 未绘制');
    }

    // 从真实 bundle 取出绘制器，在离屏 Canvas 固定姿态，直接检查眨眼/转头/抬爪。
    // 截在页面初始化之前，避免再创建一个桌宠页面或监听全局输入。
    const poses = await session.app.evaluate(`(async () => {
      const source=await (await fetch('/assets/index-Bg1d_88m.js')).text();
      const boundary=source.indexOf('document.body.classList.toggle("preview",!U)');
      if(boundary<0)throw Error('找不到绘制器与页面初始化的边界');
      const core=source.slice(0,boundary).replace(/from"\\.\\/([^"\\n]+)"/g,(_,file)=>'from"'+new URL('/assets/'+file,location.href).href+'"');
      const url=URL.createObjectURL(new Blob([core+';export{qi as Renderer,vn as Pose,yn as Settings,Ce as layout};'],{type:'text/javascript'}));
      try {
        const m=await import(url),c=document.createElement('canvas'),renderer=new m.Renderer(c);
        const settings={...m.Settings,breed:'zijun',scale:1,streamBackground:'transparent'};
        const images={};
        for(const [name,change] of Object.entries({
          front:{},turned:{headYaw:0.45,headPitch:0.12},blink:{closed:1},
          typing:{keyboardReady:1,left:{x:209,y:275},right:{x:250,y:244}},
          mouse:{mouseReach:1,left:{x:96,y:342},mouse:{x:96,y:344}},
          mirrored:{}
        })) {
          const pose=new m.Pose(settings).pose;
          Object.assign(pose,change);
          renderer.draw(pose,{...settings,mirrorMode:name==='mirrored'},m.layout());
          images[name]=c.toDataURL('image/png').split(',')[1];
        }
        return images;
      } finally {URL.revokeObjectURL(url)}
    })()`);
    for (const [name, png] of Object.entries(poses)) {
      assert(png.length > 10000, name + ' 画面未渲染');
      fs.writeFileSync(path.join(output, 'pose-' + name + '.png'), Buffer.from(png, 'base64'));
    }
    assert.notEqual(poses.blink, poses.front, '眨眼没有改变画面');
    assert.notEqual(poses.typing, poses.front, '敲键姿态没有改变画面');
    report.poses = Object.keys(poses);

    // 设置页的品种名只在加载时按当前语言生成一次，因此逐个语言重启校验太重；
    // 这里先切到英文，重启后核对英文名，中文名在主会话开局已核对。
    await patch(session.app, { language: 'en' });
    await sleep(200);
    // 逐项核对实际 event bundle 的语言名称表。
    const eventSource = fs.readFileSync(path.join(process.env.CLACK_FRONTEND_DIR || path.join(path.dirname(executable), 'frontend'), 'assets/event-C4s1-Z1P.js'), 'utf8');
    for (const name of Object.values(NAMES)) assert(eventSource.includes('zijun:' + JSON.stringify(name)), '缺少翻译: ' + name);
    report.languages = Object.keys(NAMES);

    for (const breed of options.map(o => o.value)) {
      await patch(session.app, { breed, handoverAnimation: false }); await sleep(100);
      assert.equal((await session.app.evaluate('window.__TAURI_INTERNALS__.invoke("get_state")')).settings.breed, breed);
    }
    report.existingBreeds = options.map(o => o.value);

    await patch(session.app, { breed: 'zijun', mirrorMode: true, scale: 1.4 });
    await sleep(600); await capture(session.app, 'mirrored');
    await patch(session.app, { mirrorMode: false, scale: 1, privacyMode: true });
    await sleep(500); await capture(session.app, 'private');
    await patch(session.app, { privacyMode: false, streamBackground: 'green' });
    await sleep(400); await capture(session.app, 'green-screen');
    await patch(session.app, { streamBackground: 'transparent', reducedMotion: true });
    await sleep(300); await capture(session.app, 'reduced-motion');
    await patch(session.app, { reducedMotion: false });
  } finally { await stop(session); }

  await sleep(300);
  session = await launch();
  try {
    assert.equal(await session.prefs.evaluate('document.querySelector("#breed").value'), 'zijun');
    assert.equal(await session.prefs.evaluate('document.querySelector("#breed option[value=zijun]").text'), NAMES.en);
    assert.equal((await session.app.evaluate('window.__TAURI_INTERNALS__.invoke("get_state")')).settings.breed, 'zijun');
    await capture(session.app, 'after-restart');
    report.restartPersistence = true;
    assert.deepEqual(errors, [], '出现 JavaScript 错误');
    report.errors = errors;
    fs.writeFileSync(path.join(output, 'results.json'), JSON.stringify(report, null, 2));
    console.log(JSON.stringify(report, null, 2));
  } finally { await stop(session); }
})().catch(error => { console.error(error); process.exitCode = 1; });

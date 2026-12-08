/* 美短金虎斑。共用现有猫咪的几何、投影与动画，只定义毛色与花纹。
 *
 * 参照参考图：经典金虎斑（mackerel 竖纹）
 *   底毛：金棕
 *   身体：两侧竖向深色条纹 + 奶油色胸腹
 *   头部：额头三道川字纹 + 脸颊两道横纹
 *   四肢：环纹 + 浅色爪
 *   尾巴：深浅交替环纹，深色尾尖
 *   眼睛：黄绿虹膜 + 深色眼线与外眼角
 *
 * body 的 profile 与 Sn/Se 一致：0 为坐姿，1 为侧身；map 来自身体映射。
 * head 的 project 来自 Yn，已包含偏航、俯仰和侧脸混合。调用方负责 clip。
 */
export const goldenTabbyPalette = {
  fur: '#d8a160', edge: '#4a3020', iris: '#c2c04e',
  whisker: '#fffaf0', innerEar: '#e8b4a8', nose: '#e08f86',
  muzzle: { fill: '#f6ead6', stroke: '#6b4b35' },
  tabby: true, classicTabby: true,
  stripe: '#3d2617', stripeDeep: '#5a3a24',
  chest: '#f6ead6', socks: '#fbf5ea', ringTip: '#2f1d12',
};

function curve(ctx, map, points, width, color) {
  ctx.beginPath();
  ctx.moveTo(...map(...points[0]));
  for (let i = 1; i < points.length; i += 3) {
    ctx.bezierCurveTo(...map(...points[i]), ...map(...points[i + 1]), ...map(...points[i + 2]));
  }
  ctx.strokeStyle = color;
  ctx.lineWidth = width;
  ctx.stroke();
}

const mix = (a, b, amount) => a + (b - a) * amount;

// 两头收尖的纺锤形条纹：比等宽描边更接近真实虎斑的渐细纹路。
// lean 让中段横向偏移，条纹因此顺着躯干轮廓略微弯曲。
function spindle(ctx, map, x, y0, y1, halfWidth, color, lean = 0) {
  const bend = (y1 - y0) * 0.16;
  const mid = x + lean;
  ctx.beginPath();
  ctx.moveTo(...map(x, y0));
  ctx.bezierCurveTo(...map(mid - halfWidth, y0 + bend), ...map(mid - halfWidth, y1 - bend), ...map(x, y1));
  ctx.bezierCurveTo(...map(mid + halfWidth, y1 - bend), ...map(mid + halfWidth, y0 + bend), ...map(x, y0));
  ctx.closePath();
  ctx.fillStyle = color;
  ctx.fill();
}

// 侧身竖纹：横向位置与弯曲方向（局部坐标）。
const FLANK_STRIPES = [
  [-25, -3], [-12, -2], [1, 1], [14, 3], [27, 4],
];

export function goldenTabbyBody(ctx, profile, map, palette) {
  const side = Math.max(0, Math.min(1, profile));
  ctx.save();
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';

  // 奶油色胸腹，转侧身时逐渐收窄。
  const chestMap = (x, y) => map(mix(x, 63 + x * 0.3, side), mix(y, y * 0.38 - 72, side));
  ctx.beginPath();
  ctx.moveTo(...chestMap(-20, -164));
  ctx.bezierCurveTo(...chestMap(-27, -132), ...chestMap(-27, -60), ...chestMap(0, -42));
  ctx.bezierCurveTo(...chestMap(27, -60), ...chestMap(27, -132), ...chestMap(20, -164));
  ctx.closePath();
  ctx.fillStyle = palette.chest;
  ctx.globalAlpha *= 0.96;
  ctx.fill();

  ctx.globalAlpha *= 0.92;
  // 左侧竖纹，随坐姿到行走插值，映射仍负责呼吸和躯干变形。
  const flank = (x, y) => map(
    mix(-50 + x * 0.76, -39 + x * 1.35, side),
    mix(-79 + y * 1.02, -126 + y * 0.79, side));
  for (const [x, lean] of FLANK_STRIPES) {
    spindle(ctx, flank, x, -36, 36, mix(4.2, 5, side), palette.stripe, lean);
  }

  // 右侧竖纹只在坐姿可见，转侧身后淡出。
  ctx.save();
  ctx.globalAlpha *= 1 - side;
  const flankRight = (x, y) => map(50 - x * 0.76, -79 + y * 1.02);
  for (const [x, lean] of FLANK_STRIPES) {
    spindle(ctx, flankRight, x, -36, 36, 4.2, palette.stripe, lean);
  }
  ctx.restore();

  // 肩颈纹只落在胸兜两侧，保持胸口奶油色留白。
  for (const sign of [-1, 1]) {
    const shoulder = (x, y) => map(mix(sign * x, x - 62, side), mix(y, y - 15, side));
    spindle(ctx, shoulder, 44, -160, -112, 3.4, palette.stripe);
    spindle(ctx, shoulder, 60, -150, -104, 3, palette.stripeDeep);
  }
  ctx.restore();
}

export function goldenTabbyHead(ctx, project, palette) {
  const map = (x, y) => project(x, y, y < -35 ? 3 : 14);
  ctx.save();
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';

  // 额头三道川字纹：中间较直，两侧轻弯，末端收尖。
  ctx.fillStyle = palette.stripe;
  ctx.beginPath();
  ctx.moveTo(...map(-2.8, -44));
  ctx.bezierCurveTo(...map(-4, -33), ...map(-2.4, -21), ...map(0, -12));
  ctx.bezierCurveTo(...map(2.8, -21), ...map(3.8, -34), ...map(2.4, -44));
  ctx.closePath();
  ctx.fill();
  for (const sign of [-1, 1]) {
    const stripe = (x, y) => map(sign * x, y);
    ctx.beginPath();
    ctx.moveTo(...stripe(17, -43));
    ctx.bezierCurveTo(...stripe(14, -32), ...stripe(13, -22), ...stripe(13, -11));
    ctx.bezierCurveTo(...stripe(20, -19), ...stripe(22, -33), ...stripe(22, -42));
    ctx.closePath();
    ctx.fill();
  }

  // 脸颊两道横纹，从外眼角向外延伸。
  for (const sign of [-1, 1]) {
    const cheek = (x, y) => map(sign * x, y);
    curve(ctx, cheek, [[56, 0], [49, 6], [43, 8], [37, 8]], 4.8, palette.stripe);
    curve(ctx, cheek, [[57, 14], [50, 19], [44, 21], [37, 19]], 4.2, palette.stripe);
    curve(ctx, cheek, [[35, -37], [33, -31], [31, -27], [29, -24]], 4, palette.stripeDeep);
  }
  ctx.restore();
}

// bi 已设置眼睛中心、偏航缩放、侧脸变形和眨眼缩放；虹膜随后覆盖中心。
export function goldenTabbyEyeOutline(ctx, side) {
  ctx.fillStyle = '#2f1d12';
  ctx.beginPath();
  ctx.ellipse(0, 0, 18, 16.3, 0, 0, Math.PI * 2);
  ctx.fill();
  ctx.beginPath();
  ctx.moveTo(side * 13, -6);
  ctx.quadraticCurveTo(side * 19, -4, side * 23, -9);
  ctx.quadraticCurveTo(side * 21, 0, side * 16, 4);
  ctx.closePath();
  ctx.fill();
}

// 沿实际腿/手臂的轴线画环纹，末端为浅色爪；抬爪和握鼠标时保持同一花色。
export function goldenTabbyLimbGradient(ctx, start, end, palette) {
  const gradient = ctx.createLinearGradient(...start, ...end);
  for (const [at, color] of [
    [0, palette.fur], [0.16, palette.fur], [0.19, palette.stripe],
    [0.27, palette.stripe], [0.30, palette.fur], [0.42, palette.fur],
    [0.45, palette.stripeDeep], [0.53, palette.stripeDeep],
    [0.55, palette.fur], [0.68, palette.fur], [0.71, palette.stripe],
    [0.78, palette.stripe], [0.81, palette.socks], [1, palette.socks],
  ]) gradient.addColorStop(at, color);
  return gradient;
}

// Pe 共用于坐姿和行走尾巴，末段包含深色圆头尾尖。
export function goldenTabbyTailBands(palette) {
  return [[0.08, 0.2], [0.28, 0.4], [0.48, 0.6], [0.68, 0.8], [0.86, 1]]
    .map(([from, to], index) => [from, to, index === 4 ? palette.ringTip : palette.stripe]);
}

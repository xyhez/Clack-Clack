/* 美短金虎斑。共用现有猫咪的几何、投影与动画，只定义毛色与花纹。
 * body 的 profile 与 Sn/Se 一致：0 为坐姿，1 为侧身；map 来自身体映射。
 * head 的 project 来自 Yn，已包含偏航、俯仰和侧脸混合。调用方负责 clip。
 */
export const goldenTabbyPalette = {
  fur: '#cda36c', edge: '#4c3525', iris: '#a3ae62',
  whisker: '#f6ecd9', innerEar: '#d9a795', nose: '#d98f8a',
  muzzle: { fill: '#f4e6cf', stroke: '#6b4b35' },
  tabby: true, classicTabby: true,
  stripe: '#4a2f1c', stripeDeep: '#705034', stripeLight: '#aa7948',
  chest: '#f4e6cf', socks: '#d8b381', ringTip: '#3a2416',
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

// 开放的回旋纹留出金棕间隔，比一块实心斑更接近经典虎斑的靶心纹。
const SWIRL = [
  [3, -28], [-16, -33], [-25, -15], [-20, 8],
  [-17, 29], [4, 36], [15, 19],
  [29, -2], [18, -23], [3, -18],
  [-10, -14], [-10, 7], [1, 11],
  [10, 14], [14, 4], [9, -2],
];

export function goldenTabbyBody(ctx, profile, map, palette) {
  const side = Math.max(0, Math.min(1, profile));
  ctx.save();
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';

  // 胸腹为浅金棕色，不画橘猫的大块白胸兜；转侧身时逐渐收窄。
  const chestMap = (x, y) => map(mix(x, 63 + x * 0.3, side), mix(y, y * 0.38 - 72, side));
  ctx.beginPath();
  ctx.moveTo(...chestMap(-20, -164));
  ctx.bezierCurveTo(...chestMap(-27, -132), ...chestMap(-27, -60), ...chestMap(0, -42));
  ctx.bezierCurveTo(...chestMap(27, -60), ...chestMap(27, -132), ...chestMap(20, -164));
  ctx.closePath();
  ctx.fillStyle = palette.chest;
  ctx.globalAlpha *= 0.48;
  ctx.fill();
  ctx.restore();

  ctx.save();
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';
  ctx.globalAlpha *= 0.94;
  // 左侧靶心随坐姿到行走插值，映射仍负责呼吸和躯干变形。
  const flank = (x, y) => map(
    mix(-50 + x * 0.76, -39 + x * 1.35, side),
    mix(-79 + y * 1.02, -126 + y * 0.79, side));
  curve(ctx, flank, SWIRL, mix(6, 7.4, side), palette.stripe);
  ctx.save();
  ctx.globalAlpha *= 1 - side;
  curve(ctx, (x, y) => map(50 - x * 0.76, -79 + y * 1.02), SWIRL, 6, palette.stripe);
  ctx.restore();

  // 肩背的蝴蝶纹，侧身成为沿背部的三条宽弧。
  for (const sign of [-1, 1]) {
    const shoulder = (x, y) => map(mix(sign * x, x - 62, side), mix(y, y - 15, side));
    curve(ctx, shoulder, [[67, -149], [51, -161], [37, -152], [33, -136]], 6.5, palette.stripe);
    curve(ctx, shoulder, [[65, -127], [48, -141], [34, -126], [36, -112]], 5.3, palette.stripeDeep);
  }
  // 项链纹保留中央浅色间隔；转侧身后跟随胸口位置移动。
  for (const [y, width] of [[-137, 4.6], [-121, 3.8]]) {
    const neck = (x, py) => map(mix(x, 61 + x * 0.42, side), mix(py, py * 0.68 - 26, side));
    curve(ctx, neck, [[-25, y], [-11, y + 9], [11, y + 9], [25, y]], width, palette.stripe);
  }
  ctx.restore();
}

export function goldenTabbyHead(ctx, project, palette) {
  const map = (x, y) => project(x, y, y < -35 ? 3 : 14);
  ctx.save();
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';
  // 浅色下巴，五官随后由共享渲染器绘制。
  ctx.beginPath();
  ctx.moveTo(...project(-37, 31, 16));
  ctx.bezierCurveTo(...project(-20, 26, 24), ...project(20, 26, 24), ...project(37, 31, 16));
  ctx.lineTo(...project(45, 66, 5));
  ctx.lineTo(...project(-45, 66, 5));
  ctx.closePath();
  ctx.fillStyle = palette.chest;
  ctx.fill();

  // 按参考照片画三道独立的川字纹：中间较直，两侧轻弯，末端收尖。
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
  ctx.fillStyle = '#3a2416';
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

// 沿实际腿/手臂的轴线画环纹，抬爪和握鼠标时保持同一花色。
export function goldenTabbyLimbGradient(ctx, start, end, palette) {
  const gradient = ctx.createLinearGradient(...start, ...end);
  for (const [at, color] of [
    [0, palette.fur], [0.19, palette.fur], [0.21, palette.stripe],
    [0.28, palette.stripe], [0.30, palette.fur], [0.44, palette.fur],
    [0.46, palette.stripeDeep], [0.53, palette.stripeDeep],
    [0.55, palette.fur], [0.69, palette.fur], [0.71, palette.stripe],
    [0.78, palette.stripe], [0.80, palette.socks], [1, palette.socks],
  ]) gradient.addColorStop(at, color);
  return gradient;
}

// Pe 共用于坐姿和行走尾巴，末段包含深色圆头尾尖。
export function goldenTabbyTailBands(palette) {
  return [[0.06, 0.18], [0.31, 0.43], [0.56, 0.68], [0.82, 1]]
    .map(([from, to], index) => [from, to, index === 3 ? palette.ringTip : palette.stripe]);
}

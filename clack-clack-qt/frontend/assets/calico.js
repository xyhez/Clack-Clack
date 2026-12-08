/* 三花（calico）斑纹绘制。
 *
 * 内置猫渲染器把「品种差异」拆成两部分：
 *   1. `It[breed]` 调色板（毛色、描边、眼睛、口鼻、花纹开关）；
 *   2. 被剪影 `clip()` 裁切的花纹绘制函数（tabby / tuxedo / ragdoll ...）。
 *
 * 三花不属于上面任何一种：它需要「白底 + 深色块 + 橘色块」的不规则色块，
 * 而现有 flag 只能画条纹、白胸兜和重点色。因此这里只新增「色块」这一种花纹，
 * 身体、头部、尾巴、换猫步态、键鼠动作全部沿用内置渲染器。
 *
 * 绘制约定（与内置花纹函数一致）：
 *   - 调用方已经 `clip()` 到猫的剪影，本模块只负责画色块，不做裁剪；
 *   - `map(x, y)` 把「贴图局部坐标」换算到当前画布坐标，由调用方提供：
 *       身体：Fn() 返回的映射，局部原点 (231, 330) 在猫的臀部下方；
 *       头部：Yn() 里的透视投影 + 侧脸混合，局部原点在头部中心；
 *   - 颜色来自调色板 `patchDark` / `patchOrange`，缺省时使用下面的常量。
 */

const FALLBACK = {
  dark: '#221e1c',
  orange: '#dd7f38',
  soft: 0.96,
};

function color(palette, key, fallback) {
  return (palette && palette[key]) || fallback;
}

/** 用 map() 把若干段贝塞尔路径绘制成一条闭合路径。 */
function trace(ctx, map, segments) {
  ctx.beginPath();
  for (const segment of segments) {
    const points = segment.slice(1).map(([x, y]) => map(x, y));
    if (segment[0] === 'M') {
      ctx.moveTo(points[0][0], points[0][1]);
    } else if (segment[0] === 'L') {
      ctx.lineTo(points[0][0], points[0][1]);
    } else {
      ctx.bezierCurveTo(
        points[0][0], points[0][1],
        points[1][0], points[1][1],
        points[2][0], points[2][1]);
    }
  }
  ctx.closePath();
}

/** 色块：实色填充 + 同色描边，边缘比纯填充柔和一点。 */
function patch(ctx, map, segments, fill) {
  trace(ctx, map, segments);
  ctx.fillStyle = fill;
  ctx.fill();
  ctx.strokeStyle = fill;
  ctx.lineWidth = 2;
  ctx.stroke();
}

/* 身体色块（局部坐标以 231, 330 为原点，y 向上为负）。
 * 三花是「白底 + 色块」：后背上缘一块深色鞍纹、右后胯一块橘色、左后腿一小块深色，
 * 胸口与腹部留白——这是三花猫最常见也最好认的分布。 */
const BODY_SADDLE = [
  ['M', [86, -150]],
  ['C', [82, -176], [46, -188], [18, -178]],
  ['C', [-8, -169], [-24, -152], [-28, -128]],
  ['C', [-10, -132], [10, -128], [26, -118]],
  ['C', [46, -108], [70, -106], [84, -118]],
  ['C', [90, -130], [90, -142], [86, -150]],
];

const BODY_HIP = [
  ['M', [34, -104]],
  ['C', [50, -112], [66, -106], [70, -88]],
  ['C', [74, -68], [70, -48], [58, -38]],
  ['C', [44, -32], [32, -42], [30, -58]],
  ['C', [28, -76], [30, -92], [34, -104]],
];

const BODY_HAUNCH = [
  ['M', [-78, -72]],
  ['C', [-64, -80], [-50, -74], [-48, -58]],
  ['C', [-48, -42], [-58, -32], [-70, -36]],
  ['C', [-80, -42], [-82, -60], [-78, -72]],
];

/** 躯干 + 后腿的色块。`map` 由调用方给出（坐姿）。 */
export function calicoBody(ctx, map, palette) {
  const dark = color(palette, 'patchDeep', FALLBACK.dark);
  const orange = color(palette, 'patchOrange', FALLBACK.orange);
  ctx.save();
  ctx.globalAlpha *= FALLBACK.soft;
  patch(ctx, map, BODY_SADDLE, dark);
  patch(ctx, map, BODY_HIP, orange);
  patch(ctx, map, BODY_HAUNCH, dark);
  ctx.restore();
}

/* 换猫步态是侧身剪影，坐标原点在脚底（y 向上为负），与坐姿的 (231, 330)
 * 原点不同，因此单独给一套色块，保证行走时可见的一侧仍有花色。 */
const WALK_SHOULDER = [
  ['M', [56, -182]],
  ['C', [40, -196], [10, -196], [-4, -182]],
  ['C', [-14, -168], [-12, -142], [-4, -122]],
  ['C', [12, -130], [32, -132], [46, -122]],
  ['C', [58, -134], [60, -160], [56, -182]],
];

const WALK_HAUNCH = [
  ['M', [-24, -140]],
  ['C', [-40, -150], [-58, -142], [-62, -122]],
  ['C', [-64, -100], [-58, -78], [-45, -70]],
  ['C', [-32, -66], [-22, -78], [-20, -94]],
  ['C', [-18, -112], [-20, -128], [-24, -140]],
];

/** 行走剪影的色块：直接画在当前局部坐标里。 */
export function calicoWalkBody(ctx, palette) {
  const dark = color(palette, 'patchDeep', FALLBACK.dark);
  const orange = color(palette, 'patchOrange', FALLBACK.orange);
  const map = (x, y) => [x, y];
  ctx.save();
  ctx.globalAlpha *= FALLBACK.soft;
  patch(ctx, map, WALK_SHOULDER, dark);
  patch(ctx, map, WALK_HAUNCH, orange);
  ctx.restore();
}

/* 头部色块（局部坐标以头部中心为原点，y 向上为负）。
 * 右耳到右眼一大块深色、左耳一块橘色，中庭与口鼻留白——三花标志性的「阴阳脸」。 */
const FACE_DARK = [
  ['M', [-12, -110]],
  ['C', [18, -118], [46, -108], [60, -86]],
  ['C', [72, -62], [74, -30], [62, -8]],
  ['C', [50, 10], [30, 18], [16, 4]],
  ['C', [0, -8], [-4, -40], [-8, -72]],
  ['C', [-10, -88], [-11, -102], [-12, -110]],
];

const EAR_ORANGE = [
  ['M', [-100, -104]],
  ['C', [-76, -120], [-44, -114], [-32, -94]],
  ['C', [-22, -74], [-26, -46], [-42, -30]],
  ['C', [-60, -18], [-82, -28], [-92, -50]],
  ['C', [-100, -70], [-102, -92], [-100, -104]],
];

const CHEEK_ORANGE = [
  ['M', [-74, -30]],
  ['C', [-62, -36], [-50, -32], [-46, -20]],
  ['C', [-48, -8], [-60, -2], [-70, -8]],
  ['C', [-78, -14], [-79, -24], [-74, -30]],
];

/**
 * 头部色块。`project`/`blend` 与 Yn() 内部一致：
 *   project(x, y, z) 做偏航/俯仰投影，blend(C, x, y) 按侧脸程度混合。
 */
export function calicoHead(ctx, project, blend, palette) {
  const dark = color(palette, 'patchDeep', FALLBACK.dark);
  const orange = color(palette, 'patchOrange', FALLBACK.orange);
  const map = (x, y) => blend(project(x, y, 12), x, y * 0.91 + 7);
  ctx.save();
  ctx.globalAlpha *= FALLBACK.soft;
  patch(ctx, map, FACE_DARK, dark);
  patch(ctx, map, EAR_ORANGE, orange);
  patch(ctx, map, CHEEK_ORANGE, orange);
  ctx.restore();
}

/** 尾巴环纹：白尾根 + 橘/深交替的环 + 深色尾尖。 */
export function calicoTail(ctx, p0, p1, p2, p3, width, palette) {
  const dark = color(palette, 'patchDeep', FALLBACK.dark);
  const orange = color(palette, 'patchOrange', FALLBACK.orange);
  const bands = [
    [0.10, 0.24, orange],
    [0.26, 0.38, dark],
    [0.40, 0.56, orange],
    [0.58, 0.68, dark],
    [0.70, 0.86, orange],
    [0.88, 1.00, dark],
  ];
  const at = t => {
    const u = 1 - t;
    return [
      u * u * u * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t * t * t * p3[0],
      u * u * u * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t * t * t * p3[1],
    ];
  };
  ctx.save();
  ctx.lineCap = 'butt';
  ctx.lineWidth = width;
  for (const [from, to, fill] of bands) {
    ctx.beginPath();
    ctx.moveTo(...at(from));
    for (let step = 1; step <= 8; step++) {
      ctx.lineTo(...at(from + (to - from) * step / 8));
    }
    ctx.strokeStyle = fill;
    ctx.stroke();
  }
  ctx.fillStyle = bands[bands.length - 1][2];
  ctx.beginPath();
  ctx.arc(p3[0], p3[1], width / 2, 0, Math.PI * 2);
  ctx.fill();
  ctx.restore();
}

export function drawChestLines(ctx, map, palette) {
  const color = palette.stripe || '#4a2f1c';
  ctx.save();
  ctx.strokeStyle = color;
  ctx.lineWidth = 3.2;
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';
  for (const [y, curve] of [[-134, 4], [-118, 5]]) {
    const a = map(-24, y);
    const b = map(0, y + curve);
    const c = map(24, y);
    ctx.beginPath();
    ctx.moveTo(a[0], a[1]);
    ctx.quadraticCurveTo(b[0], b[1], c[0], c[1]);
    ctx.stroke();
  }
  ctx.restore();
}

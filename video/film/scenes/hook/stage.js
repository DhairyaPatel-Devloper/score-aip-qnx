/* Shared by the hook and the close: shows the path-traced 3D frames on a canvas, exactly one per film frame,
   and gives the overlays the screen positions exported from Blender (window.TRACK). */
(() => {
  const cache = new Map()
  const load = (src) => { if (!cache.has(src)) { const im = new Image(); im.src = src; cache.set(src, im.decode().then(() => im)); if (cache.size > 12) cache.delete(cache.keys().next().value) } return cache.get(src) }
  const pad = (n) => String(n).padStart(4, '0')
  window.Stage3D = {
    frame: (shot, i) => load(`../hook/frames/${shot}/${pad(i)}.jpg`),
    draw: async (canvas, shot, i) => { const im = await load(`../hook/frames/${shot}/${pad(i)}.jpg`); canvas.getContext('2d').drawImage(im, 0, 0, 1920, 1080) },
    px: (p) => [p[0] * 1920, p[1] * 1080],
  }
})()

/* Twinlane's background for the flat scenes: the film's own night street (the path-traced set), far out of
   focus and dim, drifting slowly closer, so every scene sits in the same world as the opening and the close.
   Every frame is a pure function of t. Use:
     const bg = TwinBG.mount(rootElement, { tone })   // once (tone 1 = default brightness)
     bg(t)                                            // every frame, with the scene time
   The plate is brand/bg_plate.jpg, made by b3d/make_plates.py from the 3D street. */
(() => {
  const here = (document.currentScript && document.currentScript.src) || ''
  const src = here ? here.replace(/bg\.js(\?.*)?$/, 'bg_plate.jpg') : '../../brand/bg_plate.jpg'
  window.TwinBG = {
    mount(root, opts = {}) {
      const tone = opts.tone || 1
      const host = document.createElement('div')
      host.style.cssText = 'position:absolute;inset:0;overflow:hidden;pointer-events:none;z-index:0;background:#05080B'
      root.insertBefore(host, root.firstChild)
      const img = document.createElement('img'); img.src = src
      img.style.cssText = `position:absolute;left:0;top:0;width:1920px;height:1080px;transform-origin:56% 50%;opacity:${(0.62 * tone).toFixed(3)}`
      host.appendChild(img)
      // keep the middle calm for the content, the corners deeper
      const veil = document.createElement('div')
      veil.style.cssText = 'position:absolute;inset:0;background:radial-gradient(110% 85% at 50% 45%, rgba(5,8,11,0.35) 0%, rgba(5,8,11,0.7) 70%, rgba(5,8,11,0.88) 100%)'
      host.appendChild(veil)
      return (t) => {
        const k = t / 30
        img.style.transform = `translate(${(-14 * Math.sin(k * 1.3)).toFixed(2)}px, ${(6 * Math.sin(k * 0.9)).toFixed(2)}px) scale(${(1.06 + 0.05 * (0.5 - 0.5 * Math.cos(k * Math.PI))).toFixed(4)})`
      }
    },
  }
})()

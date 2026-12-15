/* Twinlane's moving background for the flat scenes: a slow cool haze, faint lane lines drifting the way the
   film moves, and specks that breathe. Every frame is a pure function of t. Use:
     const bg = TwinBG.mount(rootElement)   // once
     bg(t)                                  // every frame, with the scene time */
(() => {
  const NS = 'http://www.w3.org/2000/svg'
  const hash = (n) => { const x = Math.sin(n * 127.1 + 311.7) * 43758.5453; return x - Math.floor(x) }
  window.TwinBG = {
    mount(root, opts = {}) {
      const tone = opts.tone || 1
      const host = document.createElement('div')
      host.style.cssText = 'position:absolute;inset:0;overflow:hidden;pointer-events:none;z-index:0'
      root.insertBefore(host, root.firstChild)
      const haze = document.createElement('div'); haze.style.cssText = 'position:absolute;inset:-10%'; host.appendChild(haze)
      const svg = document.createElementNS(NS, 'svg'); svg.setAttribute('width', 1920); svg.setAttribute('height', 1080)
      svg.style.cssText = 'position:absolute;left:0;top:0'; host.appendChild(svg)
      const lanes = []
      for (let i = 0; i < 7; i++) {
        const l = document.createElementNS(NS, 'path')
        l.setAttribute('stroke', i % 3 === 0 ? '#FFD400' : '#F3F5F6'); l.setAttribute('stroke-width', i % 3 === 0 ? 3 : 2)
        l.setAttribute('fill', 'none'); l.setAttribute('stroke-dasharray', i % 2 ? '60 90' : '200 140'); svg.appendChild(l); lanes.push(l)
      }
      const specks = []
      for (let i = 0; i < 70; i++) {
        const c = document.createElementNS(NS, 'circle')
        c.setAttribute('cx', (hash(i) * 1920).toFixed(1)); c.setAttribute('cy', (hash(i + 99) * 1080).toFixed(1)); c.setAttribute('r', (0.8 + hash(i + 7) * 1.6).toFixed(2))
        c.setAttribute('fill', hash(i + 3) > 0.85 ? '#FFD400' : '#C7CED5'); svg.appendChild(c); specks.push({ c, ph: hash(i + 11) * 6.28, sp: 0.4 + hash(i + 5) * 0.9 })
      }
      return (t) => {
        const ax = 30 + 12 * Math.sin(t * 0.21), ay = 34 + 10 * Math.cos(t * 0.17), bx = 72 + 10 * Math.cos(t * 0.15), by = 70 + 8 * Math.sin(t * 0.19)
        haze.style.background = `radial-gradient(ellipse 900px 620px at ${ax}% ${ay}%, rgba(18,35,47,${(0.85 * tone).toFixed(2)}), transparent 70%),` +
          `radial-gradient(ellipse 760px 520px at ${bx}% ${by}%, rgba(42,36,8,${(0.55 * tone).toFixed(2)}), transparent 70%),` +
          `radial-gradient(ellipse 1200px 800px at 50% 120%, rgba(16,22,28,0.9), transparent 70%)`
        lanes.forEach((l, i) => {
          const x0 = -600 + i * 420 + ((t * 38) % 420), slope = 0.55
          l.setAttribute('d', `M${x0.toFixed(1)} 1180 L${(x0 + 1180 * slope).toFixed(1)} -100`)
          l.setAttribute('stroke-dashoffset', (-t * 60 * (1 + (i % 3) * 0.3)).toFixed(1))
          l.setAttribute('opacity', ((i % 3 === 0 ? 0.07 : 0.045) * tone).toFixed(3))
        })
        specks.forEach(({ c, ph, sp }) => c.setAttribute('opacity', (0.08 + 0.22 * (0.5 + 0.5 * Math.sin(t * sp + ph))).toFixed(3)))
      }
    },
  }
})()

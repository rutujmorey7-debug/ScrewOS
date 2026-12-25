(async () => {
  const pad = n => String(n).padStart(2, '0');
  const tick = () => { const d = new Date(); $('#clock').textContent = pad(d.getHours()) + ':' + pad(d.getMinutes());
    $('#date').textContent = d.toLocaleDateString(undefined, {weekday: 'long', day: 'numeric', month: 'long', year: 'numeric'}); };
  tick(); setInterval(tick, 10000);
  let cfg = {}; try { cfg = await api('config'); } catch {}
  $('#q').placeholder = 'Search with ' + ({duckduckgo: 'DuckDuckGo', google: 'Google', bing: 'Bing', custom: 'your search engine'}[cfg.engine] || 'DuckDuckGo') + ' or enter address';
  if (cfg.wallpaper) { document.body.style.backgroundImage = `url(/api/wallpaper?name=${encodeURIComponent(cfg.wallpaper)})`; document.body.classList.add('wall'); }
  $('#f').addEventListener('submit', async e => {
    e.preventDefault(); const t = $('#q').value.trim(); if (!t) return;
    try { location.href = (await api('resolve', {q: {text: t}})).url; } catch (x) { toast(x.message); }
  });
  const tiles = (el, items) => { el.innerHTML = items.map(i => `<a class="tile fade" href="${esc(i.url)}">${fav(i.url)}<span>${esc(i.title || host(i.url))}</span></a>`).join(''); };
  try { const b = (await api('bookmarks')).items.slice(0, 12); if (b.length) { $('#bmSec').hidden = false; tiles($('#bm'), b); } } catch {}
  try { const t = (await api('top', {q: {limit: 12}})).items; if (t.length) { $('#topSec').hidden = false; tiles($('#top'), t); } } catch {}
})();

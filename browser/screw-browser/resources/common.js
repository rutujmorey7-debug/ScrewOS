'use strict';
const $ = (s, r = document) => r.querySelector(s);
const esc = s => String(s ?? '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const host = u => { try { return new URL(u).hostname; } catch { return ''; } };
const fav = u => `<img class="fav" alt="" src="/api/favicon?host=${encodeURIComponent(host(u))}">`;
// Chromium does not allow fetch() on custom schemes without extra flags; XMLHttpRequest works and is same-origin here.
function api(path, {method = 'GET', q = {}} = {}) {
  return new Promise((resolve, reject) => {
    const qs = new URLSearchParams(q).toString();
    const r = new XMLHttpRequest();
    r.open(method, '/api/' + path + (qs ? '?' + qs : ''));
    r.onload = () => {
      let body = {};
      try { body = JSON.parse(r.responseText); } catch {}
      if (r.status >= 400 || body.error) reject(new Error(body.error || 'HTTP ' + r.status)); else resolve(body);
    };
    r.onerror = () => reject(new Error('request failed'));
    r.send();
  });
}
function toast(msg) { const t = document.createElement('div'); t.className = 'toast'; t.textContent = msg; document.body.append(t); setTimeout(() => { t.style.opacity = 0; setTimeout(() => t.remove(), 350); }, 2600); }
const PAGES = [['home','Home'],['news','News'],['history','History'],['bookmarks','Bookmarks'],['downloads','Downloads'],['settings','Settings'],['about','About']];
function chrome(active) {
  const h = document.createElement('header'); h.className = 'top';
  h.innerHTML = `<a class="brand" href="kry://home"><img src="/_/logo.svg" alt="">SCREW Browser</a><nav>` +
    PAGES.map(([k, n]) => `<a href="kry://${k}" class="${k === active ? 'on' : ''}">${n}</a>`).join('') + '</nav>';
  document.body.prepend(h);
}
(async () => { try { const c = await api('config'); document.body.classList.toggle('nomotion', !!c.reduceMotion); window.CFG = c; } catch {} })();
// No inline event handlers (CSP): broken images are handled here.
document.addEventListener('error', e => {
  const t = e.target;
  if (t && t.tagName === 'IMG') { if (t.classList.contains('im')) t.remove(); else t.style.visibility = 'hidden'; }
}, true);

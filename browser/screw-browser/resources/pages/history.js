chrome('history');
const dayKey = ts => { const d = new Date(ts * 1000); return d.getFullYear() + '-' + d.getMonth() + '-' + d.getDate(); };
const dayName = ts => { const d = new Date(ts * 1000), n = new Date(); const diff = Math.round((new Date(n.getFullYear(), n.getMonth(), n.getDate()) - new Date(d.getFullYear(), d.getMonth(), d.getDate())) / 864e5);
  return diff === 0 ? 'Today' : diff === 1 ? 'Yesterday' : d.toLocaleDateString(undefined, {weekday: 'long', day: 'numeric', month: 'long', year: 'numeric'}); };
let seq = 0;
async function load() {
  const my = ++seq;
  const {items} = await api('history', {q: {q: $('#q').value, limit: 1000}});
  if (my !== seq) return;  // a newer search is already running
  if (!items.length) { $('#list').innerHTML = `<div class="empty">${$('#q').value ? 'No matching pages.' : 'No history yet.'}</div>`; return; }
  let html = '', cur = '';
  for (const i of items) {
    const k = dayKey(i.ts);
    if (k !== cur) { if (cur) html += '</div>'; cur = k; html += `<h3>${esc(dayName(i.ts))}</h3><div class="card grp">`; }
    const t = new Date(i.ts * 1000).toLocaleTimeString(undefined, {hour: '2-digit', minute: '2-digit'});
    html += `<div class="it" data-id="${i.id}">${fav(i.url)}<div class="t"><a href="${esc(i.url)}">${esc(i.title || i.url)}</a><small>${esc(i.url)}</small></div><time>${t}</time><button class="link" data-del="${i.id}" title="Remove from history">✕</button></div>`;
  }
  $('#list').innerHTML = html + '</div>';
}
$('#list').addEventListener('click', async e => { const id = e.target.dataset?.del; if (!id) return; await api('history/delete', {method: 'POST', q: {id}}); load(); });
let timer; $('#q').addEventListener('input', () => { clearTimeout(timer); timer = setTimeout(load, 180); });
$('#clear').addEventListener('click', async () => { if (!confirm('Delete all browsing history?')) return; await api('history/clear', {method: 'POST'}); toast('History cleared'); load(); });
load();

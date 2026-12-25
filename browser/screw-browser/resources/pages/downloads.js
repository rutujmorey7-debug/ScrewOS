chrome('downloads');
const sz = n => n >= 1073741824 ? (n / 1073741824).toFixed(2) + ' GB' : n >= 1048576 ? (n / 1048576).toFixed(1) + ' MB' : n >= 1024 ? Math.round(n / 1024) + ' KB' : n + ' B';
async function load() {
  const {items} = await api('downloads');
  $('#list').innerHTML = items.length ? items.map(d => {
    const pct = d.total > 0 ? Math.round(d.received * 100 / d.total) : 0;
    const acts = d.state === 'active' ? `<button data-a="cancel" data-id="${d.id}">Cancel</button>` :
      (d.state === 'completed' ? `<button data-a="open" data-id="${d.id}">Open</button><button data-a="folder" data-id="${d.id}">Show in folder</button>` : '') + `<button data-a="remove" data-id="${d.id}">Remove from list</button>`;
    return `<div class="card dl fade"><div class="n">${esc(d.name)}</div><small>${esc(d.url)}</small>
      ${d.state === 'active' ? `<progress max="100" value="${pct}"></progress><small>${sz(d.received)}${d.total > 0 ? ' of ' + sz(d.total) : ''}</small>` : `<small class="st-${d.state}">${d.state === 'completed' ? sz(d.total || d.received) : esc(d.state)}</small>`}
      <div class="acts">${acts}</div></div>`; }).join('') : '<div class="empty">No downloads yet.</div>';
}
$('#list').addEventListener('click', async e => { const a = e.target.dataset?.a; if (!a) return;
  try { await api('downloads/' + a, {method: 'POST', q: {id: e.target.dataset.id}}); } catch (x) { toast(x.message); } load(); });
$('#clear').addEventListener('click', async () => { await api('downloads/clear', {method: 'POST'}); load(); });
load(); setInterval(load, 1000);

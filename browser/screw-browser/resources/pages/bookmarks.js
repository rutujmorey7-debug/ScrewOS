chrome('bookmarks');
async function load() {
  const {items} = await api('bookmarks');
  $('#list').style.display = items.length ? '' : 'none';
  if (!items.length) { $('#list').insertAdjacentHTML('afterend', '<div class="empty" id="e">No bookmarks yet.</div>'); return; }
  $('#e')?.remove();
  $('#list').innerHTML = items.map(i => `<div class="it">${fav(i.url)}<div class="t"><a href="${esc(i.url)}">${esc(i.title || i.url)}</a><small>${esc(i.url)}</small></div><button class="link" data-del="${i.id}" title="Remove bookmark">✕</button></div>`).join('');
}
$('#list').addEventListener('click', async e => { const id = e.target.dataset?.del; if (!id) return; await api('bookmarks/delete', {method: 'POST', q: {id}}); load(); });
load();

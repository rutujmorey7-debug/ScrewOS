chrome('news');
const CATS = ['All', 'Technology', 'Science', 'Business', 'World', 'Gaming'];
let cat = 'All', data = {items: [], errors: []};
const ago = iso => { if (!iso) return ''; const s = (Date.now() - Date.parse(iso)) / 1000; if (s < 90) return 'just now'; if (s < 5400) return Math.round(s / 60) + ' min ago'; if (s < 129600) return Math.round(s / 3600) + ' h ago';
  return new Date(iso).toLocaleDateString(undefined, {day: 'numeric', month: 'short', year: 'numeric'}); };
function render() {
  $('#cats').innerHTML = CATS.map(c => `<span class="chip ${c === cat ? 'on' : ''}" data-c="${c}">${c}</span>`).join('');
  const q = $('#q').value.trim().toLowerCase();
  const items = data.items.filter(i => (cat === 'All' || i.category === cat) && (!q || (i.title + ' ' + i.description + ' ' + i.source).toLowerCase().includes(q)));
  $('#errs').innerHTML = data.errors.length ? `<div class="warn">${data.errors.length} feed${data.errors.length > 1 ? 's' : ''} could not be loaded: ${esc(data.errors.join(' · '))}</div>` : '';
  $('#grid').innerHTML = items.length ? items.map(i => `<a class="card nc fade" href="${esc(i.link)}" rel="noreferrer">${i.image ? `<img class="im" loading="lazy" referrerpolicy="no-referrer" alt="" src="${esc(i.image)}">` : ''}
    <div class="bd"><h3>${esc(i.title)}</h3><p>${esc(i.description)}</p><div class="meta">${esc(i.source)} · ${esc(i.category)}${i.published ? ' · ' + esc(ago(i.published)) : ''}</div></div></a>`).join('')
    : `<div class="empty" style="grid-column:1/-1">${data.items.length ? 'No articles match.' : 'No news available. Check your connection or the feeds in Settings.'}</div>`;
}
async function load(force) {
  $('#grid').innerHTML = '<div class="skel"></div><div class="skel"></div><div class="skel"></div>';
  try { data = await api('news', {q: force ? {refresh: 1} : {}}); } catch (e) { data = {items: [], errors: [e.message]}; }
  $('#sub').textContent = data.fetched ? 'Updated ' + new Date(data.fetched).toLocaleTimeString(undefined, {hour: '2-digit', minute: '2-digit'}) + ' · headlines from your configured feeds' : $('#sub').textContent;
  render();
}
$('#cats').addEventListener('click', e => { if (e.target.dataset.c) { cat = e.target.dataset.c; render(); } });
$('#q').addEventListener('input', render);
$('#refresh').addEventListener('click', () => load(true));
load(false);

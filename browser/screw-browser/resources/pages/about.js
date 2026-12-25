chrome('about');
(async () => { const a = await api('about'); $('#ver').textContent = 'Version ' + a.version;
  $('#tbl').innerHTML = [['Qt', a.qt], ['Chromium (Qt WebEngine)', a.chromium], ['Profile', a.private ? 'Private window (nothing is saved)' : 'Normal'], ['Search engine', a.engine], ['Data folder', a.dataDir]].map(([k, v]) => `<tr><td>${esc(k)}</td><td>${esc(v)}</td></tr>`).join(''); })();

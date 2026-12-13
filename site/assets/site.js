// Rinkmastered site: shared header and footer, before/after sliders, scroll reveal.
(function () {
  'use strict';

  var PAGES = [
    ['index.html', 'Home'],
    ['visuals.html', 'Visuals'],
    ['gameplay.html', 'Gameplay'],
    ['improvements.html', 'Improvements'],
    ['mods.html', 'Mods'],
    ['install.html', 'Install'],
    ['releases.html', 'Releases']
  ];
  // The game's own logo (media/, not in git); the words NHL Hitz when it is missing
  // The site's mark: lockup V2 (the logo with the edition tab beside NHL), rendered once per theme to media/ (not in
  // git; tune-lockup.html is the tool that made them); the words when the image is missing
  var THEME = document.documentElement.getAttribute('data-theme') || 'ignition';
  var LOGO = '<img class="mark-img" src="media/lockup_v2_' + THEME + '.webp" alt="NHL Hitz 2003 Rinkmastered"' +
    ' onerror="this.outerHTML=\'<span>Rink<b>mastered</b></span>\'">';
  var here = location.pathname.split('/').pop() || 'index.html';

  function header() {
    var el = document.querySelector('header.top');
    if (!el) return;
    var links = PAGES.slice(1).map(function (p) {
      return '<a href="' + p[0] + '"' + (p[0] === here ? ' aria-current="page"' : '') + '>' + p[1] + '</a>';
    }).join('');
    el.innerHTML = '<div class="wrap">' +
      '<a class="mark" href="index.html">' + LOGO + '</a>' +
      '<button class="menu-btn" aria-label="Menu">≡</button>' +
      '<nav>' + links + '</nav></div>';
    el.querySelector('.menu-btn').onclick = function () { el.querySelector('nav').classList.toggle('open'); };
  }

  function footer() {
    var el = document.querySelector('footer');
    if (!el) return;
    el.innerHTML = '<div class="wrap">' +
      '<div><div class="mark">' + LOGO + '</div>' +
      '<p>A fan-made recompilation and modernization of NHL Hitz 2003.<br>' +
      'Unofficial. Not affiliated with or endorsed by the NHL, the NHLPA, Midway or Warner Bros.<br>' +
      'You need your own copy of the original game.</p></div>' +
      '<div>' + PAGES.map(function (p) { return '<a href="' + p[0] + '">' + p[1] + '</a>'; }).join(' &nbsp;·&nbsp; ') +
      '<div class="theme-switch">Theme: <button data-t="ignition">Ignition</button><button data-t="frost">Frost</button><button data-t="grit">Grit</button></div></div>' +
      '</div>';
    var cur = document.documentElement.getAttribute('data-theme');
    el.querySelectorAll('.theme-switch button').forEach(function (b) {
      b.setAttribute('aria-pressed', b.dataset.t === cur);
      b.onclick = function () { localStorage.setItem('rm-theme', b.dataset.t); location.search = '?theme=' + b.dataset.t; };
    });
  }

  // <div class="compare" data-shots="title,rink"> ... a range input moves the split.
  function sliders() {
    document.querySelectorAll('.compare').forEach(function (box) {
      var input = box.querySelector('input');
      function set(v) { box.style.setProperty('--pos', v + '%'); }
      input.addEventListener('input', function () { set(input.value); });
      set(input.value);
      var scope = box.closest('.diff-body') || box.parentElement;   // the home page keeps its thumbnails beside the slider
      var tabs = scope.querySelector('.compare-tabs');
      if (!tabs) return;
      tabs.addEventListener('click', function (e) {
        var b = e.target.closest('button');
        if (!b) return;
        tabs.querySelectorAll('button').forEach(function (x) { x.setAttribute('aria-pressed', x === b); });
        box.querySelector('.before').src = 'media/' + b.dataset.shot + '_before.png';
        box.querySelector('.after').src = 'media/' + b.dataset.shot + '_after.jpg';
        var cap = scope.querySelector('.compare-cap');
        if (cap && b.dataset.cap) cap.textContent = b.dataset.cap;
      });
    });
  }

  function reveal() {
    var items = document.querySelectorAll('.reveal');
    if (!('IntersectionObserver' in window)) { items.forEach(function (i) { i.classList.add('in'); }); return; }
    var io = new IntersectionObserver(function (es) {
      es.forEach(function (e) { if (e.isIntersecting) { e.target.classList.add('in'); io.unobserve(e.target); } });
    }, { threshold: 0.12 });
    items.forEach(function (i) { io.observe(i); });
  }

  // A missing picture (site/media is not in git) shows a labelled placeholder; a .shot names the capture to take.
  function placeholders() {
    document.querySelectorAll('.shot img').forEach(function (img) {
      function slot() {
        var d = document.createElement('div');
        d.className = 'shot-todo';
        d.innerHTML = '<div><b>Screenshot to come</b>' + (img.dataset.todo || img.alt) + '</div>';
        img.replaceWith(d);
      }
      if (img.complete && !img.naturalWidth) slot(); else img.addEventListener('error', slot);
    });
    document.querySelectorAll('.compare img').forEach(function (img) {
      img.addEventListener('error', function () { img.style.visibility = 'hidden'; img.parentElement.classList.add('no-media'); });
    });
  }

  // Ignition: embers rising over the reel (a canvas; nothing when motion is reduced)
  function embers() {
    var c = document.querySelector('.embers');
    if (!c || document.documentElement.getAttribute('data-theme') !== 'ignition') return;
    if (window.matchMedia && matchMedia('(prefers-reduced-motion: reduce)').matches) return;
    var x = c.getContext('2d'), w, h, ps = [], dpr = Math.min(2, window.devicePixelRatio || 1);
    function size() { w = c.clientWidth; h = c.clientHeight; c.width = w * dpr; c.height = h * dpr; x.setTransform(dpr, 0, 0, dpr, 0, 0); }
    function spawn(y) {
      return { x: Math.random() * w * 0.75, y: y === undefined ? h + 10 : y, r: 0.6 + Math.random() * 2.2,
               vy: 0.4 + Math.random() * 1.3, vx: -0.2 + Math.random() * 0.6, life: 0, max: 220 + Math.random() * 260, ph: Math.random() * 6.28 };
    }
    size(); addEventListener('resize', size);
    for (var i = 0; i < 70; i++) ps.push(spawn(Math.random() * h));
    (function tick() {
      x.clearRect(0, 0, w, h);
      x.globalCompositeOperation = 'lighter';
      ps.forEach(function (p, i) {
        p.life++; p.y -= p.vy; p.x += p.vx + Math.sin((p.life + p.ph * 40) / 30) * 0.35;
        var a = Math.max(0, 1 - p.life / p.max) * (0.5 + 0.5 * Math.sin(p.life / 6 + p.ph));
        var g = x.createRadialGradient(p.x, p.y, 0, p.x, p.y, p.r * 4);
        g.addColorStop(0, 'rgba(255,214,140,' + a + ')'); g.addColorStop(0.35, 'rgba(255,110,30,' + a * 0.6 + ')'); g.addColorStop(1, 'rgba(255,60,0,0)');
        x.fillStyle = g; x.beginPath(); x.arc(p.x, p.y, p.r * 4, 0, 6.283); x.fill();
        if (p.life > p.max || p.y < -20) ps[i] = spawn();
      });
      requestAnimationFrame(tick);
    })();
  }

  // Improvements ledger: filter by area and by words
  function ledger() {
    var box = document.querySelector('.ledger');
    if (!box) return;
    var tools = document.querySelector('.ledger-tools'), area = 'all', q = '';
    function apply() {
      box.querySelectorAll('section').forEach(function (s) {
        var shown = 0;
        s.querySelectorAll('li').forEach(function (li) {
          var ok = (area === 'all' || s.dataset.area === area) && (!q || li.textContent.toLowerCase().indexOf(q) >= 0);
          li.hidden = !ok; if (ok) shown++;
        });
        s.hidden = !shown;
      });
    }
    tools.addEventListener('click', function (e) {
      var b = e.target.closest('button'); if (!b) return;
      area = b.dataset.area;
      tools.querySelectorAll('button').forEach(function (x) { x.setAttribute('aria-pressed', x === b); });
      apply();
    });
    tools.querySelector('input').addEventListener('input', function (e) { q = e.target.value.trim().toLowerCase(); apply(); });
  }

  // Carry the theme in every link between pages: opened from files, some browsers give each page its
  // own storage, so the remembered pick alone is lost on the next page (only while themes are compared).
  function keepTheme() {
    var t = document.documentElement.getAttribute('data-theme');
    document.querySelectorAll('a[href]').forEach(function (a) {
      var h = a.getAttribute('href'), m = h.match(/^([\w-]+\.html)(#.*)?$/);
      if (m) a.setAttribute('href', m[1] + '?theme=' + t + (m[2] || ''));
    });
  }

  // The reel: a video, paused while scrolled out of view. It plays even with reduced motion (Windows'
  // animation effects off): it is the page's content, as the old animated picture was; only decoration stops.
  function reel() {
    var v = document.querySelector('video.reel-media');
    if (!v) return;
    if (!('IntersectionObserver' in window)) return;
    new IntersectionObserver(function (es) {
      es.forEach(function (e) { if (e.isIntersecting) { var p = v.play(); if (p && p.catch) p.catch(function () {}); } else v.pause(); });
    }, { threshold: 0.05 }).observe(v);
  }

  // Scrolled down: the header sticks (solid); on the home page its logo shows once the reel's logo is out of view
  function stickyHeader() {
    var top = document.querySelector('header.top');
    if (!top) return;
    var lock = document.querySelector('.reel .lockup-img'), stuck = null, away = null;
    function check() {
      var s = window.scrollY > 140;
      if (s !== stuck) { stuck = s; top.classList.toggle('stuck', s); }
      var a = !lock || lock.getBoundingClientRect().bottom < 64;      // the reel's logo has gone under the header
      if (a !== away) { away = a; document.body.classList.toggle('logo-away', a); }
    }
    addEventListener('scroll', check, { passive: true });
    addEventListener('resize', check);
    check();
  }

  // Home lockup: the gap in RINK | MASTERED sits under the logo's puck (its centre at 48.75% of the logo); the
  // front copy of the word (over the puck) follows the plate
  // The hero's lockup: V1 as a picture for the theme (?lockup=nhl shows V2 there, to compare)
  function lockupImages() {
    document.querySelectorAll('img[data-lockup]').forEach(function (img) {
      var v = /[?&]lockup=nhl\b/.test(location.search) ? 'v2' : img.dataset.lockup;
      img.classList.toggle('is-v2', v === 'v2');
      img.src = 'media/lockup_' + v + '_' + THEME + '.webp';
    });
  }

  // The live lockup (tune-lockup.html): places the tab of every .lockup on the page
  function lockupTab() {
    document.querySelectorAll('.lockup').forEach(setup);
  }
  function setup(lock) {
    var tabs = lock.querySelectorAll('.ed-tab');
    if (!tabs.length) return;
    var tab = tabs[0], gap = tab.querySelector('.ed-gap');
    if (lock.closest('.reel') && /[?&]lockup=nhl\b/.test(location.search)) lock.classList.add('lockup--nhl');   /* version 2 in the hero, to compare */
    function place() {
      var w = lock.clientWidth;
      if (!w) return;
      var cs = getComputedStyle(lock), sx = parseFloat(cs.getPropertyValue('--split-x')) || 0.4875,
          sw = parseFloat(cs.getPropertyValue('--split-w'));
      if (isNaN(sw)) sw = 0.07;
      tabs.forEach(function (t) { t.style.setProperty('--gap', (w * sw) + 'px'); });
      if (lock.classList.contains('lockup--nhl')) {
        tab.style.left = ((parseFloat(cs.getPropertyValue('--tab-left')) || 0) + (parseFloat(cs.getPropertyValue('--tab-x')) || 0)) * w + 'px';
      } else for (var i = 0; i < 2; i++) {
        var L = lock.getBoundingClientRect(), g = gap.getBoundingClientRect();
        tab.style.left = (tab.offsetLeft + (L.left + w * sx) - (g.left + g.width / 2)) + 'px';
      }
      if (!lock.classList.contains('lockup--nhl')) tab.style.left = (tab.offsetLeft + (parseFloat(cs.getPropertyValue('--tab-x')) || 0) * w) + 'px';
      for (var j = 1; j < tabs.length; j++) tabs[j].style.left = tab.style.left;
      shade(cs, w);
    }
    // The logo's shadow falls on the tab and on the letters drawn in front of the logo. CSS cannot do it (the word
    // sits above the logo), so a canvas draws it: the logo's blurred silhouette, cut to the tab's shape, minus the logo.
    var img = lock.querySelector('img'), cv = null, sil = null;
    function shade(cs, w) {
      var op = parseFloat(cs.getPropertyValue('--shade'));
      if (!img || !img.complete || !img.naturalWidth || !(op > 0)) { if (cv) cv.style.display = 'none'; return; }
      if (!cv) { cv = document.createElement('canvas'); cv.className = 'ed-shade'; cv.setAttribute('aria-hidden', 'true'); lock.appendChild(cv); }
      var dy = (parseFloat(cs.getPropertyValue('--shade-y')) || 0) * w, bl = (parseFloat(cs.getPropertyValue('--shade-blur')) || 0) * w,
          ih = img.offsetHeight, H = Math.ceil(tab.offsetTop + tab.offsetHeight + 4), dpr = Math.min(2, window.devicePixelRatio || 1);
      cv.style.display = ''; cv.style.opacity = Math.min(1, op);
      cv.style.width = w + 'px'; cv.style.height = H + 'px'; cv.width = Math.round(w * dpr); cv.height = Math.round(H * dpr);
      var x = cv.getContext('2d'); x.setTransform(dpr, 0, 0, dpr, 0, 0); x.clearRect(0, 0, w, H);
      if (!sil) sil = document.createElement('canvas');
      sil.width = cv.width; sil.height = Math.round(ih * dpr);
      var s = sil.getContext('2d'); s.setTransform(dpr, 0, 0, dpr, 0, 0); s.globalCompositeOperation = 'source-over';
      s.clearRect(0, 0, w, ih); s.drawImage(img, 0, 0, w, ih); s.globalCompositeOperation = 'source-in'; s.fillStyle = '#000'; s.fillRect(0, 0, w, ih);
      // only on the tab: its slanted box
      var t = tab.offsetTop, h = tab.offsetHeight, l = tab.offsetLeft, tw = tab.offsetWidth,
          k = Math.tan((parseFloat(cs.getPropertyValue('--skew')) || 0) * Math.PI / 180), sh = k * h / 2;
      x.save(); x.beginPath();
      x.moveTo(l - sh, t); x.lineTo(l + tw - sh, t); x.lineTo(l + tw + sh, t + h); x.lineTo(l + sh, t + h); x.closePath(); x.clip();
      x.filter = bl > 0 ? 'blur(' + bl + 'px)' : 'none';
      x.drawImage(sil, 0, dy, w, ih);
      x.restore(); x.filter = 'none';
      x.globalCompositeOperation = 'destination-out'; x.drawImage(img, 0, 0, w, ih); x.globalCompositeOperation = 'source-over';
    }
    place();
    if (!lock.classList.contains('mark-lockup')) window.rmLockupPlace = place;   /* tune-lockup.html calls it after each change */
    addEventListener('resize', place);
    if (document.fonts && document.fonts.ready) document.fonts.ready.then(place);
    if (img && !img.complete) img.addEventListener('load', place);
  }

  header(); footer(); keepTheme(); lockupImages(); stickyHeader(); lockupTab(); reel(); placeholders(); sliders(); reveal(); embers(); ledger();
})();

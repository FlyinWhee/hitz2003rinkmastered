// Rinkmastered site: shared header and footer, downloads, trailer, before/after sliders, scroll reveal.
(function () {
  'use strict';

  // ---- Release settings: the only place to change when 1.0.0 goes out (site/README.md, "Going live") ----
  var SITE = {
    released: false,   // true once a release with the app files is GitHub's "Latest"; false shows "Coming soon"
    studio: false,     // true once the Studio's download is public (docs/RELEASING.md); false marks it as coming
    trailer: '',       // the trailer's address: YouTube, or an .mp4 / .webm; '' keeps the section hidden
    repo: 'https://github.com/FlyinWhee/hitz2003rinkmastered'
  };
  var APPS = {
    win: { file: 'Rinkmastered.exe', name: 'Windows', size: 'about 25 MB', needs: 'Windows 10 or 11, 64-bit' },
    linux: { file: 'Rinkmastered-x86_64.AppImage', name: 'Linux and Steam Deck', size: 'about 220 MB', needs: 'SteamOS 3, or 64-bit Linux with a Vulkan graphics driver' }
  };

  var PAGES = [
    ['index.html', 'Home'],
    ['visuals.html', 'Visuals'],
    ['gameplay.html', 'Gameplay'],
    ['improvements.html', 'Improvements'],
    ['mods.html', 'Mods'],
    ['install.html', 'Download'],
    ['releases.html', 'Releases']
  ];
  var SUB = { 'make-a-mod.html': 'mods.html' };   // pages inside another page's part of the site
  // The game's own logo (media/, not in git); the words NHL Hitz when it is missing
  // The site's mark: lockup V2 (the logo with the edition tab beside NHL), rendered to media/ (not in
  // git; tune-lockup.html is the tool that made them); the words when the image is missing
  var THEME = 'frost';   /* the site's theme (decided 2026-12-13); the pictures are named after it */
  var LOGO = '<img class="mark-img" src="media/lockup_v2_' + THEME + '.webp" alt="NHL Hitz 2003 Rinkmastered"' +
    ' onerror="this.outerHTML=\'<span>Rink<b>mastered</b></span>\'">';
  document.documentElement.classList.toggle('studio-out', SITE.studio);
  var here = location.pathname.split('/').pop() || 'index.html';
  if (here.indexOf('.') < 0) here += '.html';        // rinkmastered.net serves mods.html as /mods

  function header() {
    var el = document.querySelector('header.top');
    if (!el) return;
    var links = PAGES.slice(1).map(function (p) {
      return '<a href="' + p[0] + '"' + (p[0] === (SUB[here] || here) ? ' aria-current="page"' : '') + '>' + p[1] + '</a>';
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
      '<p>A free fan remaster of NHL Hitz 2003, made for fun and not for profit.<br>' +
      'Unofficial. Not affiliated with or endorsed by the NHL, the NHLPA, Midway or Warner Bros.<br>' +
      'You need your own copy of the original game.</p></div>' +
      '<div>' + PAGES.map(function (p) { return '<a href="' + p[0] + '">' + p[1] + '</a>'; }).join(' &nbsp;·&nbsp; ') +
      '</div></div>';
  }

  // ---- downloads: every [data-downloads] is filled from SITE and APPS. The visitor's system picks the first
  // (red) button; both are always there. ----
  function system() {
    var ua = navigator.userAgent;
    if (/Android|iPhone|iPad/.test(ua)) return '';
    if (/Windows/.test(ua)) return 'win';
    if (/Linux|X11/.test(ua)) return 'linux';
    return '';
  }
  function downloads() {
    var sys = system(), order = sys === 'linux' ? ['linux', 'win'] : ['win', 'linux'];
    function link(k) { return SITE.repo + '/releases/latest/download/' + APPS[k].file; }
    document.querySelectorAll('[data-downloads]').forEach(function (box) {
      var hero = box.dataset.downloads === 'hero';
      if (hero) {
        box.innerHTML = (SITE.released
          ? order.map(function (k, i) {
              return '<a class="btn' + (i === 0 && sys ? '' : ' ghost') + '" href="' + link(k) + '">' +
                (i === 0 && sys ? 'Download for ' : '') + APPS[k].name + '</a>'; }).join('')
          : '<a class="btn" href="install.html">Coming soon</a>') +
          (SITE.trailer ? '<a class="btn ghost" href="#trailer">Watch the trailer</a>' : '');
        return;
      }
      box.innerHTML = '<div class="dl">' + order.map(function (k, i) {
        var a = APPS[k], first = i === 0 && sys;
        return '<div class="dl-card' + (first ? ' first' : '') + '"><h3>' + a.name + '</h3>' +
          '<p>' + a.needs + '</p>' +
          (SITE.released
            ? '<a class="btn' + (first ? '' : ' ghost') + '" href="' + link(k) + '">Download</a>'
            : '<span class="btn off" aria-disabled="true">Coming soon</span>') +
          '<small>' + a.file + (SITE.released ? ', ' + a.size : '') + '</small></div>'; }).join('') + '</div>' +
        '<p class="dl-note">' + (SITE.released
          ? 'Free, with no account and no installer. <a href="' + SITE.repo + '/releases">All releases and their notes</a>.'
          : 'Version 1.0 is on its way. The downloads will appear here, and on the <a href="' + SITE.repo + '/releases">project\'s releases page</a>.') + '</p>';
    });
  }

  // The trailer (home page): shown once SITE.trailer has an address. YouTube loads only after a click.
  function trailer() {
    var sec = document.querySelector('#trailer');
    if (!sec || !SITE.trailer) return;
    var box = sec.querySelector('.trailer-box');
    sec.hidden = false;
    if (!ytId(SITE.trailer)) {
      box.innerHTML = '<video class="video" controls preload="metadata" playsinline poster="media/hero_poster.webp"></video>';
      box.firstChild.src = SITE.trailer;
      return;
    }
    box.innerHTML = '<a class="video" aria-label="Play the trailer"><img src="media/hero_poster.webp" alt=""><span>▶</span></a>';
    box.firstChild.href = SITE.trailer;
  }

  // A YouTube video, <a class="video" href="https://youtu.be/...">: the cover turns into the player after a click.
  // Without script, and when the page is opened from disk (YouTube refuses to play there), the link opens YouTube.
  function ytId(url) { var m = url.match(/(?:youtu\.be\/|[?&]v=|\/embed\/|\/shorts\/)([\w-]{11})/); return m && m[1]; }
  function videos() {
    if (location.protocol === 'file:') return;
    document.querySelectorAll('a.video').forEach(function (a) {
      a.addEventListener('click', function (e) {
        e.preventDefault();
        var f = document.createElement('iframe');
        f.className = 'video'; f.title = a.getAttribute('aria-label').replace(/^Play the /, '');
        f.allow = 'autoplay; encrypted-media; fullscreen; picture-in-picture'; f.allowFullscreen = true;
        f.referrerPolicy = 'strict-origin-when-cross-origin';
        f.src = 'https://www.youtube-nocookie.com/embed/' + ytId(a.href) + '?autoplay=1&rel=0';
        a.replaceWith(f);
        f.focus();
      });
    });
  }

  // Pictures open full size: <a class="zoom" href="media/x.webp"><img></a> (without script, a plain link)
  function zoom() {
    var dlg;
    document.addEventListener('click', function (e) {
      var a = e.target.closest && e.target.closest('a.zoom');
      if (!a || e.ctrlKey || e.metaKey || e.shiftKey || !window.HTMLDialogElement) return;
      e.preventDefault();
      if (!dlg) {
        dlg = document.createElement('dialog');
        dlg.className = 'lightbox';
        dlg.innerHTML = '<button aria-label="Close">×</button><img alt=""><p></p>';
        dlg.onclick = function () { dlg.close(); };
        document.body.appendChild(dlg);
      }
      var img = a.querySelector('img');
      dlg.querySelector('img').src = a.href;
      dlg.querySelector('img').alt = img.alt;
      dlg.querySelector('p').textContent = img.alt;
      dlg.showModal();
    });
  }

  // A walkthrough, or the Studio's tools: the titles on one side, one picture on the other. Without script, a plain list.
  function steps() {
    document.querySelectorAll('ol.walk').forEach(function (ol) {
      var items = [].slice.call(ol.children), at = 0, box = document.createElement('div'), stage = document.createElement('div'), bar = document.createElement('div');
      box.className = 'steps'; stage.className = 'stage'; bar.className = 'step-bar';
      ol.parentNode.insertBefore(box, ol);
      box.appendChild(ol);
      var side = document.createElement('div');
      side.className = 'step-side'; side.appendChild(stage); side.appendChild(bar); box.appendChild(side);
      bar.innerHTML = '<button aria-label="Previous">‹</button><span aria-live="polite"></span><button aria-label="Next">›</button>';
      var pics = items.map(function (li, i) {
        var a = li.querySelector('.zoom'), h = li.querySelector('h3'), b = document.createElement('button');
        while (h.firstChild) b.appendChild(h.firstChild);
        h.appendChild(b);
        b.dataset.n = i + 1;
        b.onclick = function () { show(i); };
        stage.appendChild(a);
        return a;
      });
      function show(i) {
        at = (i + items.length) % items.length;
        items.forEach(function (li, k) { li.classList.toggle('on', k === at); li.querySelector('button').setAttribute('aria-expanded', k === at); pics[k].classList.toggle('on', k === at); });
        bar.children[1].textContent = (at + 1) + ' / ' + items.length;
      }
      bar.children[0].onclick = function () { show(at - 1); };
      bar.children[2].onclick = function () { show(at + 1); };
      var x0 = null;                                                          // a swipe over the picture
      stage.addEventListener('touchstart', function (e) { x0 = e.touches.length === 1 ? e.touches[0].clientX : null; }, { passive: true });
      stage.addEventListener('touchend', function (e) { var d = x0 === null ? 0 : e.changedTouches[0].clientX - x0; if (Math.abs(d) > 40) show(at + (d < 0 ? 1 : -1)); });
      show(0);
    });
  }

  // Panels behind a switch (the download page: Windows, Steam Deck and Linux). #win or #deck opens one, else the visitor's system does.
  function tabs() {
    document.querySelectorAll('[data-tabs]').forEach(function (box) {
      var bar = box.querySelector('.tab-bar'), btns = [].slice.call(bar.children);
      function open(id) {
        if (!btns.some(function (b) { return b.dataset.tab === id; })) return false;
        btns.forEach(function (b) { b.setAttribute('aria-pressed', b.dataset.tab === id); document.getElementById(b.dataset.tab).hidden = b.dataset.tab !== id; });
        return true;
      }
      function hash() { var id = location.hash.slice(1); if (open(id)) document.getElementById(id).scrollIntoView(); }
      bar.hidden = false;
      bar.onclick = function (e) { var b = e.target.closest('button'); if (b) open(b.dataset.tab); };
      open(system() === 'linux' ? 'deck' : btns[0].dataset.tab);
      addEventListener('hashchange', hash);
      hash();
    });
  }

  // The jersey wall (mods page): Home and Away swap every picture
  function wall() {
    var box = document.querySelector('.wall'), tabs = document.querySelector('.wall-tabs');
    if (!box || !tabs) return;
    tabs.addEventListener('click', function (e) {
      var b = e.target.closest('button');
      if (!b) return;
      tabs.querySelectorAll('button').forEach(function (x) { x.setAttribute('aria-pressed', x === b); });
      box.querySelectorAll('img').forEach(function (i) { i.src = i.dataset[b.dataset.side]; });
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
        box.querySelector('.before').src = 'media/' + b.dataset.shot + '_before.webp';
        box.querySelector('.after').src = 'media/' + b.dataset.shot + '_after.webp';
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

  // site/media is not in git: in a checkout without it, a missing picture leaves no broken frame behind
  function missing() {
    document.querySelectorAll('.shot img, .walk img').forEach(function (img) {
      function gone() { img.style.visibility = 'hidden'; }
      if (img.complete && !img.naturalWidth && img.loading !== 'lazy') gone(); else img.addEventListener('error', gone);
    });
    document.querySelectorAll('.compare img').forEach(function (img) {
      img.addEventListener('error', function () { img.style.visibility = 'hidden'; img.parentElement.classList.add('no-media'); });
    });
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

  // The reel and the mods page's clip: videos, paused while scrolled out of view. They play even with reduced motion (Windows'
  // animation effects off): they are the page's content; only decoration stops.
  function reel() {
    if (!('IntersectionObserver' in window)) return;
    document.querySelectorAll('video.reel-media, video.loop').forEach(function (v) {
      new IntersectionObserver(function (es) {
        es.forEach(function (e) { if (e.isIntersecting) { var p = v.play(); if (p && p.catch) p.catch(function () {}); } else v.pause(); });
      }, { threshold: 0.05 }).observe(v);
    });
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

  header(); footer(); downloads(); trailer(); videos(); lockupImages(); stickyHeader(); lockupTab(); reel(); missing(); steps(); tabs(); sliders(); zoom(); wall(); reveal(); ledger();
})();

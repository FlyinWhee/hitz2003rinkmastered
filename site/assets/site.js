// Rinkmastered site: shared header and footer, before/after sliders, scroll reveal.
(function () {
  'use strict';

  var PAGES = [
    ['index.html', 'Home'],
    ['visuals.html', 'Visuals'],
    ['gameplay.html', 'Gameplay'],
    ['controls.html', 'Controls'],
    ['mods.html', 'Mods'],
    ['install.html', 'Install']
  ];
  var here = location.pathname.split('/').pop() || 'index.html';

  function header() {
    var el = document.querySelector('header.top');
    if (!el) return;
    var links = PAGES.slice(1).map(function (p) {
      return '<a href="' + p[0] + '"' + (p[0] === here ? ' aria-current="page"' : '') + '>' + p[1] + '</a>';
    }).join('');
    el.innerHTML = '<div class="wrap">' +
      '<a class="mark" href="index.html"><span class="nhl">NHL Hitz</span>Rink<b>mastered</b></a>' +
      '<button class="menu-btn" aria-label="Menu">≡</button>' +
      '<nav>' + links + '</nav></div>';
    el.querySelector('.menu-btn').onclick = function () { el.querySelector('nav').classList.toggle('open'); };
  }

  function footer() {
    var el = document.querySelector('footer');
    if (!el) return;
    el.innerHTML = '<div class="wrap">' +
      '<div><div class="mark"><span class="nhl">NHL Hitz</span>Rink<b>mastered</b></div>' +
      '<p>A fan-made recompilation and modernization of NHL Hitz 2003.<br>' +
      'Unofficial. Not affiliated with or endorsed by the NHL, the NHLPA, Midway or Warner Bros.<br>' +
      'You need your own copy of the original game.</p></div>' +
      '<div>' + PAGES.map(function (p) { return '<a href="' + p[0] + '">' + p[1] + '</a>'; }).join(' &nbsp;·&nbsp; ') +
      '<div class="theme-switch">Theme: <button data-t="overtime">Overtime</button><button data-t="rink">Center Ice</button><button data-t="arcade">Arcade</button><button data-t="broadcast">Broadcast</button><button data-t="clean">Clean</button></div></div>' +
      '</div>';
    var cur = document.documentElement.getAttribute('data-theme');
    el.querySelectorAll('.theme-switch button').forEach(function (b) {
      b.setAttribute('aria-pressed', b.dataset.t === cur);
      b.onclick = function () { localStorage.setItem('rm-theme', b.dataset.t); location.reload(); };
    });
  }

  // <div class="compare" data-shots="title,rink"> ... a range input moves the split.
  function sliders() {
    document.querySelectorAll('.compare').forEach(function (box) {
      var input = box.querySelector('input');
      function set(v) { box.style.setProperty('--pos', v + '%'); }
      input.addEventListener('input', function () { set(input.value); });
      set(input.value);
      var tabs = box.parentElement.querySelector('.compare-tabs');
      if (!tabs) return;
      tabs.addEventListener('click', function (e) {
        var b = e.target.closest('button');
        if (!b) return;
        tabs.querySelectorAll('button').forEach(function (x) { x.setAttribute('aria-pressed', x === b); });
        box.querySelector('.before').src = 'media/' + b.dataset.shot + '_before.png';
        box.querySelector('.after').src = 'media/' + b.dataset.shot + '_after.jpg';
        var cap = box.parentElement.querySelector('.compare-cap');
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

  // A missing picture (site/media is not in git) shows a labelled placeholder.
  function placeholders() {
    document.querySelectorAll('.compare img').forEach(function (img) {
      img.addEventListener('error', function () { img.style.visibility = 'hidden'; img.parentElement.classList.add('no-media'); });
    });
  }

  header(); footer(); placeholders(); sliders(); reveal();
})();

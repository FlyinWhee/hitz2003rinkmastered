// Hitz Mod Studio: the skater as the game shows him on Choose Jerseys (jerseys.figure: Player/player.pck
// in the game's pose, Equip.pck's helmet where the game puts it), wearing the uniform and helmet.
// The uniform parts take the uniform sheet (512x512), the back panel the name-and-number sheet (256x256).
import * as THREE from './vendor/three.module.min.js';
import { OrbitControls } from './vendor/OrbitControls.js';
import { RoomEnvironment } from './vendor/RoomEnvironment.js';

const SHEET_PARTS = ['pjersey', 'ppants', 'psocks', 'cooperalls', 'pgloveL', 'pgloveR'];
const BACK_PARTS = ['numbers'];
// the goalie's gear (goalie.pck 'Player'): each piece its own picture (jerseys.goalie_pics), its size
const GEAR_PARTS = { Pads: ['pads', 256, 256], Blocker: ['blocker', 128, 128], Glove: ['glove', 128, 128],
  gmask: ['mask', 256, 128], gstick: ['stick', 32, 256], gstickblade: ['stickblade', 128, 128] };
const MODELS = {};

export class Viewer {
  // kind: 'skater' (Choose Jerseys' player) or 'goalie' (goalie.pck, in his stance)
  constructor(el, kind = 'skater') {
    this.el = el; el.viewer = this; this.kind = kind;                  // (for tests and the console)
    const R = this.renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true });
    R.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    R.outputColorSpace = THREE.SRGBColorSpace;
    // no tone mapping: ACES desaturated and dulled the sheet's colours (gold read as mustard); the lights
    // below are balanced so a front-lit chest shows about the sheet's own colour (measured, SwiftShader)
    R.toneMapping = THREE.NoToneMapping;
    R.shadowMap.enabled = true; R.shadowMap.type = THREE.PCFSoftShadowMap;
    el.appendChild(R.domElement);
    this.scene = new THREE.Scene();
    const pm = new THREE.PMREMGenerator(R);
    this.scene.environment = pm.fromScene(new RoomEnvironment(), 0.04).texture;
    this.scene.environmentIntensity = 0.35;
    this.camera = new THREE.PerspectiveCamera(28, 1, 0.05, 50);
    this.controls = new OrbitControls(this.camera, R.domElement);
    this.controls.enableDamping = true; this.controls.dampingFactor = 0.1;
    this.controls.minDistance = 0.8; this.controls.maxDistance = 8;
    // studio lights, all white (tinted ones shifted the colours): a key from the front left with a soft
    // shadow, a rim from behind, a fill from the front right
    const key = new THREE.DirectionalLight(0xffffff, 3.0); key.position.set(-1.8, 3.2, -2.6);
    key.castShadow = true; key.shadow.mapSize.set(1024, 1024); key.shadow.radius = 6; key.shadow.bias = -0.0006;
    Object.assign(key.shadow.camera, { left: -1.4, right: 1.4, top: 2.4, bottom: -0.4, near: 0.5, far: 9 });
    this.scene.add(key);
    const rim = new THREE.DirectionalLight(0xffffff, 0.6); rim.position.set(2.4, 2.2, 2.8); this.scene.add(rim);
    const fill = new THREE.DirectionalLight(0xffffff, 1.0); fill.position.set(2, 0.6, -2); this.scene.add(fill);
    this.scene.add(new THREE.HemisphereLight(0xffffff, 0x404040, 0.6));
    const ground = new THREE.Mesh(new THREE.CircleGeometry(1.6, 64), new THREE.ShadowMaterial({ opacity: 0.38 }));
    ground.rotation.x = -Math.PI / 2; ground.receiveShadow = true; this.scene.add(ground);
    const disc = new THREE.Mesh(new THREE.CircleGeometry(0.9, 64), new THREE.MeshBasicMaterial({ color: 0x0a0c10, transparent: true, opacity: 0.45 }));
    disc.rotation.x = -Math.PI / 2; disc.position.y = -0.002; this.scene.add(disc);

    this.sheetCanvas = document.createElement('canvas'); this.sheetCanvas.width = this.sheetCanvas.height = 512;
    this.backCanvas = document.createElement('canvas'); this.backCanvas.width = this.backCanvas.height = 256;
    this.helmCanvas = document.createElement('canvas'); this.helmCanvas.width = this.helmCanvas.height = 128;
    this.sheetTex = this.tex(this.sheetCanvas); this.backTex = this.tex(this.backCanvas); this.helmTex = this.tex(this.helmCanvas);
    // the sleeve numbers: what both arms show (38 x 32 texels of the digits texture, as the game maps them)
    this.armCanvas = document.createElement('canvas'); this.armCanvas.width = 38; this.armCanvas.height = 32;
    this.armTex = this.tex(this.armCanvas); this.armTex.generateMipmaps = false; this.armTex.minFilter = THREE.LinearFilter;
    this.gear = {};
    for (const [part, [, w, hh]] of Object.entries(GEAR_PARTS)) {
      const c = document.createElement('canvas'); c.width = w; c.height = hh;
      c.getContext('2d').fillStyle = '#e6e6e6'; c.getContext('2d').fillRect(0, 0, w, hh);
      this.gear[part] = { canvas: c, tex: this.tex(c) };
    }
    this.ro = new ResizeObserver(() => this.resize()); this.ro.observe(el);
    this.alive = true;
    const loop = () => {
      if (!this.alive) return;
      this.controls.update(); R.render(this.scene, this.camera);
      requestAnimationFrame(loop);
    };
    this.ready = this.load().then(() => { this.skin(); this.face(); this.view('front'); this.resize(); loop(); });
  }

  tex(canvas) {
    const t = new THREE.CanvasTexture(canvas);
    t.flipY = false;                                    // the game's v runs down the picture
    t.colorSpace = THREE.SRGBColorSpace; t.anisotropy = 4;
    return t;
  }

  async load() {
    const MODEL = MODELS[this.kind] || (MODELS[this.kind] = await (await fetch(this.kind === 'goalie' ? '/api/uniform/goalie_model' : '/api/uniform/model')).json());
    this.model = MODEL;
    const n = MODEL.positions.length;
    this.rest = new Float32Array(n * 3);
    MODEL.positions.forEach((p, i) => this.rest.set(p, 3 * i));
    this.pos = new THREE.BufferAttribute(new Float32Array(n * 3), 3);
    const uv = new Float32Array(n * 2);
    MODEL.uvs.forEach((t, i) => { uv[2 * i] = t[0]; uv[2 * i + 1] = t[1]; });
    this.uvAttr = new THREE.BufferAttribute(uv, 2);
    this.geoms = [];
    this.group = new THREE.Group();
    const plain = (c, r = 0.6) => new THREE.MeshStandardMaterial({ color: c, roughness: r, metalness: 0.05, side: THREE.DoubleSide });
    // cloth: barely any sheen (the standard material's fixed 4% reflection greyed the dark colours)
    const cloth = map => new THREE.MeshPhysicalMaterial({ map, roughness: 0.85, metalness: 0, specularIntensity: 0.25, side: THREE.DoubleSide });
    for (const [name, tris] of Object.entries(MODEL.parts)) {
      if (name === 'visor') continue;                   // no visor
      const g = new THREE.BufferGeometry();
      g.setAttribute('position', this.pos); g.setAttribute('uv', this.uvAttr); g.setIndex(tris.flat());
      const m = SHEET_PARTS.includes(name) ? cloth(this.sheetTex) : BACK_PARTS.includes(name) ? cloth(this.backTex)
        : name === 'helmet' ? new THREE.MeshStandardMaterial({ map: this.helmTex, roughness: 0.35, metalness: 0.05, side: THREE.DoubleSide })
        : GEAR_PARTS[name] ? new THREE.MeshStandardMaterial({ map: this.gear[name].tex, roughness: name === 'gmask' ? 0.35 : 0.55, metalness: 0.02, alphaTest: 0.5, side: THREE.DoubleSide })
        : name.startsWith('pskate') ? plain(0x15171b, 0.35) : plain(0x6f6f6f);
      const arm = name.startsWith('NUMBER');
      const mesh = new THREE.Mesh(g, arm ? cloth(this.armTex) : m); mesh.castShadow = !arm;
      if (arm) {                                        // the arm patches (sleeve numbers on): the digits, the rest keyed out
        mesh.visible = false; mesh.renderOrder = 1; (this.armMeshes = this.armMeshes || []).push(mesh);
        Object.assign(mesh.material, { alphaTest: 0.5, polygonOffset: true, polygonOffsetFactor: -2, polygonOffsetUnits: -2 });
      }
      this.geoms.push(g); this.group.add(mesh);
    }
    this.scene.add(this.group);
    // the jersey front: where the crest sits on the sheet (~x 205..307, y 345..420 of 512)
    this.partVerts = name => [...new Set((MODEL.parts[name] || []).flat())];
    this.crest = [...new Set((MODEL.parts.pjersey || []).flat())].filter(i => {
      const t = MODEL.uvs[i]; return t[0] > 0.40 && t[0] < 0.60 && t[1] > 0.67 && t[1] < 0.82; });
  }

  // the game's z-up world turned to three.js's y-up
  skin() {
    const n = this.rest.length / 3, out = this.pos.array, P = this.rest;
    for (let i = 0; i < n; i++) { out[3 * i] = P[3 * i]; out[3 * i + 1] = P[3 * i + 2]; out[3 * i + 2] = -P[3 * i + 1]; }
    this.pos.needsUpdate = true;
    for (const g of this.geoms) { g.computeVertexNormals(); g.computeBoundingSphere(); }
  }

  // turn the player to face the camera's "front" (-z), from where his crest is
  face() {
    const a = this.pos.array;
    let cx = 0, cz = 0, fx = 0, fz = 0;
    const n = a.length / 3;
    for (let i = 0; i < n; i++) { cx += a[3 * i]; cz += a[3 * i + 2]; }
    cx /= n; cz /= n;
    if (this.kind === 'goalie') {                     // the goalie: the catch glove on his left, so he faces
      const mean = p => { const v = this.partVerts(p), m = [0, 0]; v.forEach(i => { m[0] += a[3 * i]; m[1] += a[3 * i + 2]; }); return m.map(x => x / v.length); };
      const g = mean('Glove'), b = mean('Blocker'), lx = g[0] - b[0], lz = g[1] - b[1];   // left = up x forward
      fx = -lz; fz = lx;                                // forward = left x up (y up, right-handed)
    } else for (const i of this.crest) { fx += a[3 * i] - cx; fz += a[3 * i + 2] - cz; }
    const yaw = Math.atan2(fx, fz);                   // the crest's direction from the body's centre
    this.group.rotation.y = Math.PI - yaw;            // ... turned to face -z
    this.group.position.set(0, 0, 0);
    this.group.updateMatrixWorld();
    const box = new THREE.Box3().setFromObject(this.group);
    const c = box.getCenter(new THREE.Vector3());
    this.group.position.set(-c.x, -box.min.y, -c.z);
    this.height = box.max.y - box.min.y;
  }

  // the goalie's gear pictures: {item: url} (pads, blocker, glove)
  setGear(urls) {
    for (const [part, [item]] of Object.entries(GEAR_PARTS)) {
      if (!urls[item]) continue;
      const im = new Image(), g = this.gear[part];
      im.onload = () => { g.canvas.getContext('2d').drawImage(im, 0, 0, g.canvas.width, g.canvas.height); g.tex.needsUpdate = true; };
      im.src = urls[item];
    }
  }

  setArms(on) { (this.armMeshes || []).forEach(m => { m.visible = on; }); }

  // the editor's preview image (sheet 0..512, back 520..776 of a 776x512 picture, the helmet at 520, 264)
  setTexture(img) {
    if (!img || !img.naturalWidth) return;
    this.sheetCanvas.getContext('2d').drawImage(img, 0, 0, 512, 512, 0, 0, 512, 512);
    this.backCanvas.getContext('2d').drawImage(img, 520, 0, 256, 256, 0, 0, 256, 256);
    this.helmCanvas.getContext('2d').drawImage(img, 520, 264, 128, 128, 0, 0, 128, 128);   // the helmet, below the back
    const ac = this.armCanvas.getContext('2d');                                         // the arms, beside it
    ac.clearRect(0, 0, 38, 32); ac.drawImage(img, 656, 264, 38, 32, 0, 0, 38, 32); this.armTex.needsUpdate = true;
    this.sheetTex.needsUpdate = true; this.backTex.needsUpdate = true; this.helmTex.needsUpdate = true;
  }

  // the helmet (the game's HE<art><side>A, 128x128)
  setHelmet(img) {
    if (!img || !img.naturalWidth) return;
    this.helmCanvas.getContext('2d').drawImage(img, 0, 0, 128, 128); this.helmTex.needsUpdate = true;
  }

  // the game's own uniform: its sheet and back as separate pictures
  setTextures(sheet, back) {
    if (sheet && sheet.naturalWidth) { this.sheetCanvas.getContext('2d').drawImage(sheet, 0, 0, 512, 512); this.sheetTex.needsUpdate = true; }
    if (back && back.naturalWidth) { this.backCanvas.getContext('2d').drawImage(back, 0, 0, 256, 256); this.backTex.needsUpdate = true; }
  }

  // a close look at one part (pgloveL, psocks ...), from the front and a little to the side; none: the whole player
  focus(part) {
    if (!part) { this.controls.minDistance = 0.8; this.view('three'); return; }
    const run = () => {
      const idx = this.partVerts(part), a = this.pos.array;   // (none on this model: nothing to do)
      if (!idx.length) return;
      const box = new THREE.Box3();
      for (const i of idx) box.expandByPoint(new THREE.Vector3(a[3 * i], a[3 * i + 1], a[3 * i + 2]));
      const c = this.group.localToWorld(box.getCenter(new THREE.Vector3()));
      const r = box.getSize(new THREE.Vector3()).length();
      const d = Math.max(r * 2.2, 0.45);
      this.controls.minDistance = 0.2;
      this.controls.target.copy(c);
      this.camera.position.set(c.x - 0.45 * d, c.y + 0.25 * d, c.z - 0.85 * d);
      this.controls.update();
    };
    this.ready.then(run);
  }

  // a close look at an arm patch (k 0 / 1), square on from outside
  focusArm(k) {
    const run = () => {
      const a = this.pos.array, ids = [...new Set((this.armMeshes || []).flatMap(m => [...m.geometry.index.array]))];
      if (!ids.length) return;
      const P = i => new THREE.Vector3(a[3 * i], a[3 * i + 1], a[3 * i + 2]);
      const mx = ids.reduce((s, i) => s + a[3 * i], 0) / ids.length;
      const side = ids.filter(i => (a[3 * i] > mx) === (k === 1));
      const c = new THREE.Vector3(); side.forEach(i => c.add(P(i))); c.multiplyScalar(1 / side.length);
      const tri = (this.armMeshes[0].geometry.index.array.length ? [...this.armMeshes[0].geometry.index.array, ...this.armMeshes[1].geometry.index.array] : [])
        .reduce((acc, v, j, arr) => (j % 3 === 0 && side.includes(arr[j]) ? acc.concat([[arr[j], arr[j + 1], arr[j + 2]]]) : acc), []);
      const n = new THREE.Vector3();
      tri.forEach(([p, q, r]) => n.add(new THREE.Vector3().subVectors(P(q), P(p)).cross(new THREE.Vector3().subVectors(P(r), P(p)))));
      n.normalize();
      const mz = ids.reduce((s, i) => s + a[3 * i + 2], 0) / ids.length;
      const out = new THREE.Vector3(c.x - mx, 0, c.z - mz);   // away from the body
      if (n.dot(out) < 0) n.negate();
      this.group.updateMatrixWorld();
      n.transformDirection(this.group.matrixWorld);
      const w = this.group.localToWorld(c.clone());
      this.controls.minDistance = 0.2;
      this.controls.target.copy(w);
      this.camera.position.copy(w).addScaledVector(n, 0.85).add(new THREE.Vector3(0, 0.06, 0));
      this.controls.update();
    };
    this.ready.then(run);
  }

  view(which) {
    this.controls.minDistance = 0.8;
    // the goalie: framed as the user placed him (2026-12-07: camera 4.6 m out at 1.32 m, looking at 0.86 m,
    // nudged 0.12 m toward his blocker side; height 1.6), in proportion to his height
    const g = this.kind === 'goalie', h = this.height || 1.7, d = h * (g ? 2.88 : 2.05), ty = h * (g ? 0.54 : 0.55), tx = g ? -0.076 * h : 0;
    const dir = { front: [0, 0.1, -1], back: [0, 0.1, 1], left: [-1, 0.1, 0], right: [1, 0.1, 0], three: [-0.72, 0.2, -0.72] }[which] || [0, 0.1, -1];
    this.controls.target.set(tx, ty, 0);
    this.camera.position.set(tx + dir[0] * d, ty + dir[1] * d, dir[2] * d);
    this.controls.update();
  }

  resize() {
    const r = this.el.getBoundingClientRect();
    if (!r.width || !r.height) return;
    this.renderer.setSize(r.width, r.height, false);
    this.renderer.domElement.style.width = '100%'; this.renderer.domElement.style.height = '100%';
    this.camera.aspect = r.width / r.height; this.camera.updateProjectionMatrix();
  }

  dispose() {
    this.alive = false; this.ro.disconnect();
    this.renderer.dispose(); this.renderer.domElement.remove();
  }
}

// Hitz Mod Studio: the game's skater model (Player/playerx.pck) wearing the uniform being edited.
// The uniform parts take the live sheet (512x512) and the back panel the name-and-number sheet (256x256);
// orbit with the mouse, scroll to zoom, right-drag to pan.
import * as THREE from './vendor/three.module.min.js';
import { OrbitControls } from './vendor/OrbitControls.js';

const SHEET_PARTS = ['pjersey', 'ppants', 'psocks', 'cooperalls', 'pgloveL', 'pgloveR'];
const BACK_PARTS = ['numbers'];
let MODEL = null;

export class Viewer {
  constructor(el) {
    this.el = el;
    this.renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true });
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    this.renderer.outputColorSpace = THREE.SRGBColorSpace;
    el.appendChild(this.renderer.domElement);
    this.scene = new THREE.Scene();
    this.camera = new THREE.PerspectiveCamera(30, 1, 0.05, 50);
    this.controls = new OrbitControls(this.camera, this.renderer.domElement);
    this.controls.enableDamping = true; this.controls.dampingFactor = 0.12;
    this.controls.minDistance = 0.6; this.controls.maxDistance = 6;
    this.scene.add(new THREE.HemisphereLight(0xdfe6ff, 0x3a3226, 1.15));
    const key = new THREE.DirectionalLight(0xffffff, 1.6); key.position.set(1.6, 2.4, 2.8); this.scene.add(key);
    const rim = new THREE.DirectionalLight(0x9fb6ff, 0.7); rim.position.set(-2, 1.5, -2.5); this.scene.add(rim);
    const floor = new THREE.Mesh(new THREE.CircleGeometry(0.75, 48), new THREE.MeshBasicMaterial({ color: 0x0b0d10, transparent: true, opacity: 0.55 }));
    floor.rotation.x = -Math.PI / 2; floor.position.y = -0.045; this.scene.add(floor);
    this.sheetCanvas = document.createElement('canvas'); this.sheetCanvas.width = this.sheetCanvas.height = 512;
    this.backCanvas = document.createElement('canvas'); this.backCanvas.width = this.backCanvas.height = 256;
    this.sheetTex = this.tex(this.sheetCanvas); this.backTex = this.tex(this.backCanvas);
    this.ro = new ResizeObserver(() => this.resize()); this.ro.observe(el);
    this.alive = true;
    const loop = () => { if (!this.alive) return; this.controls.update(); this.renderer.render(this.scene, this.camera); requestAnimationFrame(loop); };
    this.ready = this.load().then(() => { this.view('front'); this.resize(); loop(); });
  }

  tex(canvas) {
    const t = new THREE.CanvasTexture(canvas);
    t.flipY = false;                                    // the game's v runs down the picture
    t.colorSpace = THREE.SRGBColorSpace;
    t.anisotropy = 4;
    return t;
  }

  async load() {
    if (!MODEL) MODEL = await (await fetch('/api/uniform/model')).json();
    const P = MODEL.positions, U = MODEL.uvs;
    const pos = new Float32Array(P.length * 3), uv = new Float32Array(U.length * 2);
    P.forEach((p, i) => { pos[3 * i] = p[0]; pos[3 * i + 1] = p[2]; pos[3 * i + 2] = -p[1]; });     // z up -> y up
    U.forEach((t, i) => { uv[2 * i] = t[0]; uv[2 * i + 1] = t[1]; });
    this.group = new THREE.Group();
    const plain = (c, r = 0.7) => new THREE.MeshStandardMaterial({ color: c, roughness: r, metalness: 0.05, side: THREE.DoubleSide });
    for (const [name, tris] of Object.entries(MODEL.parts)) {
      if (name.startsWith('NUMBER')) continue;          // the number decals are drawn by the game itself
      const g = new THREE.BufferGeometry();
      g.setAttribute('position', new THREE.BufferAttribute(pos, 3));
      g.setAttribute('uv', new THREE.BufferAttribute(uv, 2));
      g.setIndex(tris.flat());
      g.computeVertexNormals();
      let m;
      if (SHEET_PARTS.includes(name)) m = new THREE.MeshStandardMaterial({ map: this.sheetTex, roughness: 0.85, metalness: 0, side: THREE.DoubleSide });
      else if (BACK_PARTS.includes(name)) m = new THREE.MeshStandardMaterial({ map: this.backTex, roughness: 0.85, metalness: 0, side: THREE.DoubleSide });
      else if (name.startsWith('pskate')) m = plain(0x1a1c20, 0.45);
      else m = plain(0x777777);
      this.group.add(new THREE.Mesh(g, m));
    }
    const box = new THREE.Box3().setFromObject(this.group);
    this.center = box.getCenter(new THREE.Vector3()); this.size = box.getSize(new THREE.Vector3());
    this.scene.add(this.group);
  }

  // the texture: the editor's preview image (sheet 0..512, back 520..776 of a 776x512 picture)
  setTexture(img) {
    if (!img || !img.naturalWidth) return;
    this.sheetCanvas.getContext('2d').drawImage(img, 0, 0, 512, 512, 0, 0, 512, 512);
    this.backCanvas.getContext('2d').drawImage(img, 520, 0, 256, 256, 0, 0, 256, 256);
    this.sheetTex.needsUpdate = true; this.backTex.needsUpdate = true;
  }

  view(which) {
    if (!this.center) return;
    const c = this.center, d = Math.max(this.size.y, 1.2) * 2.1;
    const dir = { front: [0, 0.08, -1], back: [0, 0.08, 1], left: [-1, 0.08, 0], right: [1, 0.08, 0], three: [-0.7, 0.18, -0.75] }[which] || [0, 0, 1];
    this.controls.target.set(c.x, c.y + this.size.y * 0.08, c.z);
    this.camera.position.set(c.x + dir[0] * d, c.y + this.size.y * 0.08 + dir[1] * d, c.z + dir[2] * d);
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

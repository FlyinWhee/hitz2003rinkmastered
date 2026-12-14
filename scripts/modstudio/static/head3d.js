// Hitz Mod Studio: a player's own head (Heads/Heads.cmn) with his face texture (Heads/FacesComp.cmn): a view to
// turn (HeadViewer), and still pictures from a few angles (snapshots, one shared renderer for a whole team).
// Every head has the same vertices, triangles and uvs; the face and the hair share the one texture.
import * as THREE from './vendor/three.module.min.js';
import { OrbitControls } from './vendor/OrbitControls.js';

const DIST = 0.95;

// the texture carries its own shading (as in the game): mostly even light, a little from the front
function lights(scene) {
  scene.add(new THREE.AmbientLight(0xffffff, 2.2));
  const key = new THREE.DirectionalLight(0xffffff, 0.9); key.position.set(-0.6, 0.8, -2); scene.add(key);
}

// the head as a three.js object: centred, the nose (the vertex nearest the layout's nose) towards -z
function headObject(model, tex) {
  const n = model.positions.length, pos = new Float32Array(n * 3), uv = new Float32Array(n * 2);
  model.positions.forEach((p, i) => { pos[3 * i] = p[0]; pos[3 * i + 1] = p[2]; pos[3 * i + 2] = -p[1]; });  // z-up -> y-up
  model.uvs.forEach((t, i) => { uv[2 * i] = t[0]; uv[2 * i + 1] = t[1]; });
  tex.flipY = false; tex.colorSpace = THREE.SRGBColorSpace; tex.anisotropy = 8;
  const mat = new THREE.MeshStandardMaterial({ map: tex, roughness: 0.9, metalness: 0, side: THREE.DoubleSide });
  const group = new THREE.Group(), pa = new THREE.BufferAttribute(pos, 3), ua = new THREE.BufferAttribute(uv, 2);
  const geoms = Object.values(model.parts).map(tris => {
    const g = new THREE.BufferGeometry();
    g.setAttribute('position', pa); g.setAttribute('uv', ua); g.setIndex(tris.flat()); g.computeVertexNormals();
    group.add(new THREE.Mesh(g, mat)); return g;
  });
  let c = [0, 0, 0], nose = 0, best = 9;
  for (let i = 0; i < n; i++) {
    for (let k = 0; k < 3; k++) c[k] += pos[3 * i + k] / n;
    const d = (uv[2 * i] - 0.5) ** 2 + (uv[2 * i + 1] - 0.6) ** 2; if (d < best) { best = d; nose = i; }
  }
  const obj = new THREE.Group(); obj.add(group); group.position.set(-c[0], -c[1], -c[2]);
  obj.rotation.y = Math.PI - Math.atan2(pos[3 * nose] - c[0], pos[3 * nose + 2] - c[2]);
  return { obj, dispose: () => { geoms.forEach(g => g.dispose()); mat.dispose(); tex.dispose(); } };
}

// degrees around the head from the front (0 front, 90 his left side, 180 back)
function aim(camera, deg) {
  const a = deg * Math.PI / 180;
  camera.position.set(Math.sin(a) * DIST, 0.02, -Math.cos(a) * DIST); camera.lookAt(0, 0, 0);
}

export class HeadViewer {
  // model: {positions, uvs, parts: {pface, phair}} (/api/head/model); faceUrl: his texture (/api/head/face.png)
  constructor(el, model, faceUrl) {
    this.el = el; el.headViewer = this;
    const R = this.renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true });
    R.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    R.outputColorSpace = THREE.SRGBColorSpace; R.toneMapping = THREE.NoToneMapping;
    el.appendChild(R.domElement);
    this.scene = new THREE.Scene(); lights(this.scene);
    this.camera = new THREE.PerspectiveCamera(24, 1, 0.05, 10);
    this.controls = new OrbitControls(this.camera, R.domElement);
    this.controls.enableDamping = true; this.controls.dampingFactor = 0.1; this.controls.enablePan = false;
    this.controls.minDistance = 0.45; this.controls.maxDistance = 2.2;
    this.head = headObject(model, new THREE.TextureLoader().load(faceUrl));
    this.group = this.head.obj.children[0];
    this.scene.add(this.head.obj);
    this.view(0);
    this.ro = new ResizeObserver(() => this.resize()); this.ro.observe(el); this.resize();
    this.alive = true;
    const loop = () => { if (!this.alive) return; this.controls.update(); R.render(this.scene, this.camera); requestAnimationFrame(loop); };
    loop();
  }

  view(deg) { aim(this.camera, deg); this.controls.target.set(0, 0, 0); this.controls.update(); }

  resize() {
    const w = this.el.clientWidth || 1, hh = this.el.clientHeight || 1;
    this.renderer.setSize(w, hh, false); this.camera.aspect = w / hh; this.camera.updateProjectionMatrix();
    Object.assign(this.renderer.domElement.style, { width: '100%', height: '100%', display: 'block' });
  }

  dispose() {
    this.alive = false; this.ro.disconnect(); this.head.dispose();
    this.renderer.dispose(); this.renderer.domElement.remove();
  }
}

// still pictures of a head from the given angles: [data URL], w x h each. One renderer serves every call
// (a team's worth of live views would run out of WebGL contexts); calls queue.
let shared = null, queue = Promise.resolve();
export function snapshots(model, faceUrl, degs = [0, 40, 90], w = 180, hgt = 200) {
  const job = queue.then(async () => {
    if (!shared) {
      const R = new THREE.WebGLRenderer({ antialias: true, alpha: true, preserveDrawingBuffer: true });
      R.outputColorSpace = THREE.SRGBColorSpace; R.toneMapping = THREE.NoToneMapping; R.setPixelRatio(1);
      const scene = new THREE.Scene(); lights(scene);
      shared = { R, scene, camera: new THREE.PerspectiveCamera(24, 1, 0.05, 10) };
    }
    const { R, scene, camera } = shared;
    R.setSize(w, hgt, false); camera.aspect = w / hgt; camera.updateProjectionMatrix();
    const tex = await new THREE.TextureLoader().loadAsync(faceUrl);
    const head = headObject(model, tex);
    scene.add(head.obj);
    const out = degs.map(d => { aim(camera, d); R.render(scene, camera); return R.domElement.toDataURL('image/png'); });
    scene.remove(head.obj); head.dispose();
    return out;
  });
  queue = job.catch(() => {});
  return job;
}
